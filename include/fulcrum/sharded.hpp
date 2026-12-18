#pragma once
#include <memory>
#include <span>

#include "fulcrum/exchange.hpp"

namespace fulcrum {
// Synchronous batches from one dispatcher. A symbol never changes owners.
// Each response occupies the same position as its request.
class ShardedExchange {
public:
    ShardedExchange(std::size_t symbols, std::size_t workers, std::size_t max_batch);
    ~ShardedExchange();
    void process(std::span<const Request> input, std::span<Reply> output);

private:
    struct State;
    std::unique_ptr<State> state;
};
}  // namespace fulcrum
