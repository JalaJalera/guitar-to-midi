#pragma once
#include "HarmonicDictionary.h"
#include "NoteTracker.h"

namespace gtm {
// A bright string can leave energy at 2f and 3f after the dictionary fit.
// Use measured peak levels because NNLS has already subtracted part of
// each overtone from the upper note's coefficient.
class HarmonicGuard {
public:
    HarmonicGuard() {
        for (int i = 0; i < noteCount; ++i)
            bins_[i] = int(std::round(frequency(i + minNote) * HarmonicDictionary::fftSize / modelRate));
    }

    void reset() noexcept { history_ = {}; cursor_ = 0; }

    Activations filter(Activations fit, const float* spectrum, const NoteTracker& tracker) noexcept {
        Activations levels{};
        for (int i = 0; i < noteCount; ++i)
            levels[i] = spectrum[bins_[i]];

        // Partial attack windows can spread one peak over several pitches.
        // Reject candidates on a clear slope, allowing for small tuning offsets.
        for (int i = 0; i < noteCount; ++i) {
            if (tracker.active(i) || fit[i] <= 0.f) continue;
            const int bin = bins_[i];
            const int offset = std::max(2, int(.015f * bin));
            if (std::max(spectrum[bin-offset], spectrum[bin+offset]) > 1.15f * levels[i])
                fit[i] = 0.f;
        }

        for (int upper = 12; upper < noteCount; ++upper) {
            if (fit[upper] <= 0.f || tracker.active(upper)) continue;
            for (int interval : {12, 19}) {
                const int lower = upper - interval;
                if (lower < 0 || fit[lower] < .25f * levels[lower]) continue;
                if (levels[upper] >= .92f * levels[lower]) continue;

                // Preserve notes with a strong harmonic series of their own.
                const int bin = bins_[upper];
                if ((2 * bin < HarmonicDictionary::bins && spectrum[2 * bin] > .42f * levels[upper]) ||
                    (3 * bin < HarmonicDictionary::bins && spectrum[3 * bin] > .30f * levels[upper])) continue;

                // A new pick can raise the upper peak independently while
                // the lower string sustains. Compare against ~85 ms ago.
                const auto& past = history_[cursor_];
                if (past[lower] > .6f * levels[lower] &&
                    levels[upper] > 1.6f * past[upper]) continue;

                fit[upper] = 0.f;
                break;
            }
        }
        history_[cursor_] = levels;
        cursor_ = (cursor_ + 1) % history_.size();
        return fit;
    }
private:
    std::array<int, noteCount> bins_{};
    std::array<Activations, 8> history_{};
    size_t cursor_ = 0;
};
}
