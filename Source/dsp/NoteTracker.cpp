#include "NoteTracker.h"

namespace gtm {
Events NoteTracker::update(const Activations& strength, float gateDb, float sensitivity) noexcept {
    Events events;
    const float largest = *std::max_element(strength.begin(), strength.end());
    peak_ = std::max(largest, peak_ * .92f);
    const float threshold = std::max(dbToGain(gateDb), peak_ * (0.32f - 0.20f * std::clamp(sensitivity, 0.f, 1.f)));
    for (int i = 0; i < noteCount; ++i) {
        auto& row = rows_[i];
        const float value = strength[i];
        if (!row.active) {
            row.attack = value >= threshold ? row.attack + 1 : 0;
            if (row.attack >= 4) {
                row = {true, 0, 0};
                events.add(i + minNote, true, velocity(value));
            }
        } else {
            row.release = value < threshold * .7f ? row.release + 1 : 0;
            if (row.release >= 4) {
                row = {};
                events.add(i + minNote, false);
            }
        }
    }
    return events;
}
}
