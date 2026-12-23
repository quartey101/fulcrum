#pragma once
#include "fulcrum/sharded.hpp"

namespace fulcrum::vantage {
// One dispatcher publishes complete batches. A lagging observer stops at a
// verified prefix rather than skipping requests or delaying matching.
class Capture {
    struct State;
    std::unique_ptr<State> state;

public:
    Capture(const char* path, const ShardedExchange& engine, std::size_t symbols);
    ~Capture();
    void publish(std::span<const Request> input, std::span<const Reply> output) noexcept;
};
}  // namespace fulcrum::vantage
