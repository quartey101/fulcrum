#include "fulcrum/book.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <limits>
#include <random>
#include <stdexcept>

#include "fulcrum/venue.hpp"

namespace {
using namespace fulcrum;

TEST(Book, SweepsBestPricesAndExpiresUnfilledMarkets) {
    Book book;
    book.submit({1, Side::Sell, 102, 9});
    book.submit({2, Side::Sell, 101, 3});
    book.submit({3, Side::Sell, 101, 4});
    EXPECT_EQ(book.submit({4, Side::Buy, 103, 10}).fills,
              (std::vector<Fill>{{2, 4, 101, 3}, {3, 4, 101, 4}, {1, 4, 102, 3}}));
    EXPECT_EQ(book.best(Side::Sell), 102);
    EXPECT_EQ(book.submit({5, Side::Buy, kNoPrice, 10}).expired, 4U);
    EXPECT_TRUE(book.snapshot().empty());
}

TEST(Book, ReplacePreservesOnlyReductionPriority) {
    Book book;
    book.submit({1, Side::Buy, -1, 8});
    book.submit({2, Side::Buy, -1, 5});
    book.modify(1, -1, 3);
    EXPECT_EQ(book.snapshot().front().id, 1U);
    book.modify(1, -1, 4);
    EXPECT_EQ(book.snapshot().front().id, 2U);
    book.submit({3, Side::Sell, 5, 1});
    EXPECT_EQ(book.modify(2, 6, 5).fills, (std::vector<Fill>{{3, 2, 5, 1}}));
    EXPECT_EQ(book.best(Side::Buy), 6);
}

TEST(Book, RejectsBadRequestsBeforeMutation) {
    Book book;
    book.submit({1, Side::Buy, 10, 7});
    EXPECT_THROW(book.submit({1, Side::Sell, 9, 5}), std::invalid_argument);
    EXPECT_THROW(book.submit({2, Side::Sell, 9, 0}), std::invalid_argument);
    EXPECT_THROW(book.modify(1, 5, 0), std::invalid_argument);
    EXPECT_THROW(book.modify(1, kNoPrice, 1), std::invalid_argument);
    EXPECT_THROW(book.modify(2, 10, 3), std::out_of_range);
    EXPECT_FALSE(book.cancel(2));
    EXPECT_EQ(book.snapshot(), (std::vector<Order>{{1, Side::Buy, 10, 7}}));
    EXPECT_TRUE(book.cancel(1));
    EXPECT_EQ(book.best(Side::Buy), kNoPrice);
}

// Independent oracle stores only arrival order and scans all orders for each match.
struct Reference {
    std::vector<Order> orders;

    Execution submit(Order incoming, Duration duration) {
        Execution result;
        while (incoming.qty) {
            auto winner = orders.end();
            for (auto it = orders.begin(); it != orders.end(); ++it) {
                if (it->side == incoming.side) continue;
                auto better = [&](Price a, Price b) {
                    return incoming.side == Side::Buy ? a < b : a > b;
                };
                if (incoming.price != kNoPrice && better(incoming.price, it->price)) continue;
                if (winner == orders.end() || better(it->price, winner->price)) winner = it;
            }
            if (winner == orders.end()) break;
            Qty n = std::min(winner->qty, incoming.qty);
            result.fills.push_back({winner->id, incoming.id, winner->price, n});
            incoming.qty -= n;
            winner->qty -= n;
            if (!winner->qty) orders.erase(winner);
        }
        if (duration == Duration::Rest && incoming.price != kNoPrice && incoming.qty) {
            orders.push_back(incoming);
        } else {
            result.expired = incoming.qty;
        }
        return result;
    }

