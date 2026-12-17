#include <benchmark/benchmark.h>

#include "fulcrum/book.hpp"
#include "fulcrum/pricing.hpp"
#include "fulcrum/surrogate.hpp"

namespace {
using namespace fulcrum;

void BM_Match(benchmark::State& state) {
    Book book;
    const auto depth = static_cast<OrderId>(state.range(0));
    for (OrderId id = 0; id < depth; ++id) book.submit({id, Side::Sell, 10000, 1});
    OrderId next = depth;
    for (auto _ : state) {
        auto trade = book.submit({next++, Side::Buy, 10000, 1});
        benchmark::DoNotOptimize(trade.fills.data());
        book.submit({next++, Side::Sell, 10000, 1});
    }
}
BENCHMARK(BM_Match)->Arg(1)->Arg(1024);

void BM_Valuation(benchmark::State& state) {
    Option option{Right::Call, 100, 100, 0.25, 0.04, 0, 0.2};
    for (auto _ : state) {
        benchmark::DoNotOptimize(option);
        auto mark = bsm(option);
        benchmark::DoNotOptimize(mark);
    }
}
BENCHMARK(BM_Valuation);
}  // namespace

namespace {
void BM_Surrogate(benchmark::State& state) {
    const Surrogate model;
    Option option{Right::Call, 100, 100, 0.25, 0.04, 0, 0.2};
    for (auto _ : state) {
        benchmark::DoNotOptimize(option);
        auto prediction = model.predict(option);
        benchmark::DoNotOptimize(prediction);
    }
}
BENCHMARK(BM_Surrogate);
}  // namespace
