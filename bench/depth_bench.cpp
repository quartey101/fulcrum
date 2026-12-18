#include <benchmark/benchmark.h>

#include "depth_feed.hpp"
#include "map_depth.hpp"
template <class Depth>
static void BM_Depth(benchmark::State& state) {
    const auto frames = fulcrum::control::feed();
    Depth depth;
    for (auto _ : state) {
        auto sum = fulcrum::control::process(depth, frames);
        benchmark::DoNotOptimize(sum);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(frames.size()));
}
BENCHMARK_TEMPLATE(BM_Depth, fulcrum::control::Depth);
BENCHMARK_TEMPLATE(BM_Depth, fulcrum::Depth);
