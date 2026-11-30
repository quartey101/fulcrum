#pragma once
// How this binary was built. Benchmarks attach this to every result so a
// reported number can always be traced to its compiler, flags and platform.

#include <string_view>

namespace fulcrum {

struct BuildInfo {
    std::string_view compiler_id;       // e.g. "AppleClang", "GNU", "Clang"
    std::string_view compiler_version;  // e.g. "17.0.0"
    std::string_view build_type;        // "Debug", "Release", ...
    std::string_view sanitizers;        // "" or e.g. "address,undefined"
    std::string_view native_flag;       // "" or "-march=native"/"-mcpu=native"
    std::string_view system;            // e.g. "Darwin-arm64"
};

[[nodiscard]] BuildInfo build_info() noexcept;

}  // namespace fulcrum
