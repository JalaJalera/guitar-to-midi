#include "HarmonicDictionary.h"

namespace gtm {
namespace {
float sinc(float x) { return std::abs(x) < 1.e-5f ? 1.f : std::sin(pi*x)/(pi*x); }
// Normalised magnitude of a Hann-windowed sinusoid at a fractional
// FFT bin offset. The FFT is zero padded, not extra observed audio.
float hannLobe(float x) {
    return std::abs(sinc(x) + .5f * (sinc(x-1) + sinc(x+1)));
}
}
HarmonicDictionary::HarmonicDictionary() {
    for (int n = minNote; n <= maxNote; ++n) {
        addTemplate(n, 1.0f, true);
        addTemplate(n, 1.5f, false);
        addTemplate(n, .65f, false);
    }
    coefficients_.resize(dictionary_.size());
}

void HarmonicDictionary::addTemplate(int note, float exponent, bool pure) {
    Template t{};
    t.note = note;
    std::array<float, bins> dense{};
    const float binHz = float(modelRate) / fftSize;
    const float width = float(fftSize) / windowSize;
    t.fundamentalBin = int(std::round(frequency(note) / binHz));
    for (int h = 1; h <= (pure ? 1 : 10); ++h) {
        const float center = h * frequency(note) / binHz;
        if (center >= bins - 1) break;
        const float amplitude = std::pow(float(h), -exponent);
        const int lo = std::max(1, int(std::floor(center - 2*width)));
        const int hi = std::min(bins-1, int(std::ceil(center + 2*width)));
        for (int b = lo; b <= hi; ++b)
            dense[b] += amplitude * hannLobe((b-center)/width);
    }
    for (int b = 1; b < bins; ++b) {
        if (dense[b] > 1.e-4f) {
            t.weights.push_back({b, dense[b]});
            t.normSquared += dense[b]*dense[b];
        }
    }
    t.fundamental = dense[t.fundamentalBin];
    dictionary_.push_back(std::move(t));
}

Activations HarmonicDictionary::fit(const float* magnitudes) noexcept {
    std::copy_n(magnitudes, bins, residual_.begin());
    std::fill(coefficients_.begin(), coefficients_.end(), 0.f);
    float maxMagnitude = 0.f;
    for (int b = 1; b < bins; ++b) maxMagnitude = std::max(maxMagnitude, magnitudes[b]);
    // Greedy coordinate descent: select the coordinate that reduces the
    // residual sum of squares most. L1 penalty discourages extra pitches.
    const float penalty = 0.045f * maxMagnitude;
    for (int iteration = 0; iteration < 26; ++iteration) {
        float bestGain = 0.f, bestDelta = 0.f;
        size_t best = 0;
        for (size_t j = 0; j < dictionary_.size(); ++j) {
            const auto& t = dictionary_[j];
            float dot = -penalty * t.normSquared;
            for (const auto& w : t.weights) dot += w.value * residual_[w.bin];
            const float delta = std::max(-coefficients_[j], dot / t.normSquared);
            const float gain = 2*delta*dot - delta*delta*t.normSquared;
            if (gain > bestGain) { bestGain = gain; bestDelta = delta; best = j; }
        }
        if (bestGain < 1.e-9f) break;
        coefficients_[best] += bestDelta;
        for (const auto& w : dictionary_[best].weights) residual_[w.bin] -= bestDelta * w.value;
    }
    Activations result{};
    for (size_t j = 0; j < dictionary_.size(); ++j)
        result[dictionary_[j].note-minNote] += coefficients_[j];
    return result;
}
}
