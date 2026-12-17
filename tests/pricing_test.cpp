#include "fulcrum/pricing.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <limits>
#include <stdexcept>

#include "fulcrum/paths.hpp"
#include "fulcrum/surrogate.hpp"

namespace {
using namespace fulcrum;
constexpr Option atm{Right::Call, 100, 100, 1, 0.05, 0, 0.2};

TEST(Pricing, BenchmarkAndPutCallParity) {
    EXPECT_NEAR(bsm(atm).price, 10.4505835722, 1e-9);
    auto o = atm;
    o.yield = 0.02;
    double call = bsm(o).price;
    o.right = Right::Put;
    EXPECT_NEAR(call - bsm(o).price, 100 * (std::exp(-0.02) - std::exp(-0.05)), 1e-10);
}

TEST(Pricing, GreeksAgreeWithCentralDifferences) {
    for (Right right : {Right::Call, Right::Put}) {
        Option o{right, 104, 100, 0.6, -0.01, 0.02, 0.27};
        const auto v = bsm(o);
        auto derivative = [&](double Option::* field, double step) {
            auto upper = o, lower = o;
            upper.*field += step;
            lower.*field -= step;
            return (bsm(upper).price - bsm(lower).price) / (2 * step);
        };
        EXPECT_NEAR(v.delta, derivative(&Option::spot, 0.001), 1e-8);
        EXPECT_NEAR(v.theta, -derivative(&Option::years, 1e-5), 1e-7);
        EXPECT_NEAR(v.rho, derivative(&Option::rate, 1e-5), 1e-7);
        EXPECT_NEAR(v.vega, derivative(&Option::volatility, 1e-5), 1e-7);
        o.spot += 0.01;
        const double up = bsm(o).price;
        o.spot -= 0.02;
        EXPECT_NEAR(v.gamma, (up - 2 * v.price + bsm(o).price) / 0.0001, 1e-8);
    }
}

TEST(Pricing, ImpliedVolatilityRoundTripAndBounds) {
    for (Right right : {Right::Call, Right::Put}) {
        for (double vol : {0.08, 0.23, 1.7}) {
            Option o{right, 95, 100, 1.5, 0.03, 0.01, vol};
            const auto value = bsm(o).price;
            o.volatility = 0;
            EXPECT_NEAR(implied_vol(o, value), vol, 1e-10);
        }
    }
    EXPECT_THROW((void)implied_vol(atm, 0), std::invalid_argument);
    EXPECT_THROW((void)implied_vol(atm, 100), std::invalid_argument);
}

TEST(Pricing, IndependentModelsConverge) {
    for (Right right : {Right::Call, Right::Put}) {
        Option o{right, 101, 102, 1, 0.04, 0.02, 0.25};
        EXPECT_NEAR(binomial(o, 1000), bsm(o).price, 0.005);
        const auto mc = monte_carlo(o, 100000, 42);
        EXPECT_GT(mc.standard_error, 0);
        EXPECT_NEAR(mc.price, bsm(o).price, 5 * mc.standard_error);
        EXPECT_EQ(mc.price, monte_carlo(o, 100000, 42).price);
    }
    EXPECT_NEAR(binomial(atm, 100, true), binomial(atm, 100), 1e-9);
    auto put = atm;
    put.right = Right::Put;
    EXPECT_GT(binomial(put, 100, true), binomial(put, 100));
}

TEST(Pricing, RejectsInvalidParameters) {
    auto o = atm;
    o.years = 0;
    EXPECT_THROW((void)bsm(o), std::invalid_argument);
    o = atm;
    o.spot = std::numeric_limits<double>::infinity();
    EXPECT_THROW((void)bsm(o), std::invalid_argument);
    EXPECT_THROW((void)binomial(atm, 0), std::invalid_argument);
    EXPECT_THROW((void)monte_carlo(atm, 1, 7), std::invalid_argument);
    o = atm;
    o.rate = 0.5;
    EXPECT_THROW((void)binomial(o, 1), std::domain_error);
}
}  // namespace

namespace {
TEST(Surrogate, ChecksDomainAndRespectsParity) {
    const Surrogate model;
    EXPECT_NEAR(model.predict(atm).price, bsm(atm).price, 0.001);
    auto o = atm;
    o.right = Right::Put;
    EXPECT_NEAR(model.predict(atm).price - model.predict(o).price, 100 - 100 * std::exp(-0.05),
                1e-10);
    o.volatility = 0.8;
    EXPECT_THROW((void)model.predict(o), std::domain_error);
    o.volatility = 0.2;
    o.spot = 500;
    EXPECT_THROW((void)model.predict(o), std::domain_error);
}
}  // namespace

namespace {
TEST(Paths, IndependentOfWorkerCount) {
    PathConfig cfg;
    auto a = simulate(atm, cfg);
    cfg.workers = 4;
    auto b = simulate(atm, cfg);
    EXPECT_EQ(a.price, b.price);
    EXPECT_EQ(a.standard_error, b.standard_error);
    EXPECT_NEAR(b.price, bsm(atm).price, 5 * b.standard_error);
    cfg.payoff = Payoff::Asian;
    EXPECT_LT(simulate(atm, cfg).price, b.price);
    cfg.steps = 1;
    auto asian = simulate(atm, cfg);
    cfg.payoff = Payoff::European;
    EXPECT_EQ(asian.price, simulate(atm, cfg).price);
    cfg.paths = 9;
    EXPECT_THROW((void)simulate(atm, cfg), std::invalid_argument);
}

TEST(Paths, NumericalSensitivities) {
    auto reference = bsm(atm);
    auto numerical = numerical_greeks(atm);
    EXPECT_NEAR(numerical.delta, reference.delta, 1e-6);
    EXPECT_NEAR(numerical.gamma, reference.gamma, 1e-6);
    EXPECT_NEAR(numerical.theta, reference.theta, 1e-6);
    EXPECT_NEAR(numerical.vega, reference.vega, 1e-6);
    EXPECT_NEAR(numerical.rho, reference.rho, 1e-6);
}
}  // namespace
