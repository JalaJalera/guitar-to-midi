#pragma once
#include "HarmonicDictionary.h"
#include "NoteTracker.h"
#include "HarmonicGuard.h"
#include "../../ThirdParty/gdi2m/FrontEnd.h"

namespace gtm {
class SpectralDetector {
public:
    static constexpr int hop = 256; // ~10.7 ms at 24 kHz
    SpectralDetector();
    void reset() noexcept;
    // Returns events only when a new analysis frame is complete.
    Events push(float sample, float gateDb, float sensitivity) noexcept;
private:
    Events analyse(float gateDb, float sensitivity) noexcept;
    HarmonicDictionary dictionary_;
    NoteTracker tracker_;
    HarmonicGuard guard_;
    gdi2m::Fft fft_;
    std::array<float, HarmonicDictionary::windowSize> history_{}, window_{};
    std::array<float, HarmonicDictionary::fftSize> fftInput_{};
    std::array<float, HarmonicDictionary::bins> magnitude_{};
    int cursor_ = 0, count_ = 0, sinceFrame_ = 0;
    float windowSum_ = 0;
};
}
