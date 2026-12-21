#pragma once
#include "Types.h"
#include <filesystem>
#include <memory>
#include <string>

namespace gtm {
// One streaming model instance per plugin instance. ONNX inference is
// deliberately called only from the analysis worker, never the audio thread.
class Gdi2mDetector {
public:
    Gdi2mDetector();
    ~Gdi2mDetector();
    Gdi2mDetector(const Gdi2mDetector&) = delete;
    Gdi2mDetector& operator=(const Gdi2mDetector&) = delete;
    bool load(const std::filesystem::path& path, std::string& error);
    bool ready() const noexcept;
    void reset();
    Events push(float sample, float gateDb);
    static bool compiledIn() noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
