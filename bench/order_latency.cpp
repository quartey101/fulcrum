// Deterministic two-sided workload. Generate the tape and restore the working
// set outside timing. Each operation is a real public API call.
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <random>
#include <stdexcept>
#include <vector>

#include "fulcrum/book.hpp"

namespace {
using namespace fulcrum;
using Clock = std::chrono::steady_clock;
constexpr unsigned batch = 128, warm = 100, rounds = 1000, levels = 2048;
struct Action {
    Order order;
    Price destination, fresh;
};
enum class Test { Insert, Create, Cancel, Move, Reduce, Grow };
using Block = std::array<Action, batch>;

std::vector<Block> generate() {
    std::mt19937_64 rng(627846);
    std::vector<Block> tape(warm + rounds);
    for (auto& block : tape) {
        std::array<bool, 2 * levels> used{};
        for (auto& a : block) {
            const bool bid = (rng() & 1) != 0;
            const auto base = bid ? 1000000 : 2000000;
            auto gap = rng() % levels;
            const auto side = bid ? 0U : levels;
            while (used[side + gap]) gap = rng() % levels;
            used[side + gap] = true;
            const auto price = static_cast<Price>(rng() % levels);
            const auto offset = static_cast<Price>(1 + rng() % (levels - 1));
            a = {{rng() | (OrderId{1} << 63), bid ? Side::Buy : Side::Sell, base + 200 * price, 5},
                 base + 200 * ((price + offset) % levels),
                 base + 200 * static_cast<Price>(gap) + 100};
        }
    }
    return tape;
}

// Record the unadjusted distribution. A zero is a clock quantization event.
void report(const char* label, unsigned width, std::vector<double>& times) {
    std::sort(times.begin(), times.end());
    std::cout << label << ',' << width << ',' << times.size();
    for (std::size_t q : {500U, 950U, 990U, 999U})
        std::cout << ',' << times[times.size() * q / 1000 - 1];
    std::cout << ',' << times.back() << ',' << std::count(times.begin(), times.end(), 0.0) << '\n';
}

auto stamp() {
    std::atomic_signal_fence(std::memory_order_seq_cst);
    const auto t = Clock::now();
    std::atomic_signal_fence(std::memory_order_seq_cst);
    return t;
}

template <Test test, unsigned width>
void run(const std::vector<Block>& tape, const char* label) {
    Book b;
    for (unsigned j = 0; j < levels; ++j) {
        b.submit({j, Side::Buy, 1000000 + 200 * j, 1});
        b.submit({j + levels, Side::Sell, 2000000 + 200 * j, 1});
    }
    std::vector<double> times;
    static_assert(batch % width == 0);
    times.reserve(rounds * batch / width);
    auto apply = [&](const Action& a) {
        if constexpr (test == Test::Insert)
            b.submit(a.order);
        else if constexpr (test == Test::Create)
            b.submit({a.order.id, a.order.side, a.fresh, a.order.qty});
        else if constexpr (test == Test::Cancel) {
            if (!b.cancel(a.order.id)) throw std::logic_error("missing order");
        } else if constexpr (test == Test::Move)
            b.modify(a.order.id, a.destination, 6);
        else
            b.modify(a.order.id, a.order.price, test == Test::Grow ? 6 : 4);
    };
    auto ns = [](auto elapsed) {
        return std::chrono::duration<double, std::nano>(elapsed).count();
    };
    for (unsigned i = 0; i < tape.size(); ++i) {
        const auto& block = tape[i];
        if constexpr (test != Test::Insert && test != Test::Create)
            for (const auto& a : block) b.submit(a.order);
        for (unsigned begin = 0; begin < batch; begin += width) {
            auto start = stamp();
            for (unsigned j = begin; j < begin + width; ++j) apply(block[j]);
            auto end = stamp();
            if (i >= warm) times.push_back(ns(end - start) / width);
        }
        if constexpr (test != Test::Cancel) {
            for (const auto& a : block) {
                if (!b.cancel(a.order.id)) throw std::logic_error("order did not rest");
            }
        }
    }
    if (b.snapshot().size() != 2 * levels) throw std::logic_error("book state drifted");
    report(label, width, times);
}
template <Test test>
void modes(const std::vector<Block>& tape, const char* label) {
    run<test, 1>(tape, label);
    run<test, 16>(tape, label);
    run<test, batch>(tape, label);
}
}  // namespace
int main() {
    auto tape = generate();
    std::cout << "operation,batch,samples,p50_ns,p95_ns,p99_ns,p999_ns,max_ns,zero_samples\n";
    std::vector<double> calibration;
    calibration.reserve(batch * rounds);
    for (unsigned i = 0; i < rounds * batch; ++i) {
        auto start = stamp();
        auto stop = stamp();
        calibration.push_back(std::chrono::duration<double, std::nano>(stop - start).count());
    }
    report("clock_pair", 1, calibration);
    modes<Test::Insert>(tape, "submit");
    modes<Test::Create>(tape, "new_level");
    modes<Test::Cancel>(tape, "cancel");
    modes<Test::Move>(tape, "modify");
    modes<Test::Reduce>(tape, "reduce");
    modes<Test::Grow>(tape, "grow");
}
