# Sanitizers are applied GLOBALLY (add_compile_options/add_link_options) so that
# third-party code fetched afterwards is instrumented as well.
#
# Valid values for FULCRUM_SANITIZER:
#   ""                  no sanitizers
#   "address;undefined" ASan + UBSan (they combine fine)
#   "thread"            TSan
#
# ASan and TSan cannot be combined: both reserve large regions of the address
# space for their own shadow memory and intercept the same allocator calls.
# That is why they live in separate presets / separate build directories.

# Comma-joined form for embedding in strings (a raw ';' would split a CMake list).
list(JOIN FULCRUM_SANITIZER "," FULCRUM_SANITIZER_CSV)

if(FULCRUM_SANITIZER STREQUAL "")
    return()
endif()

if(MSVC)
    message(FATAL_ERROR "Sanitizer presets are only supported with GCC/Clang")
endif()

set(_fulcrum_known address undefined thread)
foreach(_s IN LISTS FULCRUM_SANITIZER)
    if(NOT _s IN_LIST _fulcrum_known)
        message(FATAL_ERROR "Unknown sanitizer '${_s}'")
    endif()
endforeach()

if("thread" IN_LIST FULCRUM_SANITIZER AND "address" IN_LIST FULCRUM_SANITIZER)
    message(FATAL_ERROR "ThreadSanitizer cannot be combined with AddressSanitizer")
endif()

add_compile_options(
    -fsanitize=${FULCRUM_SANITIZER_CSV}
    -fno-omit-frame-pointer        # readable stack traces
    -fno-sanitize-recover=all      # any UBSan finding aborts -> the test FAILS
)
add_link_options(-fsanitize=${FULCRUM_SANITIZER_CSV})

message(STATUS "Fulcrum: sanitizers enabled: ${FULCRUM_SANITIZER_CSV}")
