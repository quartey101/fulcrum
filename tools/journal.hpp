#pragma once
#include <array>
#include <memory>

#include "fulcrum/sharded.hpp"

namespace fulcrum {
using Frame = std::array<unsigned char, 28>;
Request decode(const Frame& bytes);

// Single dispatcher. An I/O failure terminates the server before it acknowledges.
class Journal {
    struct State;
    std::unique_ptr<State> state;

public:
    Journal(const char* file, unsigned symbols, unsigned batch, unsigned interval,
            ShardedExchange& engine);
    ~Journal();
    void append(std::span<const Frame> frames);
    void checkpoint(const ShardedExchange& engine, bool force = false);
};
}  // namespace fulcrum
