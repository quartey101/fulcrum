// Deterministic two-sided workload. Generate the tape and restore the working
// set outside timing. Each operation is a real public API call.
#include <algorithm>
#include <array>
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

template <Test test, bool batched>
void run(const std::vector<Block>& tape, const char* label) {
    Book b;
    for (unsigned j = 0; j < levels; ++j) {
        b.submit({j, Side::Buy, 1000000 + 200 * j, 1});
        b.submit({j + levels, Side::Sell, 2000000 + 200 * j, 1});
    }
    std::vector<double> times;
    times.reserve(rounds * (batched ? 1 : batch));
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
        if constexpr (batched) {
            auto start = Clock::now();
            for (const auto& a : block) apply(a);
            auto end = Clock::now();
            if (i >= warm) times.push_back(ns(end - start) / batch);
        } else {
            for (const auto& a : block) {
                auto start = Clock::now();
                apply(a);
                auto end = Clock::now();
                if (i >= warm) times.push_back(ns(end - start));
            }
        }
        if constexpr (test != Test::Cancel) {
            for (const auto& a : block) {
                if (!b.cancel(a.order.id)) throw std::logic_error("order did not rest");
            }
        }
    }
    if (b.snapshot().size() != 2 * levels) throw std::logic_error("book state drifted");
    std::sort(times.begin(), times.end());
    std::cout << label << ',' << (batched ? batch : 1) << ',' << times.size();
    for (std::size_t q : {500U, 990U, 999U}) std::cout << ',' << times[times.size() * q / 1000 - 1];
    std::cout << '\n';
}
template <Test test>
void both(const std::vector<Block>& tape, const char* label) {
    run<test, false>(tape, label);
    run<test, true>(tape, label);
}
}  // namespace
int main() {
    auto tape = generate();
    std::cout << "operation,batch,samples,p50_ns,p99_ns,p999_ns\n";
    both<Test::Insert>(tape, "submit");
    both<Test::Create>(tape, "new_level");
    both<Test::Cancel>(tape, "cancel");
    both<Test::Move>(tape, "modify");
    both<Test::Reduce>(tape, "reduce");
    both<Test::Grow>(tape, "grow");
}
