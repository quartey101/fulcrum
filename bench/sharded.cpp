#include "fulcrum/sharded.hpp"

#include <chrono>
#include <iostream>

namespace {
using namespace fulcrum;
constexpr unsigned symbols = 8, block = 8192, passes = 40;
std::vector<Request> tape() {
    std::vector<Request> input;
    // Interleave independent books and use identical IDs across symbols.
    for (unsigned phase = 0; phase < 4; ++phase) {
        for (unsigned i = 0; i < block / 4; ++i) {
            auto sym = static_cast<std::uint16_t>(i % symbols);
            OrderId id = i / symbols;
            Price p = 10000 + static_cast<Price>(id);
            auto seq = phase * block / 4 + i;
            switch (phase) {
                case 0:
                    input.push_back({Action::Buy, sym, seq, id, p, 2});
                    break;
                case 1:
                    input.push_back({Action::Modify, sym, seq, id, p + 1, 3});
                    break;
                case 2:
                    input.push_back({Action::Sell, sym, seq, id + block, kNoPrice, 1});
                    break;
                default:
                    input.push_back({Action::Cancel, sym, seq, id, 0, 0});
                    break;
            }
        }
    }
    return input;
}
}  // namespace
int main() {
    auto input = tape();
    std::vector<Reply> output(block);
    std::vector<std::vector<Reply>> reference(passes, output);
    // The mixture of filled and cancelled IDs is intentional. Rebuild the
    // serial reference per pass so leftover state cannot mask divergence.
    ShardedExchange serial(symbols, 1, block);
    for (auto& row : reference) serial.process(input, row);
    std::cout << "workers,run,requests,ns,requests_per_second\n";
    for (unsigned workers : {1U, 2U, 4U}) {
        ShardedExchange engine(symbols, workers, block);
        for (unsigned pass = 0; pass < passes; ++pass) {
            auto start = std::chrono::steady_clock::now();
            engine.process(input, output);
            auto end = std::chrono::steady_clock::now();
            if (output != reference[pass]) throw std::logic_error("sharded mismatch");
            auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
            if (pass >= 5)
                std::cout << workers << ',' << pass - 4 << ',' << block << ',' << ns << ','
                          << block * 1e9 / static_cast<double>(ns) << '\n';
        }
    }
}
