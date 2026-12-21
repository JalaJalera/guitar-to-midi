#include "AnalysisEngine.h"
#include <chrono>
#include "InputConditioner.h"
#if GTM_BUNDLED_MODEL
#include "BundledRuntime.h"
#endif

namespace gtm {
AnalysisEngine::~AnalysisEngine() { stop(); }
void AnalysisEngine::prepare(double rate) {
    stop(); rate_=rate;
    input_.clear(); output_.clear(); overflow_=0;
    stop_=false; active_=true;
    thread_=std::thread([this]{run();});
}
void AnalysisEngine::stop() {
    stop_=true;
    if(thread_.joinable()) thread_.join();
    active_=false;
}
void AnalysisEngine::requestModel(std::filesystem::path path) {
    std::lock_guard<std::mutex> lock(requestMutex_);
    requestedPath_=std::move(path);
    ++revision_;
}
std::string AnalysisEngine::status() const {
    std::lock_guard<std::mutex> lock(statusMutex_);
    return status_;
}
void AnalysisEngine::setStatus(std::string text) {
    std::lock_guard<std::mutex> lock(statusMutex_);
    status_=std::move(text);
}
void AnalysisEngine::run() {
    try {
        SpectralDetector spectral;
        InputConditioner input;
        Gdi2mDetector neural;
        gdi2m::Resampler resampler;
        std::string error;
        if (!resampler.init(int(std::lround(rate_)),modelRate,AudioPacket::length,error)) {
            setStatus("Analysis unavailable: "+error); active_=false; return;
        }
        std::vector<float> converted(resampler.maxOutputFor(AudioPacket::length));
        uint64_t epoch=0, loadedRevision=0;
        bool discard=false;
        while(!stop_.load()) {
            const auto requested=revision_.load();
            if(requested!=loadedRevision) {
                std::filesystem::path path;
                {
                    std::lock_guard<std::mutex> lock(requestMutex_);
                    path=requestedPath_;
                    loadedRevision=revision_.load();
                }
#if GTM_BUNDLED_MODEL
                // Empty preset paths always resolve relative to this installation.
                if (path.empty()) path = bundledModel();
#endif
                // During a model load, audio may continue. Only the neural
                // mode requires loading; a bounded queue and epoch resets
                // prevent stale note events from reaching the MIDI output.
                if(path.empty()) { neural.load({},error); setStatus(neural.compiledIn() ? "Select a trained gdi2m .onnx export" : "gdi2m disabled in this build"); }
                else {
                    setStatus("Loading gdi2m model...");
                    error.clear();
                    if(neural.load(path,error)) setStatus("gdi2m ready");
                    else setStatus("gdi2m unavailable: "+error);
                }
                epoch=0;
            }
            AudioPacket packet;
            if(!input_.pop(packet)) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                continue;
            }
            if(packet.epoch!=epoch) {
                epoch=packet.epoch; discard=false;
                resampler.reset(); input.reset(); spectral.reset(); neural.reset();
            }
            if(discard || (packet.algorithm==Algorithm::gdi2m && !neural.ready())) continue;
            input.configure(packet.highPassHz,packet.adaptiveNoise,packet.gateDb);
            auto size=resampler.process(packet.samples.data(),size_t(packet.count),converted.data(),converted.size());
            for(size_t i=0;i<size && !discard;++i) {
                const float sample=input.process(converted[i]);
                Events result;
                try {
                    result=packet.algorithm==Algorithm::spectral
                        ? spectral.push(sample,packet.gateDb,packet.sensitivity)
                        : neural.push(sample,packet.gateDb);
                } catch(const std::exception& e) {
                    setStatus(std::string("Inference error: ")+e.what()); discard=true;
                    overflow_=epoch;
                    // Invalidate only the failed neural instance; allow the
                    // statistical backend to remain usable.
                    if(packet.algorithm==Algorithm::gdi2m) {
                        std::string unused;
                        neural.load({},unused);
                    }
                    break;
                }
                for(int j=0;j<result.size;++j) {
                    if(!output_.push({epoch,result.data[j]})) {
                        overflow_=epoch; discard=true; break;
                    }
                }
            }
        }
    } catch(const std::exception& e) { setStatus(std::string("Analysis worker failed: ")+e.what()); }
    active_=false;
}
}
