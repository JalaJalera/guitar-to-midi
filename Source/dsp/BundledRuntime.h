#pragma once
// Only the self-contained Windows VST3 uses this loader. Resolve from the
// plugin module, since the current working directory belongs to the DAW.
#include <windows.h>
#include <filesystem>
#include <stdexcept>
#include <vector>

namespace gtm {
inline std::filesystem::path binaryDirectory() {
    static const char moduleAnchor = 0;
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&moduleAnchor), &module))
        throw std::runtime_error("Cannot locate VST3 module");
    std::vector<wchar_t> path(32768);
    auto n = GetModuleFileNameW(module, path.data(), DWORD(path.size()));
    if (n == 0 || n >= path.size()) throw std::runtime_error("Invalid VST3 path");
    return std::filesystem::path(path.data()).parent_path();
}
inline std::filesystem::path bundledModel() {
    return binaryDirectory().parent_path() / "Resources" / "gdi2m.onnx";
}
}
