# CPU-specific tuning for Release builds.
#
# x86-64 GCC/Clang spell it -march=native. On AArch64 (Apple Silicon, Graviton)
# the conventional spelling is -mcpu=native, and older Apple Clang rejects
# -march=native outright. So we probe instead of hard-coding.
#
# Trade-off: a -march=native binary may crash with SIGILL on a different CPU.
# That is fine for benchmarking on the machine you measure on; it is why this
# is OFF by default and only the release preset turns it on.

include(CheckCXXCompilerFlag)

set(FULCRUM_NATIVE_FLAG "")
if(FULCRUM_NATIVE_ARCH AND NOT MSVC)
    # Probe with -Werror: a flag that merely WARNS (e.g. Clang 18's
    # -Winvalid-feature-combination for -march=native on some AVX10 CPUs) would
    # otherwise pass the probe and then break our -Werror build.
    set(CMAKE_REQUIRED_FLAGS "-Werror")
    check_cxx_compiler_flag("-march=native" FULCRUM_HAS_MARCH_NATIVE)
    if(FULCRUM_HAS_MARCH_NATIVE)
        set(FULCRUM_NATIVE_FLAG "-march=native")
    else()
        check_cxx_compiler_flag("-mcpu=native" FULCRUM_HAS_MCPU_NATIVE)
        if(FULCRUM_HAS_MCPU_NATIVE)
            set(FULCRUM_NATIVE_FLAG "-mcpu=native")
        endif()
    endif()

    if(FULCRUM_NATIVE_FLAG)
        message(STATUS "Fulcrum: native tuning flag: ${FULCRUM_NATIVE_FLAG}")
    else()
        message(WARNING "Fulcrum: no native-arch flag supported by this compiler")
    endif()
endif()

function(fulcrum_apply_native_arch target)
    if(FULCRUM_NATIVE_FLAG)
        target_compile_options(${target} PRIVATE ${FULCRUM_NATIVE_FLAG})
    endif()
endfunction()
