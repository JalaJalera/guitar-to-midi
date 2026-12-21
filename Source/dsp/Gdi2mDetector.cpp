#include "Gdi2mDetector.h"
#if GTM_ENABLE_GDI2M
#include "../../ThirdParty/gdi2m/FrontEnd.h"
#include "../../ThirdParty/gdi2m/Decoder.h"
#include <juce_core/juce_core.h>
#if GTM_BUNDLED_MODEL
#define ORT_API_MANUAL_INIT
#include "BundledRuntime.h"
#endif
#include <onnxruntime_cxx_api.h>
#include <stdexcept>
#include <vector>

namespace gtm {
namespace {
#if GTM_BUNDLED_MODEL
// Initialise once on the worker. Keep the CPU runtime loaded for the life
// of the process so graph sessions in other instances remain valid.
void initialiseRuntime() {
    static const auto runtime = [] {
        const auto dll = binaryDirectory() / "onnxruntime.dll";
        auto handle = LoadLibraryExW(dll.c_str(), nullptr,
                        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!handle) throw std::runtime_error("Check bundled ONNX DLL and Visual C++ x64 runtime");
        auto getBase = reinterpret_cast<decltype(&OrtGetApiBase)>(GetProcAddress(handle, "OrtGetApiBase"));
        const auto* api = getBase ? getBase()->GetApi(ORT_API_VERSION) : nullptr;
        if (!api) {
            FreeLibrary(handle);
            throw std::runtime_error("Incompatible ONNX Runtime");
        }
        Ort::InitApi(api);
        return handle;
    }();
    (void) runtime;
}
#endif
using Shape = std::vector<int64_t>;
size_t elements(const Shape& shape) {
    size_t size=1;
    for (auto dim:shape) {
        if (dim <= 0 || dim > 10000000 || size > 10000000 / size_t(dim))
            throw std::runtime_error("Expected bounded static tensor dimensions");
        size *= size_t(dim);
    }
    return size;
}
void check(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
float readNumber(const juce::var& cfg, const char* key, float fallback) {
    auto x = cfg.getProperty(key, juce::var());
    return (x.isDouble() || x.isInt() || x.isInt64() || x.isBool()) ? float(x) : fallback;
}
int frames(float ms, float frameMs) { return std::max(1, int(ms/frameMs + .5f)); }
juce::String jucePath(const std::filesystem::path& path) {
    return juce::String::fromUTF8(path.u8string().c_str());
}
}
struct Gdi2mDetector::Impl {
    Ort::Env env{ORT_LOGGING_LEVEL_WARNING, "GuitarToMidi"};
    std::unique_ptr<Ort::Session> session;
    Ort::MemoryInfo memory = Ort::MemoryInfo::CreateCpu(OrtDeviceAllocator, OrtMemTypeCPU);
    gdi2m::FrontEnd front;
    std::unique_ptr<gdi2m::Decoder> decoder;
    std::vector<std::string> inputNames, outputNames;
    std::vector<const char*> inputPointers, outputPointers;
    std::vector<Shape> inputShapes, outputShapes;
    std::vector<std::vector<float>> states[2], heads;
    std::vector<gdi2m::Decoder::Note> emitted;
    std::vector<float> audio;
    size_t position = 0, headCount = 0;
    int current = 0, frame = 0;
    float envPower = 0.f;

