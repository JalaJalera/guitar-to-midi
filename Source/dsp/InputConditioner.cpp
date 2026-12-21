#include "InputConditioner.h"

namespace gtm {
void InputConditioner::configure(float hz, bool adaptive, float gateDb) noexcept {
    enabled = adaptive;
    // Limit learning to quiet material, even with a very high manual gate.
    learnLimit = dbToGain(std::min(-42.f,gateDb + 6.f));
    learnLimit *= learnLimit;
    hz = std::clamp(hz,0.f,60.f);
    if (hz == cutoff) return;
    targetWet = hz > 0 ? 1.f : 0.f;
    if (cutoff < 0) wet = targetWet;
    cutoff = hz;
    // Keep filtering during bypass so enabling it doesn't inject a DC step.
    const double k = std::tan(double(pi) * (hz > 0 ? hz : 35.f) / modelRate);
    const double damping = std::sqrt(2.0) * k;
    b0 = 1.0 / (1.0 + damping + k*k);
    a1 = 2.0 * (k*k - 1.0) * b0;
    a2 = (1.0 - damping + k*k) * b0;
}

void InputConditioner::observe(float power) noexcept {
    // Minimum of the last second of 20 ms blocks. Wait 200 ms before
    // adapting, and freeze during sustained material above the learn limit.
    powers[index] = power;
    index = (index + 1) % int(powers.size());
    filled = std::min(filled + 1, int(powers.size()));
    if (filled < 10) return;
    const float minimum = *std::min_element(powers.begin(),powers.begin()+filled);
    if (minimum <= learnLimit)
        floorPower += (minimum < floorPower ? .5f : .1f) * (minimum - floorPower);
}

float InputConditioner::process(float x) noexcept {
    if (!std::isfinite(x)) x = 0;
    const double y = b0*x + z1;
    z1 = -2.0*b0*x - a1*y + z2;
    z2 = b0*x - a2*y;
    wet += std::clamp(targetWet - wet, -1.f/120, 1.f/120);
    const float filtered = wet == 0 ? x : float(x + wet*(y-x));
    const float p = filtered*filtered;
    sum += p;
    if (++samples == modelRate/50) {
        if (std::abs(z1)+std::abs(z2) < 1.e-25) z1=z2=0;
        if (envelope < 1.e-20f) envelope=0;
        if (floorPower < 1.e-20f) floorPower=0;
        observe(float(sum / samples));
        sum = 0;
        samples = 0;
    }
    // A fast peak follower opens the soft expander for pick transients.
    // 20 ms power decay, ~0.25 ms gain attack and ~35 ms gain release.
    envelope = std::max(p, envelope * .99791884f);
    const float noise = std::min(floorPower,learnLimit);
    const float mix = noise > 1.e-14f
        ? std::clamp((envelope/noise - 9.f)/27.f, 0.f, 1.f) : 1.f;
    const float target = enabled ? .25f + .75f*mix : 1.f;
    gain += (target > gain ? .15352f : .00119f) * (target - gain);
    if (!enabled && gain > .99999f) gain = 1.f;
    return filtered*gain;
}
}
