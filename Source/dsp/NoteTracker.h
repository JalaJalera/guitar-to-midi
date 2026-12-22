#pragma once
#include "Types.h"

namespace gtm {
// Independent pitch rows allow chords, not just the strongest pitch.
// Hysteresis and consecutive-frame debounce suppress flicker.
class NoteTracker {
public:
    void reset() noexcept { rows_ = {}; peak_ = 0.f; }
    bool active(int index) const noexcept { return rows_[index].active; }
    Events update(const Activations& strength, float gateDb, float sensitivity) noexcept;
private:
    struct Row { bool active = false; int attack = 0, release = 0; };
    std::array<Row, noteCount> rows_{};
    float peak_ = 0.f;
};
}
