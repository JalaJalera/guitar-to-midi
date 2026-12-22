#include "SpectralDetector.h"

namespace gtm {
SpectralDetector::SpectralDetector() {
    fft_.init(HarmonicDictionary::fftSize);
    for (size_t i = 0; i < window_.size(); ++i) {
        window_[i] = .5f - .5f * std::cos(2*pi*float(i)/float(window_.size()));
        windowSum_ += window_[i];
    }
}
void SpectralDetector::reset() noexcept {
    history_.fill(0); cursor_ = count_ = sinceFrame_ = 0; tracker_.reset(); guard_.reset();
}
Events SpectralDetector::push(float sample, float gateDb, float sensitivity) noexcept {
    history_[cursor_] = std::isfinite(sample) ? sample : 0.f;
    cursor_ = (cursor_ + 1) % int(history_.size());
    if (count_ < int(history_.size())) ++count_;
    if (++sinceFrame_ < hop) return {};
    sinceFrame_ = 0;
    if (count_ < int(history_.size())) return {};
    return analyse(gateDb, sensitivity);
}
Events SpectralDetector::analyse(float gateDb, float sensitivity) noexcept {
    double sum = 0;
    for (size_t i = 0; i < history_.size(); ++i) sum += history_[i]*history_[i];
    if (std::sqrt(sum/history_.size()) < dbToGain(gateDb)*.7f) {
        guard_.reset();
        return tracker_.update({}, gateDb, sensitivity);
    }
    for (size_t i = 0; i < history_.size(); ++i)
        fftInput_[i] = window_[i] * history_[(cursor_ + i) % history_.size()];
    fft_.power(fftInput_.data(), 0, int(magnitude_.size()), magnitude_.data());
    for (auto& m : magnitude_) m = 2.f * std::sqrt(std::max(0.f,m)) / windowSum_;
    const auto fit = dictionary_.fit(magnitude_.data());
    return tracker_.update(guard_.filter(fit, magnitude_.data(), tracker_), gateDb, sensitivity);
}
}