    std::vector<Order> snapshot() const {
        auto sorted = orders;
        std::stable_sort(sorted.begin(), sorted.end(), [](const Order& a, const Order& b) {
            if (a.side != b.side) return a.side == Side::Buy;
            return a.side == Side::Buy ? a.price > b.price : a.price < b.price;
        });
        return sorted;
    }
};

TEST(Book, DifferentialReplay) {
    Book book;
    Reference ref;
    std::mt19937 rng(9821);
    for (OrderId id = 1; id <= 30000; ++id) {
        SCOPED_TRACE(id);
        const auto op = rng() % 10;
        const auto qty = static_cast<Qty>(rng() % 25 + 1);
        Price p = static_cast<Price>(rng() % 21) - 10;
        Execution expected, actual;
        if (ref.orders.empty() || op < 7) {
            Order order{id, rng() % 2 ? Side::Buy : Side::Sell, op == 0 ? kNoPrice : p, qty};
            auto duration = op == 1 ? Duration::ImmediateOrCancel : Duration::Rest;
            expected = ref.submit(order, duration);
            actual = book.submit(order, duration);
        } else {
            auto it = ref.orders.begin() + static_cast<std::ptrdiff_t>(rng() % ref.orders.size());
            if (op == 7) {
                ASSERT_TRUE(book.cancel(it->id));
                ref.orders.erase(it);
            } else {
                if (op == 8) p = it->price;
                actual = book.modify(it->id, p, qty);
                if (p == it->price && qty <= it->qty) {
                    it->qty = qty;
                } else {
                    Order replacement{it->id, it->side, p, qty};
                    ref.orders.erase(it);
                    expected = ref.submit(replacement, Duration::Rest);
                }
            }
        }
        ASSERT_EQ(expected, actual);
        ASSERT_EQ(ref.snapshot(), book.snapshot());
    }
}
}  // namespace

namespace {
TEST(Book, AllOrNoneAndPassive) {
    Book book;
    book.submit({1, Side::Buy, 50, 3});
    book.submit({2, Side::Buy, 49, 2});
    const auto before = book.snapshot();
    EXPECT_EQ(book.submit({3, Side::Sell, 50, 4}, Duration::FillOrKill).expired, 4U);
    EXPECT_THROW(book.submit({4, Side::Sell, 49, 1}, Duration::PostOnly), std::invalid_argument);
    EXPECT_EQ(before, book.snapshot());
    EXPECT_EQ(book.submit({5, Side::Sell, 49, 5}, Duration::FillOrKill).fills.size(), 2U);
    EXPECT_FALSE(book.spread());
}

TEST(Book, IcebergLosesPriorityAndRestoresPartialDisplay) {
    Book book, copy;
    book.submit({1, Side::Sell, 101, 9, 3});
    book.submit({2, Side::Sell, 101, 2});
    book.submit({3, Side::Buy, 99, 4});
    EXPECT_EQ(book.spread(), 2U);
    EXPECT_EQ(book.depth(Side::Sell, 101), 5U);
    book.submit({4, Side::Buy, kNoPrice, 1});
    copy.restore(book.snapshot());
    EXPECT_EQ(copy.depth(Side::Sell, 101), 4U);
    EXPECT_EQ(copy.submit({5, Side::Buy, 101, 5}).fills,
              (std::vector<Fill>{{1, 5, 101, 2}, {2, 5, 101, 2}, {1, 5, 101, 1}}));
    auto bad = book.snapshot();
    bad.push_back(bad.front());
    const auto saved = copy.snapshot();
    EXPECT_THROW(copy.restore(bad), std::invalid_argument);
    EXPECT_EQ(saved, copy.snapshot());
}

TEST(Venue, TriggersOnlyOnTradesAndRejectsReuse) {
    Venue v(5, 10);
    v.enter({1, Side::Sell, 100, 5});
    v.enter({2, Side::Buy, kNoPrice, 3}, Duration::Rest, 100);
    EXPECT_EQ(v.book().remaining(1), 5U);
    v.enter({3, Side::Buy, 100, 1});
    EXPECT_EQ(v.book().remaining(1), 1U);
    v.replace(1, 101, 7);
    EXPECT_EQ(v.reports().back().status, "invalid");
    v.cancel(1);
    v.enter({1, Side::Sell, 100, 5});
    EXPECT_EQ(v.reports().back().status, "duplicate");
    SeqNum seq = 0;
    for (const auto& report : v.reports()) EXPECT_EQ(report.seq, ++seq);
}
}  // namespace

