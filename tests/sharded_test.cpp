#include "fulcrum/sharded.hpp"

#include <gtest/gtest.h>

#include <random>

namespace {
using namespace fulcrum;
TEST(Shards, StableRoutingAcrossVariableBatches) {
    ShardedExchange serial(5, 1, 128), parallel(5, 3, 128);
    std::mt19937 rng(4381);
    for (unsigned batch = 0; batch < 300; ++batch) {
        std::vector<Request> input(rng() % 129);
        std::vector<Reply> expected(input.size()), actual(input.size());
        for (auto& r : input)
            r = {static_cast<Action>(1 + rng() % 4),
                 static_cast<std::uint16_t>(rng() % 6),
                 batch,
                 rng() % 32,
                 90 + static_cast<Price>(rng() % 21),
                 static_cast<Qty>(1 + rng() % 4)};
        for (auto& r : input)
            if (r.action == Action::Cancel) {
                r.price = 0;
                r.qty = 0;
            }
        serial.process(input, expected);
        parallel.process(input, actual);
        ASSERT_EQ(expected, actual);
    }
}
TEST(Shards, RejectsOversizeBeforeMutation) {
    ShardedExchange exchange(2, 2, 1);
    std::array<Request, 2> requests{{{Action::Buy, 0, 1, 5, 10, 1}, {Action::Buy, 1, 1, 5, 20, 1}}};
    std::array<Reply, 2> replies{};
    EXPECT_THROW(exchange.process(requests, replies), std::invalid_argument);
    exchange.process(std::span(requests).first(1), std::span(replies).first(1));
    EXPECT_EQ(replies[0].status, Status::Ok);
    EXPECT_EQ(replies[0].bid, 10);
}
}  // namespace
