#pragma once
#include <array>
#include <algorithm>
#include <cmath>

namespace gtm {
constexpr int minNote = 36, maxNote = 88, noteCount = maxNote - minNote + 1;
constexpr int modelRate = 24000;
constexpr float pi = 3.14159265358979323846f;
inline float frequency(int note) { return 440.0f * std::pow(2.0f, (note - 69) / 12.0f); }
inline float dbToGain(float db) { return std::pow(10.0f, db / 20.0f); }
inline int velocity(float amplitude) {
    return std::clamp(static_cast<int>(127.0f * (std::log10(std::max(amplitude, 1.e-6f)) + 3.0f) / 3.0f), 1, 127);
}
struct NoteEvent { int note = 0; bool on = false; int velocity = 0; };
struct Events {
    std::array<NoteEvent, 256> data{};
    int size = 0;
    void add(int note, bool on, int vel = 0) {
        if (note >= 0 && note < 128 && size < static_cast<int>(data.size()))
            data[static_cast<size_t>(size++)] = {note, on, vel};
    }
};
using Activations = std::array<float, noteCount>;
}
