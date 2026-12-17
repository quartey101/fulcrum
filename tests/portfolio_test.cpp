#include "fulcrum/portfolio.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <random>
#include <stdexcept>

#include "fulcrum/session.hpp"

namespace {
using namespace fulcrum;

TEST(Ledger, AverageReversalDeduplicationAndFees) {
    Ledger ledger({1, 100});
    Transaction a{1, 0, Side::Buy, 3, 100000, 10000};
    EXPECT_TRUE(ledger.apply(a));
    EXPECT_FALSE(ledger.apply(a));
    EXPECT_THROW(ledger.apply({1, 0, Side::Sell, 3, 100000}), std::invalid_argument);
    ledger.apply({2, 0, Side::Sell, 5, 120000});
    EXPECT_EQ(ledger.cash(), 290000);
    EXPECT_EQ(ledger.holding(0).realized, 60000);
    EXPECT_EQ(ledger.unrealized(0, 110000), 20000);
    EXPECT_EQ(ledger.holding(0).average, 120000);
    ledger.apply({3, 1, Side::Buy, 2, 20000});
    EXPECT_EQ(ledger.cash(), -3710000);
    Ledger recovered({1, 100});
    for (const auto& t : ledger.journal()) recovered.apply(t);
    EXPECT_EQ(recovered.cash(), ledger.cash());
    EXPECT_THROW(ledger.apply({4, 1, Side::Buy, 2, std::numeric_limits<Price>::max()}),
                 std::overflow_error);
    EXPECT_EQ(ledger.cash(), recovered.cash());
}

TEST(Portfolio, IncrementalMatchesEveryFullRevaluation) {
    std::vector<Instrument> instruments;
    for (std::size_t f : {0U, 1U}) {
        instruments.push_back({f, 1, 0, 0, Right::Call});
        instruments.push_back({f, 100, 100, 1, Right::Call});
        instruments.push_back({f, 100, 105, 2, Right::Put});
    }
    PortfolioRisk risk(instruments, {{100, .2, .04, 0}, {110, .3, .03, .01}});
    std::mt19937 rng(42);
    for (unsigned n = 1; n <= 10000; ++n) {
        const auto i = rng() % 6;
        if (n % 100 == 0)
            risk.advance(n * 1e-6);
        else if (n % 101 == 0) {
            auto s = standard_shocks;
            s[0].spot = -0.1 - 0.01 * static_cast<double>(n % 5);
            risk.scenarios(s);
        } else if (n % 3 == 0) {
            auto before = risk.repriced();
            risk.market(i / 3, {95.0 + static_cast<double>(rng() % 20), .15 + .01 * (n % 10),
                                .001 * (n % 35), 0});
            ASSERT_EQ(risk.repriced() - before, 3U);
        } else {
            risk.fill({n, i, rng() % 2 ? Side::Buy : Side::Sell, 1, 10000});
        }
        const auto& a = risk.current();
        const auto b = risk.full();
        for (auto field : {&Exposure::value, &Exposure::gross, &Exposure::delta, &Exposure::gamma,
                           &Exposure::theta, &Exposure::rho, &Exposure::vega}) {
            ASSERT_NEAR(a.*field, b.*field, 1e-6) << n;
        }
        for (std::size_t j = 0; j < b.pnl.size(); ++j) ASSERT_NEAR(a.pnl[j], b.pnl[j], 1e-6);
        ASSERT_EQ(a.stress() <= 50000, b.stress() <= 50000);
    }
    const auto old = risk.current();
    EXPECT_THROW(risk.advance(3), std::invalid_argument);
    EXPECT_EQ(old.value, risk.full().value);
    EXPECT_THROW(risk.market(0, {-1, .2, 0, 0}), std::invalid_argument);
    EXPECT_EQ(old.value, risk.current().value);
}

TEST(Portfolio, FractionalTailAndTies) {
    EXPECT_EQ(empirical_tail({0, 1, 2, 10}, .75).var, 2);
    EXPECT_DOUBLE_EQ(empirical_tail({0, 1, 2, 10}, .625).es, 11.0 / 1.5);
    EXPECT_EQ(empirical_tail({2, 2, 2, 2}, .5).es, 2);
    EXPECT_THROW((void)empirical_tail({}, .95), std::invalid_argument);
}
}  // namespace

namespace {
TEST(Session, ReservationsRetireOnlyOnFillOrConfirmedCancel) {
    Policy p;
    p.position_cap = 5;
    p.fee_per_unit = 50;
    Session s({{0, 1, 0, 0, Right::Call}}, {{100, .2, .04, 0}}, 10000000, p);
    EXPECT_EQ(s.reserve(0, {1, Side::Buy, 1000000, 4}), "accepted");
    EXPECT_EQ(s.reserve(0, {2, Side::Buy, 1000000, 2}), "position");
    s.flow(0, {3, Side::Sell, kNoPrice, 2});
    EXPECT_EQ(s.risk().ledger().holding(0).quantity, 2);
    EXPECT_EQ(s.risk().ledger().cash(), 7999900);
    EXPECT_EQ(s.reserve(0, {4, Side::Buy, 1000000, 2}), "position");
    EXPECT_TRUE(s.cancel(1));
    EXPECT_EQ(s.reserve(0, {5, Side::Buy, 1000000, 2}), "accepted");
    EXPECT_EQ(s.reserve(0, {5, Side::Buy, 1000000, 2}), "duplicate");
    EXPECT_EQ(s.reserve(0, {6, Side::Sell, 1000000, 1}), "self-cross");
    s.stop();
    EXPECT_EQ(s.pending(), 0U);
    EXPECT_EQ(s.reserve(0, {7, Side::Buy, 1000000, 1}), "halted");
}

TEST(Session, LimitsAndDrawdown) {
    Policy p;
    p.loss = 15;
    p.orders_per_second = 2;
    Session s({{0, 1, 0, 0, Right::Call}}, {{100, .2, .04, 0}}, 5000000, p);
    EXPECT_EQ(s.reserve(0, {1, Side::Buy, 1000000, 6}), "cash");
    EXPECT_EQ(s.reserve(0, {2, Side::Buy, 1500000, 1}), "band");
    EXPECT_EQ(s.reserve(0, {3, Side::Buy, 1000000, 1}), "frequency");
    s.clock(1000000000);
    EXPECT_EQ(s.reserve(0, {4, Side::Buy, 1000000, 4}), "accepted");
    s.flow(0, {5, Side::Sell, kNoPrice, 2});
    s.market(0, {90, .2, .04, 0});
    EXPECT_TRUE(s.halted());
    EXPECT_EQ(s.pending(), 0U);
}
}  // namespace

namespace {
TEST(Session, DeltaGammaProposalsRequireActualFills) {
    Session s({{0, 1, 0, 0, Right::Call}, {0, 100, 100, 1, Right::Call}}, {{100, .2, .04, .01}},
              1000000000, {});
    EXPECT_EQ(s.reserve(1, {1, Side::Sell, 94000, 1}), "accepted");
    s.flow(1, {2, Side::Buy, kNoPrice, 1});
    EXPECT_EQ(s.hedge(0, 1, 3), "accepted/flat");
    EXPECT_LT(s.risk().current().gamma, 0);
    s.flow(1, {5, Side::Sell, kNoPrice, 1});
    EXPECT_NEAR(s.risk().current().gamma, 0, 1e-12);
    EXPECT_NEAR(s.risk().current().delta, 0, 1e-12);
}
}  // namespace
