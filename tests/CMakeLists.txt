include(GoogleTest)

add_executable(fulcrum_tests
    smoke_test.cpp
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
