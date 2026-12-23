add_executable(fulcrum_bench
    smoke_bench.cpp
    engine_bench.cpp
    map_book.cpp
    depth_bench.cpp
)
target_link_libraries(fulcrum_bench PRIVATE fulcrum::core benchmark::benchmark)
fulcrum_set_warnings(fulcrum_bench)
fulcrum_apply_native_arch(fulcrum_bench)

add_executable(fulcrum_latency latency.cpp map_book.cpp)
target_link_libraries(fulcrum_latency PRIVATE fulcrum::core)
fulcrum_set_warnings(fulcrum_latency)
fulcrum_apply_native_arch(fulcrum_latency)

add_executable(fulcrum_reprice reprice.cpp)
target_link_libraries(fulcrum_reprice PRIVATE fulcrum::core)
fulcrum_set_warnings(fulcrum_reprice)
fulcrum_apply_native_arch(fulcrum_reprice)

add_executable(fulcrum_architecture architecture.cpp)
target_link_libraries(fulcrum_architecture PRIVATE fulcrum::core)
fulcrum_set_warnings(fulcrum_architecture)
fulcrum_apply_native_arch(fulcrum_architecture)
if(FULCRUM_BUILD_TESTS)
    add_test(NAME Concurrency.OrderedTransfer COMMAND fulcrum_architecture)
    set_tests_properties(Concurrency.OrderedTransfer PROPERTIES TIMEOUT 120)
endif()

add_executable(fulcrum_order_latency order_latency.cpp)
target_link_libraries(fulcrum_order_latency PRIVATE fulcrum::core)
fulcrum_set_warnings(fulcrum_order_latency)
fulcrum_apply_native_arch(fulcrum_order_latency)

add_executable(fulcrum_profile profile.cpp)
target_link_libraries(fulcrum_profile PRIVATE fulcrum::core)
fulcrum_set_warnings(fulcrum_profile)

if(FULCRUM_BUILD_TESTS)
    add_test(NAME Profile.OrderChecksum COMMAND fulcrum_profile)
endif()

add_executable(fulcrum_sharded sharded.cpp)
target_link_libraries(fulcrum_sharded PRIVATE fulcrum::core)
fulcrum_set_warnings(fulcrum_sharded)
fulcrum_apply_native_arch(fulcrum_sharded)

add_executable(fulcrum_vantage_bench vantage.cpp ../vantage/capture.cpp)
target_link_libraries(fulcrum_vantage_bench PRIVATE fulcrum::core)
fulcrum_set_warnings(fulcrum_vantage_bench)
fulcrum_apply_native_arch(fulcrum_vantage_bench)