namespace {
TEST(Book, TinyDifferentialAndCapacityReuse) {
    Book book(4, 2);
    Reference ref;
    std::mt19937 rng(9821);
    unsigned rejected = 0;
    for (OrderId id = 1; id <= 30000; ++id) {
        if (!ref.orders.empty() && rng() % 4 == 0) {
            auto i = static_cast<std::ptrdiff_t>(rng() % ref.orders.size());
            ASSERT_TRUE(book.cancel(ref.orders[static_cast<std::size_t>(i)].id));
            ref.orders.erase(ref.orders.begin() + i);
        } else {
            Order incoming{id, rng() % 2 ? Side::Buy : Side::Sell,
                           static_cast<Price>(rng() % 7) - 3, static_cast<Qty>(rng() % 8 + 1)};
            auto candidate = ref;
            auto expected = candidate.submit(incoming, Duration::Rest);
            auto levels = candidate.snapshot();
            auto end =
                std::unique(levels.begin(), levels.end(), [](const Order& a, const Order& b) {
                    return a.side == b.side && a.price == b.price;
                });
            bool full = candidate.orders.size() > 4;
            for (auto side : {Side::Buy, Side::Sell})
                full |= std::count_if(levels.begin(), end,
                                      [&](const Order& o) { return o.side == side; }) > 2;
            if (full) {
                ++rejected;
                EXPECT_THROW(book.submit(incoming), std::length_error);
            } else {
                ASSERT_EQ(book.submit(incoming), expected);
                ref = candidate;
            }
        }
        ASSERT_EQ(book.snapshot(), ref.snapshot());
    }
    EXPECT_GT(rejected, 0U);
}
TEST(Book, FullBookReusesPriceAndPreservesIcebergPriority) {
    Book b(3, 2);
    b.submit({1, Side::Sell, 10, 9, 3});
    b.submit({2, Side::Sell, 10, 2});
    b.submit({3, Side::Sell, 20, 2});
    b.submit({4, Side::Buy, kNoPrice, 1});
    EXPECT_EQ(b.depth(Side::Sell, 10), 4U);
    b.modify(1, 10, 12);
    EXPECT_EQ(b.depth(Side::Sell, 10), 5U);
    EXPECT_EQ(b.snapshot().front().id, 2U);
    const auto before = b.snapshot();
    EXPECT_THROW(b.modify(1, 15, 7), std::length_error);
    EXPECT_THROW(b.submit({1, Side::Sell, 30, 1}), std::invalid_argument);
    EXPECT_EQ(b.snapshot(), before);
    b.modify(3, 5, 4);
    EXPECT_EQ(b.best(Side::Sell), 5);
    b.modify(1, 5, 2);
    EXPECT_EQ(b.snapshot(),
              (std::vector<Order>{
                  {3, Side::Sell, 5, 4}, {1, Side::Sell, 5, 2, 2, 2}, {2, Side::Sell, 10, 2}}));
    EXPECT_EQ(b.modify(2, 5, 1).expired, 0U);
    EXPECT_TRUE(b.cancel(1));
    EXPECT_EQ(b.submit({5, Side::Buy, 5, 5}).fills,
              (std::vector<Fill>{{3, 5, 5, 4}, {2, 5, 5, 1}}));
    EXPECT_EQ(b.best(Side::Sell), kNoPrice);
}

TEST(Book, PriceHintsSurviveCollisionsRemovalAndRestore) {
    Book b(6, 2);
    // 0 and 5 share a bucket in a four-entry Fibonacci hash.
    constexpr auto hi = std::numeric_limits<Price>::max();
    constexpr auto lo = kNoPrice + 1;
    for (auto side : {Side::Buy, Side::Sell}) {
        b.submit({1, side, 0, 1});
        b.submit({2, side, 5, 1});
        b.submit({3, side, 0, 1});
        EXPECT_THROW(b.submit({4, side, hi, 1}), std::length_error);
        EXPECT_TRUE(b.cancel(2));
        b.submit({4, side, hi, 1});
        b.restore(b.snapshot());
        b.modify(4, lo, 1);
        EXPECT_EQ(b.best(side), side == Side::Buy ? 0 : lo);
        EXPECT_EQ(b.depth(side, 0), 2U);
        EXPECT_TRUE(b.cancel(1));
        EXPECT_TRUE(b.cancel(3));
        EXPECT_EQ(b.best(side), lo);
        EXPECT_TRUE(b.cancel(4));
        EXPECT_EQ(b.best(side), kNoPrice);
    }
}

TEST(Book, CapacityFailureDoesNotMutate) {
    Book b(3, 1);
    b.submit({1, Side::Buy, 10, 1});
    b.submit({2, Side::Buy, 10, 1});
    b.submit({3, Side::Sell, 12, 3000, 1});
    auto before = b.snapshot();
    EXPECT_THROW(b.modify(1, 11, 2), std::length_error);
    EXPECT_THROW(b.modify(1, 12, 2000), std::length_error);
    EXPECT_THROW(b.submit({4, Side::Buy, 12, 1025}), std::length_error);
    EXPECT_EQ(b.snapshot(), before);
    EXPECT_EQ(b.submit({4, Side::Buy, 12, 1024}).fills.size(), 1024U);
    EXPECT_EQ(b.remaining(3), 1976U);
}
}  // namespace
