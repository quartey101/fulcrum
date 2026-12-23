cmake_minimum_required(VERSION 3.25)

project(fulcrum
    VERSION 0.1.0
    DESCRIPTION "Fulcrum: high-performance quantitative trading & risk engine"
    LANGUAGES CXX)

# ---------------------------------------------------------------------------
# Language standard. Set per-target below via cxx_std_20 as well, but these
# globals make FetchContent'd dependencies agree with us.
# ---------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)          # -std=c++20, not -std=gnu++20
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)  # for clangd / clang-tidy

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

option(FULCRUM_BUILD_TESTS      "Build unit tests"                    ON)
option(FULCRUM_BUILD_BENCHMARKS "Build benchmarks"                    ON)
option(FULCRUM_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)
option(FULCRUM_NATIVE_ARCH      "Tune for the build machine's CPU"    OFF)
set(FULCRUM_SANITIZER "" CACHE STRING
    "Sanitizer set: '', 'address;undefined', or 'thread'")

# Order matters: sanitizer flags are applied globally BEFORE dependencies are
# fetched so GoogleTest/Benchmark are instrumented too (required for TSan to
# avoid false positives from uninstrumented code).
include(Sanitizers)
include(Warnings)
include(NativeArch)
include(Dependencies)

# ---------------------------------------------------------------------------
# Core library. Every test and benchmark links this one target, so tests and
# benchmarks always exercise the exact same compiled code.
# ---------------------------------------------------------------------------
add_library(fulcrum_core STATIC
    src/core/build_info.cpp
    src/book.cpp
    src/exchange.cpp
    src/sharded.cpp
    src/venue.cpp
    src/pricing.cpp
    src/paths.cpp
    src/replay.cpp
    src/tape.cpp
    src/itch.cpp
    src/risk.cpp
    src/ledger.cpp
    src/portfolio.cpp
    src/session.cpp
    src/surrogate.cpp
)
add_library(fulcrum::core ALIAS fulcrum_core)

target_include_directories(fulcrum_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_compile_features(fulcrum_core PUBLIC cxx_std_20)
fulcrum_set_warnings(fulcrum_core)
fulcrum_apply_native_arch(fulcrum_core)

# Record exactly how this binary was built. Benchmarks print this so every
# reported number carries its compiler, flags and build type.
target_compile_definitions(fulcrum_core PRIVATE
    FULCRUM_COMPILER_ID="${CMAKE_CXX_COMPILER_ID}"
    FULCRUM_COMPILER_VERSION="${CMAKE_CXX_COMPILER_VERSION}"
    FULCRUM_BUILD_TYPE="$<CONFIG>"
    FULCRUM_SANITIZER_DESC="${FULCRUM_SANITIZER_CSV}"
    FULCRUM_NATIVE_FLAG="${FULCRUM_NATIVE_FLAG}"
    FULCRUM_SYSTEM="${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}")

add_executable(fulcrum tools/fulcrum.cpp)
target_link_libraries(fulcrum PRIVATE fulcrum::core)
fulcrum_set_warnings(fulcrum)

if(FULCRUM_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(FULCRUM_BUILD_BENCHMARKS)
    add_subdirectory(bench)
endif()

add_executable(fulcrum_validate tools/validate.cpp)
target_link_libraries(fulcrum_validate PRIVATE fulcrum::core)
fulcrum_set_warnings(fulcrum_validate)
if(FULCRUM_BUILD_TESTS)
    add_test(NAME Surrogate.Holdout COMMAND fulcrum_validate)
endif()

find_package(Threads REQUIRED)
target_link_libraries(fulcrum_core PUBLIC Threads::Threads)

if(UNIX)
    find_package(SQLite3 REQUIRED)
    find_package(ZLIB REQUIRED)
    if(NOT TARGET SQLite3::SQLite3)
        add_library(SQLite3::SQLite3 ALIAS SQLite::SQLite3)
    endif()
    add_executable(fulcrum_exchange tools/exchange.cpp tools/journal.cpp vantage/capture.cpp)
    target_link_libraries(fulcrum_exchange PRIVATE fulcrum::core SQLite3::SQLite3 ZLIB::ZLIB)
    fulcrum_set_warnings(fulcrum_exchange)
    find_package(Python3 3.9 QUIET COMPONENTS Interpreter)
    if(FULCRUM_BUILD_TESTS AND Python3_Interpreter_FOUND)
        add_test(NAME Exchange.Loopback COMMAND "${Python3_EXECUTABLE}"
            "${PROJECT_SOURCE_DIR}/bench/loopback.py" "$<TARGET_FILE:fulcrum_exchange>" --rounds 64)
        add_test(NAME Exchange.CrashRecovery COMMAND "${Python3_EXECUTABLE}" -B
            "${PROJECT_SOURCE_DIR}/tests/recovery_test.py" "$<TARGET_FILE:fulcrum_exchange>")
        set_tests_properties(Exchange.Loopback Exchange.CrashRecovery PROPERTIES TIMEOUT 60)
    endif()
endif()

add_executable(fulcrum_vantage_itch vantage/itch.cpp)
target_link_libraries(fulcrum_vantage_itch PRIVATE fulcrum::core)
fulcrum_set_warnings(fulcrum_vantage_itch)
if(FULCRUM_BUILD_TESTS)
    if(UNIX AND Python3_Interpreter_FOUND)
        add_test(NAME Vantage.Capture COMMAND "${Python3_EXECUTABLE}" -B
            "${PROJECT_SOURCE_DIR}/tests/vantage_test.py"
            "$<TARGET_FILE:fulcrum_exchange>" "$<TARGET_FILE:fulcrum_vantage_itch>")
    endif()
    if(FULCRUM_NODE)
        add_test(NAME Vantage.Replay COMMAND "${FULCRUM_NODE}"
            "${PROJECT_SOURCE_DIR}/tests/vantage_test.cjs")
    endif()
endif()
