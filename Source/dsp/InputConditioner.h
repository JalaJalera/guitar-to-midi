#pragma once
#include "Types.h"

namespace gtm {
// Mono analysis path only. Runs at modelRate after resampling.
class InputConditioner {
public:
    void reset() noexcept { *this = InputConditioner{}; }
    void configure(float cutoffHz, bool adaptive, float gateDb) noexcept;
    float process(float sample) noexcept;

private:
    void observe(float power) noexcept;
    // Butterworth high-pass, transposed direct form II.
    double b0 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    float cutoff = -1, wet = 0, targetWet = 0;
    bool enabled = false;
    float learnLimit = 0, gain = 1, envelope = 0, floorPower = 0;
    double sum = 0;
    int samples = 0, index = 0, filled = 0;
    std::array<float, 50> powers{};
};
}
