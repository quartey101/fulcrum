include(GoogleTest)

add_executable(fulcrum_tests
    smoke_test.cpp
    book_test.cpp
    sharded_test.cpp
    pricing_test.cpp
    replay_test.cpp
    portfolio_test.cpp
    itch_test.cpp
)
target_link_libraries(fulcrum_tests PRIVATE fulcrum::core GTest::gtest_main)
fulcrum_set_warnings(fulcrum_tests)

# Lets the smoke test assert the sanitizer is really compiled in, so a
# misconfigured preset cannot silently produce a "green" uninstrumented run.
if("address" IN_LIST FULCRUM_SANITIZER)
    target_compile_definitions(fulcrum_tests PRIVATE FULCRUM_EXPECT_ASAN=1)
endif()
if("thread" IN_LIST FULCRUM_SANITIZER)
    target_compile_definitions(fulcrum_tests PRIVATE FULCRUM_EXPECT_TSAN=1)
endif()

# DISCOVERY_MODE PRE_TEST: enumerate tests at ctest time, not build time, so a
# sanitizer-instrumented binary isn't executed during the build step.
gtest_discover_tests(fulcrum_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)

target_compile_definitions(fulcrum_tests PRIVATE
    FULCRUM_SESSION="${PROJECT_SOURCE_DIR}/examples/session.csv")

add_test(NAME Cli.Replay COMMAND fulcrum replay "${PROJECT_SOURCE_DIR}/examples/session.csv")
set_tests_properties(Cli.Replay PROPERTIES PASS_REGULAR_EXPRESSION "153800,0.000000,15.380000")
add_test(NAME Cli.Price COMMAND fulcrum price 100 call 100 365 0.05 0 0.2 10.45058357)
set_tests_properties(Cli.Price PROPERTIES PASS_REGULAR_EXPRESSION "Implied volatility 0.20000000")
add_test(NAME Cli.BadVol COMMAND fulcrum price 100 put 100 365 0.05 0 -1)
set_tests_properties(Cli.BadVol PROPERTIES WILL_FAIL TRUE)

find_package(Python3 3.9 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME Research.EndToEnd COMMAND "${Python3_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tools/research.py" --build "$<TARGET_FILE_DIR:fulcrum>"
        --out "${CMAKE_CURRENT_BINARY_DIR}/research" --replications 2)
endif()

find_program(FULCRUM_NODE node)
if(Python3_Interpreter_FOUND AND FULCRUM_NODE)
    set_tests_properties(Research.EndToEnd PROPERTIES FIXTURES_SETUP study_report)
    add_test(NAME Research.ReportLogic COMMAND "${FULCRUM_NODE}"
        "${PROJECT_SOURCE_DIR}/tests/report_test.cjs"
        "${CMAKE_CURRENT_BINARY_DIR}/research/Fulcrum.html")
    set_tests_properties(Research.ReportLogic PROPERTIES FIXTURES_REQUIRED study_report)
endif()

if(Python3_Interpreter_FOUND)
    add_test(NAME Feed.Validation COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/feed_test.py")
endif()
add_test(NAME Cli.Portfolio COMMAND fulcrum portfolio "${PROJECT_SOURCE_DIR}/examples/portfolio.txt")
set_tests_properties(Cli.Portfolio PROPERTIES PASS_REGULAR_EXPRESSION "order,halted,0,7")
add_test(NAME Cli.Hedge COMMAND fulcrum portfolio "${PROJECT_SOURCE_DIR}/examples/hedge.txt")
set_tests_properties(Cli.Hedge PROPERTIES PASS_REGULAR_EXPRESSION "hedge,accepted/accepted")

target_compile_definitions(fulcrum_tests PRIVATE FULCRUM_GOLDEN="${PROJECT_SOURCE_DIR}/tests/golden/")

# Keep process-wide operator new interception separate from sanitizer runtimes.
if(NOT FULCRUM_SANITIZER)
    add_executable(fulcrum_allocations allocations.cpp ../bench/map_book.cpp)
    target_link_libraries(fulcrum_allocations PRIVATE fulcrum::core)
    fulcrum_set_warnings(fulcrum_allocations)
    add_test(NAME Allocation.HotPaths COMMAND fulcrum_allocations)
endif()

if(Python3_Interpreter_FOUND)
    add_test(NAME Research.IndependentReplay COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/reference_check.py" "$<TARGET_FILE:fulcrum>")
endif()

if(Python3_Interpreter_FOUND)
    add_test(NAME Research.WalkForward COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/walk_test.py")
    add_test(NAME Research.HeldOut COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/tools/walk_forward.py" --exe "$<TARGET_FILE:fulcrum>"
        --synthetic 4 --train 2 --test 2 --out "${CMAKE_CURRENT_BINARY_DIR}/walk")
endif()

find_program(FULCRUM_GZIP gzip)
if(Python3_Interpreter_FOUND AND FULCRUM_GZIP)
    add_test(NAME Feed.FullDayArchive COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/day_test.py" "$<TARGET_FILE:fulcrum>")
endif()

if(Python3_Interpreter_FOUND)
    add_test(NAME Profile.HardwareValidation COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/metal_test.py")
endif()
if(Python3_Interpreter_FOUND)
    add_test(NAME Research.HistoricalOptions COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/options_test.py" "$<TARGET_FILE:fulcrum>")
endif()
