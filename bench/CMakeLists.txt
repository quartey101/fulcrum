add_executable(fulcrum_bench
    smoke_bench.cpp
)
target_link_libraries(fulcrum_bench PRIVATE fulcrum::core benchmark::benchmark)
fulcrum_set_warnings(fulcrum_bench)
fulcrum_apply_native_arch(fulcrum_bench)
