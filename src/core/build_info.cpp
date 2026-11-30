#include "fulcrum/build_info.hpp"

namespace fulcrum {

BuildInfo build_info() noexcept {
    return BuildInfo{
        .compiler_id      = FULCRUM_COMPILER_ID,
        .compiler_version = FULCRUM_COMPILER_VERSION,
        .build_type       = FULCRUM_BUILD_TYPE,
        .sanitizers       = FULCRUM_SANITIZER_DESC,
        .native_flag      = FULCRUM_NATIVE_FLAG,
        .system           = FULCRUM_SYSTEM,
    };
}

}  // namespace fulcrum
