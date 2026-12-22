# Guitar to MIDI

A JUCE 8 VST3 audio effect that transcribes **polyphonic** guitar DI to MIDI note-on/note-off messages in real time. Route the effect's MIDI output to a virtual instrument in a compatible DAW. No Python process or audio-device capture is required at runtime.

## Algorithms

| Backend | Method | Dependencies | Current status |
|---|---|---|---|
| Harmonic NNLS (default) | Causal STFT magnitude, sparse harmonic dictionary, L1-regularised non-negative least squares (greedy coordinate descent), independent note state machines | None beyond JUCE | Synthetic chord tests pass |
| gdi2m | Streaming causal neural network from [Maxim Mashkov's gdi2m](https://github.com/maximmashkov1/gdi2m), with original FFT/filterbank, resampler, streaming cache contract and onset/sustain decoder | ONNX Runtime and trained model export | Tested on a synthetic strum with the upstream release model on Linux. Windows host test pending |

### Build the standalone app and VST3

Use Git, CMake 3.22+, a C++17 compiler and the [JUCE Linux dependencies](https://github.com/juce-framework/JUCE/blob/8.0.8/docs/Linux%20Dependencies.md). On Arch Linux you can install the build tools and libraries with

```sh
sudo pacman -S --needed base-devel git cmake ninja pkgconf alsa-lib freetype2 fontconfig libx11 libxext libxinerama libxrandr libxcursor libxrender libxi libxcomposite mesa libglvnd
```

For a new checkout, fetch only the JUCE 8.0.8 submodule for the default Harmonic NNLS build.

```sh
git clone --recurse-submodules=ThirdParty/JUCE https://github.com/JalaJalera/guitar-to-midi.git
cd guitar-to-midi
```

For an existing checkout, run `git pull --ff-only` and `git submodule update --init ThirdParty/JUCE` from the repository root. You can also pass `-DJUCE_SOURCE_DIR=/path/to/JUCE` to CMake for an existing JUCE tree. A source ZIP omits submodule contents.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DGTM_ENABLE_GDI2M=OFF
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
"./build/GuitarToMidi_artefacts/Release/Standalone/Guitar to MIDI"
```

For the app alone, use `cmake --build build --target GuitarToMidi_Standalone --parallel 4`. For the plugin alone, use target `GuitarToMidi_VST3`. The DSP tests can still run without either submodule (see below).

### Optional neural backend

New build directories default to gdi2m **off**. CMake keeps the setting in existing build directories. Enabling gdi2m requires a compiled ONNX Runtime SDK. Choose one of the following options.

**System package (Arch Linux)**

```sh
sudo pacman -S --needed onnxruntime-cpu
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DGTM_ENABLE_GDI2M=ON -DONNXRUNTIME_ROOT=/usr
```

**Pinned ONNX Runtime v1.20.1 submodule (Linux)**

This longer build requires Python 3, CMake 3.26+ and network access for upstream dependencies. The helper initializes the runtime checkout if missing, builds the shared CPU library and installs it under `build-ort/sdk` in the project. After updating the project, repeat the submodule update to follow the pinned revision.

```sh
git submodule update --init ThirdParty/onnxruntime
bash scripts/build-onnxruntime.sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DGTM_ENABLE_GDI2M=ON -DONNXRUNTIME_ROOT="$PWD/build-ort/sdk"
```

With either option, run `cmake --build build --parallel 4` again. The trained gdi2m export is separate from the runtime (see below). Keep the SDK accessible when running the app or plugin.

The VST3 bundle is under `build/GuitarToMidi_artefacts/Release/VST3/` (configuration may differ). Copy it to the DAW's VST3 search path, e.g. `~/.vst3/` on Linux. Ensure the ONNX Runtime shared library remains accessible to the DAW (Windows DLL alongside plugin binary or on PATH; Linux/macOS runtime on library search path). The build's RPATH points to the selected local SDK; this is not yet a portable installer.

### Using the plugin

1. Insert the VST3 on an audio track receiving a clean mono guitar DI. Enable input monitoring in the DAW.
2. Select the plugin as the MIDI source for an instrument/MIDI track and enable that track's input monitoring. MIDI routing differs by host; some hosts do not expose event output from audio effects.
3. Choose Harmonic NNLS or gdi2m. Adjust input gate (dBFS), spectral sensitivity (NNLS only), and MIDI output channel. Dry monitoring is off by default to avoid doubling the instrument with the guitar sound.
4. For gdi2m, choose a trained `.onnx` export (see below). The status indicates model readiness or a loading error. The plugin does **not** substitute NNLS for a missing neural model.

Chords are represented as independent MIDI notes on one channel (not per-string MIDI). The default NNLS range is MIDI 36–88; the neural range comes from exporter metadata. Pitch bends, string identity, MPE, and same-pitch re-plucking while an NNLS note remains above the threshold are not yet supported. Neural onset decoder can retrigger notes. Use direct input, not a distorted amp signal.

### Input preprocessing

Both detectors receive the same mono audio after resampling to 24 kHz. The new controls default to bypass. They do not affect dry monitoring or add a lookahead buffer.

- **High-pass** sets a second-order Butterworth filter from 1 to 60 Hz. Zero bypasses it. Try 25–35 Hz for low-frequency rumble.
- **Adaptive noise reduction** is a soft downward expander. It estimates the background from the quietest 20 ms RMS block over the last second, starting after 200 ms. Learning is limited to 6 dB above the input gate, capped at -42 dBFS. It attenuates quiet passages by up to 12 dB. Give it a second of muted strings. Disable it if quiet notes die away too quickly.

At 35 Hz the filter measured -18.66 dB at 12 Hz and -0.13 dB at 82.41 Hz. The adaptive stage reduced stationary synthetic noise by about 12 dB with filtering enabled. On one synthetic clean strum, 35 Hz removed a false F-sharp but also lost E3 and retained the low-E retrigger. This is a tradeoff on a single fixture, not evidence of improved accuracy on real guitars. Leave both stages off for a baseline.

### Windows preview with a bundled model

See [Windows installation and routing](docs/Windows-install.txt). The 0.3.0 Windows preview includes the trained export from [gdi2m 0.1.0](https://github.com/maximmashkov1/gdi2m/releases/tag/0.1.0) and ONNX Runtime CPU 1.20.1. It defaults to neural transcription. Use a fresh instance to avoid restoring an old preset. The preview ZIP contains its own MinGW build recipe using JUCE 7.0.12. The main project keeps JUCE 8.0.8.

To package your own compatible export with MSVC, initialise JUCE and configure a fresh Windows build with `-DGTM_ENABLE_GDI2M=ON -DONNXRUNTIME_ROOT=C:/path/to/ort -DGTM_MODEL_DIR=C:/path/to/model`. Build the Release GuitarToMidi_VST3 target. This option builds VST3 only. Copy the full bundle to preserve its Resources directory. The regular builds without GTM_MODEL_DIR retain manual selection and the spectral default.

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
    HarmonicGuard.h         NNLS overtone rejection before note attacks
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

NNLS checks new note candidates at +12 and +19 semitones against the lower string. A weaker peak can pass if it has strong harmonics of its own or rises independently over the previous eight hops (~85 ms). The check uses past frames only and leaves active notes alone. A quieter octave or twelfth picked simultaneously with the root can still be suppressed, and very strong overtones can still trigger.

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

Tests include a 48 kHz asynchronous worker chord/release/reset integration test and cover synthetic single-note, triad and six-note signals, steady-state and transient false notes, release, silence, bounded queue order, 44.1/48 kHz resampling, and gdi2m decoder chord/flush behavior. Real DI recordings, MIDI routing and VST3 host validation are still required before release. See upstream parity tests for comparison against PyTorch.

## Licensing

The adapted gdi2m files retain Maxim Mashkov's MIT license. JUCE is separately licensed; consult [JUCE licensing](https://juce.com/get-juce/) before distribution. The project's own license has not yet been selected. The repository contains no weights. The separate Windows preview includes upstream model resources and attribution.