    void load(const std::filesystem::path& path) {
        auto json = path; json.replace_extension(".json");
        auto frontPath = path.parent_path() / (path.stem().u8string() + "_front.bin");
        juce::var sidecar;
        auto parsed = juce::JSON::parse(juce::File(jucePath(json)).loadFileAsString(), sidecar);
        check(parsed.wasOk() && sidecar.isObject(), "Missing or invalid matching gdi2m JSON sidecar");
        check(bool(sidecar.getProperty("trained", false)), "gdi2m export is not marked trained; export a trained checkpoint");
        auto cfg = sidecar.getProperty("config", {});
        check(cfg.isObject() && readNumber(cfg,"sample_rate",0)==modelRate, "Expected 24 kHz gdi2m export");
        // Use the identical upstream exported FFT windows and filter bank,
        // checked against the golden test frames from the paired export.
        const auto frontFile = juce::File(jucePath(frontPath));
        juce::MemoryBlock bytes;
        check(frontFile.getSize() > 0 && frontFile.getSize() < 64*1024*1024 &&
              frontFile.loadFileAsData(bytes), "Missing or oversized _front.bin file");
        std::string err;
        if (!front.loadMemory(bytes.getData(), bytes.getSize(), err)) throw std::runtime_error(err);
        double maxError = 0;
        check(front.check(maxError) && maxError < 1.e-3, "gdi2m front end golden-frame parity failed");
        check(front.hop() > 0 && front.hop() <= 2048, "Unexpected gdi2m hop");
        Ort::SessionOptions options;
        options.SetIntraOpNumThreads(1);
        options.SetInterOpNumThreads(1);
        options.SetExecutionMode(ORT_SEQUENTIAL);
        options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
        session = std::make_unique<Ort::Session>(env, path.c_str(), options);
        Ort::AllocatorWithDefaultOptions allocator;
        for (size_t i=0; i<session->GetInputCount(); ++i) {
            inputNames.emplace_back(session->GetInputNameAllocated(i,allocator).get());
            auto typeInfo=session->GetInputTypeInfo(i); auto info=typeInfo.GetTensorTypeAndShapeInfo();
            check(info.GetElementType()==ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT,"Non-float model input");
            inputShapes.push_back(info.GetShape());
            elements(inputShapes.back());
        }
        for (size_t i=0; i<session->GetOutputCount(); ++i) {
            outputNames.emplace_back(session->GetOutputNameAllocated(i,allocator).get());
            auto typeInfo=session->GetOutputTypeInfo(i); auto info=typeInfo.GetTensorTypeAndShapeInfo();
            check(info.GetElementType()==ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT,"Non-float model output");
            outputShapes.push_back(info.GetShape());
            elements(outputShapes.back());
        }
        check(inputNames.size()>1 && inputNames[0]=="spec", "Expected streaming spec input");
        check(outputNames.size()>=2 && outputNames[0]=="onset" && outputNames[1]=="sustain", "Expected onset and sustain outputs");
        check(inputShapes[0]==Shape{1, front.channels(), front.bins(), 1}, "Graph/front-end dimensions disagree");
        size_t stateCount=inputNames.size()-1;
        check(outputNames.size()>=stateCount+2,"Missing state tensors");
        headCount=outputNames.size()-stateCount;
        int pitches=int(elements(outputShapes[0]));
        check(outputShapes[0]==Shape{1,pitches} && outputShapes[1]==outputShapes[0],"Bad pitch head dimensions");
        int pitchMin=int(readNumber(cfg,"min_pitch",36));
        check(pitchMin>=0 && pitchMin+pitches<=128,"Bad pitch range");
        for (size_t j=0;j<stateCount;++j) {
            check(inputNames[j+1]=="state_in_"+std::to_string(j) &&
                  outputNames[headCount+j]=="state_out_"+std::to_string(j) &&
                  inputShapes[j+1]==outputShapes[headCount+j],"Cache tensor contract mismatch");
            for (auto& bank:states) bank.emplace_back(elements(inputShapes[j+1]),0.f);
        }
        for (size_t j=0;j<headCount;++j) heads.emplace_back(elements(outputShapes[j]),0.f);
        for (const auto& name:inputNames) inputPointers.push_back(name.c_str());
        for (const auto& name:outputNames) outputPointers.push_back(name.c_str());
        gdi2m::DecoderConfig dc;
        const float ms=1000.f*front.hop()/modelRate;
        dc.minPitch=pitchMin;
        dc.threshold=std::clamp(readNumber(cfg,"onset_threshold",dc.threshold),.01f,.99f);
        dc.rearmFrac=std::clamp(readNumber(cfg,"rearm_frac",dc.rearmFrac),0.f,1.f);
        dc.susOff=std::clamp(readNumber(cfg,"sus_off",dc.susOff),0.f,1.f);
        dc.confirm=std::clamp(readNumber(cfg,"onset_confirm",dc.confirm),0.f,1.f);
        dc.confirmCancel=readNumber(cfg,"onset_confirm_cancel",0.f)!=0.f;
        dc.minGap=frames(std::clamp(readNumber(cfg,"min_gap_ms",10.7f),0.f,5000.f),ms);
        dc.offHold=frames(std::clamp(readNumber(cfg,"off_hold_ms",42.7f),0.f,5000.f),ms);
        decoder=std::make_unique<gdi2m::Decoder>(pitches,dc);
        audio.assign(size_t(front.hop()),0.f);
        emitted.reserve(size_t(pitches)*3);
        reset();
    }
    void reset() {
        for(auto& bank:states) for(auto& state:bank) std::fill(state.begin(),state.end(),0.f);
        front.reset(); decoder->reset();
        position=0; frame=0; current=0; envPower=0;
    }
    Ort::Value tensor(float* data, const Shape& shape) {
        return Ort::Value::CreateTensor<float>(memory,data,elements(shape),shape.data(),shape.size());
    }
    Events push(float sample, float gateDb) {
        audio[position++]=sample;
        envPower += .003f*(sample*sample-envPower);
        if(position<audio.size()) return {};
        position=0;
        float* spec=const_cast<float*>(front.push(audio.data()));
        std::vector<Ort::Value> ins,outs;
        ins.reserve(inputShapes.size()); outs.reserve(outputShapes.size());
        ins.emplace_back(tensor(spec,inputShapes[0]));
        const int next=1-current;
        for(size_t i=0;i<states[current].size();++i)
            ins.emplace_back(tensor(states[current][i].data(),inputShapes[i+1]));
        for(size_t i=0;i<headCount;++i)
            outs.emplace_back(tensor(heads[i].data(),outputShapes[i]));
        for(size_t i=0;i<states[next].size();++i)
            outs.emplace_back(tensor(states[next][i].data(),outputShapes[headCount+i]));
        session->Run(Ort::RunOptions{nullptr},inputPointers.data(),ins.data(),ins.size(),
                    outputPointers.data(),outs.data(),outs.size());
        current=next;
        emitted.clear();
        // Do not change the learned onset/sustain decision boundaries.
        // A user gate can suppress/release notes on a silent input.
        const float amplitude=std::sqrt(std::max(0.f,envPower));
        if(amplitude < dbToGain(gateDb)) {
            decoder->flush(frame,emitted); decoder->reset();
        } else decoder->step(frame,heads[0].data(),heads[1].data(),emitted);
        ++frame;
        Events events;
        for(const auto& e:emitted) events.add(e.pitch,e.on,e.on ? velocity(amplitude) : 0);
        return events;
    }
};
Gdi2mDetector::Gdi2mDetector()=default;
Gdi2mDetector::~Gdi2mDetector()=default;
bool Gdi2mDetector::compiledIn() noexcept { return true; }
bool Gdi2mDetector::ready() const noexcept { return bool(impl_); }
bool Gdi2mDetector::load(const std::filesystem::path& path,std::string& error) {
    impl_.reset();
    if(path.empty()) { error="No gdi2m model selected"; return false; }
    try {
#if GTM_BUNDLED_MODEL
        initialiseRuntime();
#endif
        auto candidate=std::make_unique<Impl>();
        candidate->load(path);
        impl_=std::move(candidate);
        return true;
    }
    catch(const std::exception& e) { error=e.what(); return false; }
}
void Gdi2mDetector::reset() { if(impl_) impl_->reset(); }
Events Gdi2mDetector::push(float sample,float gateDb) { return impl_ ? impl_->push(sample,gateDb) : Events{}; }
}
#else
namespace gtm {
struct Gdi2mDetector::Impl {};
Gdi2mDetector::Gdi2mDetector()=default;
Gdi2mDetector::~Gdi2mDetector()=default;
bool Gdi2mDetector::compiledIn() noexcept { return false; }
bool Gdi2mDetector::ready() const noexcept { return false; }
bool Gdi2mDetector::load(const std::filesystem::path&,std::string& error) { error="Built without ONNX Runtime"; return false; }
void Gdi2mDetector::reset() {}
Events Gdi2mDetector::push(float,float) { return {}; }
}
#endif
