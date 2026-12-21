#pragma once
#include "Types.h"
#include <vector>

namespace gtm {
// Sparse, non-negative least-squares fit of a magnitude spectrum by
// harmonic combs. Each note has several spectral roll-off templates.
class HarmonicDictionary {
public:
    static constexpr int fftSize = 8192, windowSize = 2048;
    static constexpr int bins = 2049; // analyse up to 6 kHz
    HarmonicDictionary();
    Activations fit(const float* magnitudes) noexcept;
private:
    struct Weight { int bin; float value; };
    struct Template {
        int note;
        std::vector<Weight> weights;
        float normSquared = 0;
        float fundamental = 0;
        int fundamentalBin = 0;
    };
    void addTemplate(int note, float exponent, bool pure);
    std::vector<Template> dictionary_;
    std::vector<float> coefficients_;
    std::array<float, bins> residual_{};
};
}
