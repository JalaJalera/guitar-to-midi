# Guitar to MIDI

A JUCE 8 VST3 audio effect that transcribes **polyphonic** guitar DI to MIDI note-on/note-off messages in real time. Route the effect's MIDI output to a virtual instrument in a compatible DAW. No Python process or audio-device capture is required at runtime.

## Algorithms

| Backend | Method | Dependencies | Current status |
|---|---|---|---|
| Harmonic NNLS (default) | Causal STFT magnitude, sparse harmonic dictionary, L1-regularised non-negative least squares (greedy coordinate descent), independent note state machines | None beyond JUCE | Synthetic chord tests pass |
| gdi2m | Streaming causal neural network from [Maxim Mashkov's gdi2m](https://github.com/maximmashkov1/gdi2m), with original FFT/filterbank, resampler, streaming cache contract and onset/sustain decoder | ONNX Runtime and trained model export | Integration implemented; requires trained model and end-to-end testing |

### Build the VST3

Requires C++17, CMake 3.22+, Git and the JUCE platform dependencies. JUCE is fetched at tag 8.0.8; alternatively set `-DJUCE_SOURCE_DIR=/path/to/JUCE` for a local checkout. ONNX Runtime's C/C++ SDK must match the machine/architecture (use a recent CPU build). Download it from [ONNX Runtime releases](https://github.com/microsoft/onnxruntime/releases) or use your system's development package.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DONNXRUNTIME_ROOT=/path/to/onnxruntime
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

On Linux (including Arch), install the appropriate JUCE development dependencies (ALSA, X11/Xrandr/Xinerama/Xcursor/Xext, FreeType, fontconfig, OpenGL and pkg-config); see [JUCE Linux dependencies](https://github.com/juce-framework/JUCE/blob/8.0.8/docs/Linux%20Dependencies.md). ONNX Runtime headers and the shared runtime library must be discoverable at configure time. For a build without ONNX Runtime, use `-DGTM_ENABLE_GDI2M=OFF`; the neural selector is present but explicitly unavailable.

The VST3 bundle is under `build/GuitarToMidi_artefacts/Release/VST3/` (configuration may differ). Copy it to the DAW's VST3 search path, e.g. `~/.vst3/` on Linux. Ensure the ONNX Runtime shared library remains accessible to the DAW (Windows DLL alongside plugin binary or on PATH; Linux/macOS runtime on library search path). The build's RPATH points to the selected local SDK; this is not yet a portable installer.

### Using the plugin

1. Insert the VST3 on an audio track receiving a clean mono guitar DI. Enable input monitoring in the DAW.
2. Select the plugin as the MIDI source for an instrument/MIDI track and enable that track's input monitoring. MIDI routing differs by host; some hosts do not expose event output from audio effects.
3. Choose Harmonic NNLS or gdi2m. Adjust input gate (dBFS), spectral sensitivity (NNLS only), and MIDI output channel. Dry monitoring is off by default to avoid doubling the instrument with the guitar sound.
4. For gdi2m, choose a trained `.onnx` export (see below). The status indicates model readiness or a loading error. The plugin does **not** substitute NNLS for a missing neural model.

Chords are represented as independent MIDI notes on one channel (not per-string MIDI). The default NNLS range is MIDI 36–88; the neural range comes from exporter metadata. Pitch bends, string identity, MPE, and same-pitch re-plucking while an NNLS note remains above the threshold are not yet supported. Neural onset decoder can retrigger notes. Use direct input, not a distorted amp signal.

### Obtain a gdi2m model

The upstream repository contains the training/inference code and a Windows executable release, but no separately downloadable trained ONNX graph or checkpoint was found. The plugin uses the actual upstream streaming graph contract; no random model is shipped or presented as trained.

Obtain a trained checkpoint from the author or train one with the upstream training code/datasets. Check out the exact revision used by this integration (see ThirdParty/gdi2m/README.md), install the exporter/training dependencies as specified upstream, and run (from its checkout):

```sh
python export/export_onnx.py --checkpoint /path/to/run_best.pt
```

Keep these files from **one export** together with the same base name:
- `gdi2m.onnx`: trained streaming graph
- `gdi2m.json`: sample rate, pitch mapping and decoder configuration, training marker
- `gdi2m_front.bin`: exact FFT windows/filterbank and golden test frames

Select the ONNX file in the plugin. The front-end self-test checks the exported golden frames before model readiness. The graph's input, heads, and paired recurrent state shapes/names are checked before inference. The selected model's absolute path is saved in DAW state; model data is not embedded in presets. Only load model files you trust.

## Project structure

```
Source/
  dsp/
    Types.h                 shared events and pitch range
    HarmonicDictionary.*    sparse spectral NNLS estimation
    NoteTracker.*           independent per-pitch hysteresis
    SpectralDetector.*      causal analysis frames
    Gdi2mDetector.*         ONNX streaming session, cached tensors, decoder
    AnalysisEngine.*       resampling and non-audio analysis worker
    SpscQueue.h             fixed-size single-producer/single-consumer queue
  plugin/
    PluginProcessor.*       JUCE audio/MIDI, parameters, state
    PluginEditor.*          algorithm selection and controls
ThirdParty/gdi2m/           MIT-licensed portable upstream code
Tests/                     standalone DSP regression tests
```

Audio and MIDI events are exchanged via bounded SPSC queues. All inference, FFT, NNLS, file IO and model loading happen outside the audio callback. The callback downmixes, enqueues bounded packets and emits generated events using JUCE's MIDI buffer (which may allocate depending on host capacity). Epoch tags prevent old events from crossing an algorithm/channel/model change or queue overflow. On a reset or bypass transition, outstanding notes are turned off. There is no blocking wait or neural inference in processBlock.

The NNLS backend uses a trailing 2048-sample Hann window at 24 kHz (85.3 ms of observed audio, 8192-point zero-padded FFT), 256-sample hop (10.7 ms), three harmonic-envelope templates per pitch, a sparse residual fit and four-frame attack/four-frame release hysteresis. This is a statistical least-squares estimator with non-negativity and sparsity constraints, not a trained model. It has a longer startup/attack response than gdi2m and may confuse close low notes, overlapping harmonics, heavy distortion or unusual tunings. Notes are not timestamped retroactively: the next audio callback emits worker results at block start. Real latency depends on host block size, scheduling and sustained CPU load. Dry audio is not delayed; no fixed audio latency is reported to the host. Offline faster-than-real-time bounce is not supported by this asynchronous implementation.

## Tests without JUCE/ONNX Runtime

```sh
cmake -S . -B build-tests -DGTM_BUILD_PLUGIN=OFF
cmake --build build-tests --parallel
ctest --test-dir build-tests --output-on-failure
```

Or directly with GCC/Clang:

```sh
c++ -std=c++17 -O3 -Wall -Wextra -Wpedantic Source/dsp/{HarmonicDictionary,NoteTracker,SpectralDetector}.cpp Tests/CoreTests.cpp -o /tmp/gtm-tests
/tmp/gtm-tests
```

Tests include a 48 kHz asynchronous worker chord/release/reset integration test and cover synthetic single-note, triad and six-note signals, steady-state and transient false notes, release, silence, bounded queue order, 44.1/48 kHz resampling, and gdi2m decoder chord/flush behavior. Real DI recordings, actual trained inference, MIDI routing and VST3 host validation are still required before release. See upstream parity tests for comparison against PyTorch.

## Licensing

The adapted gdi2m files retain Maxim Mashkov's MIT license. JUCE is separately licensed; consult [JUCE licensing](https://juce.com/get-juce/) before distribution. The project's own license has not yet been selected. No pretrained weights are redistributed.
