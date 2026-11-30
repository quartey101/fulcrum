// Phase 0 smoke benchmark: proves Google Benchmark builds, links and runs.
// The numbers it prints mean NOTHING and must never be quoted anywhere.
// Real methodology (pinned core, warm-up, latency histograms) is Phase 6.

#include <benchmark/benchmark.h>

#include <cstdint>
#include <string>

#include "fulcrum/build_info.hpp"
#include "fulcrum/types.hpp"

namespace {

void BM_SumTicks(benchmark::State& state) {
    const auto n = static_cast<fulcrum::Price>(state.range(0));
    for (auto _ : state) {
        fulcrum::Price total = 0;
        for (fulcrum::Price i = 0; i < n; ++i) {
            total += i * fulcrum::kTicksPerDollar;
        }
        // Stop the optimizer from deleting the loop as dead code.
        benchmark::DoNotOptimize(total);
    }
    state.SetItemsProcessed(state.iterations() * state.range(0));
}
BENCHMARK(BM_SumTicks)->Arg(1'024)->Arg(65'536);

}  // namespace

int main(int argc, char** argv) {
    const fulcrum::BuildInfo info = fulcrum::build_info();
    benchmark::AddCustomContext("fulcrum.compiler",
        std::string(info.compiler_id) + " " + std::string(info.compiler_version));
    benchmark::AddCustomContext("fulcrum.build_type", std::string(info.build_type));
    benchmark::AddCustomContext("fulcrum.sanitizers",
        info.sanitizers.empty() ? "none" : std::string(info.sanitizers));
    benchmark::AddCustomContext("fulcrum.native_flag",
        info.native_flag.empty() ? "none" : std::string(info.native_flag));
    benchmark::AddCustomContext("fulcrum.system", std::string(info.system));

    benchmark::Initialize(&argc, argv);
    if (benchmark::ReportUnrecognizedArguments(argc, argv)) return 1;
    benchmark::RunSpecifiedBenchmarks();
    benchmark::Shutdown();
    return 0;
}
