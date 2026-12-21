#pragma once
#include "Gdi2mDetector.h"
#include "SpectralDetector.h"
#include "SpscQueue.h"
#include "../../ThirdParty/gdi2m/Resampler.h"
#include <atomic>
#include <mutex>
#include <thread>
#include <cstdint>

namespace gtm {
enum class Algorithm { spectral=0, gdi2m=1 };
struct AudioPacket {
    static constexpr int length=128;
    std::array<float,length> samples{};
    int count=0;
    uint64_t epoch=0;
    Algorithm algorithm=Algorithm::spectral;
    float highPassHz=0.f;
    bool adaptiveNoise=false;
    float gateDb=-48.f, sensitivity=.5f;
};
struct EventPacket {
    uint64_t epoch=0;
    NoteEvent event;
};

class AnalysisEngine {
public:
    AnalysisEngine()=default;
    ~AnalysisEngine();
    void prepare(double rate);
    void stop();
    bool submit(const AudioPacket& p) noexcept { return input_.push(p); }
    bool receive(EventPacket& p) noexcept { return output_.pop(p); }
    uint64_t overflowEpoch() const noexcept { return overflow_.load(); }
    void requestModel(std::filesystem::path path);
    uint64_t modelRevision() const noexcept { return revision_.load(); }
    std::string status() const;
    bool running() const noexcept { return active_.load(); }
private:
    void run();
    void setStatus(std::string text);
    SpscQueue<AudioPacket,64> input_;
    SpscQueue<EventPacket,512> output_;
    std::atomic<bool> stop_{false},active_{false};
    std::atomic<uint64_t> overflow_{0}, revision_{1};
    std::thread thread_;
    mutable std::mutex requestMutex_, statusMutex_;
    std::filesystem::path requestedPath_;
    std::string status_="No gdi2m model loaded";
    double rate_=48000;
};
}
