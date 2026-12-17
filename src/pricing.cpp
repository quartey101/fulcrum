#include "fulcrum/pricing.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>
#include <stdexcept>
#include <vector>

namespace fulcrum {
namespace {

double checked(double x) {
    if (!std::isfinite(x)) throw std::overflow_error("pricing result outside numeric range");
    return x;
}

void validate(const Option& o) {
    if (!(o.spot > 0 && o.strike > 0 && o.years > 0 && o.volatility > 0) ||
        !std::isfinite(o.spot) || !std::isfinite(o.strike) || !std::isfinite(o.years) ||
        !std::isfinite(o.volatility) || !std::isfinite(o.rate) || !std::isfinite(o.yield)) {
        throw std::invalid_argument(
            "expected finite inputs and positive spot, strike, time and vol");
    }
}

double payoff(const Option& o, double spot) {
    return std::max(0.0, o.right == Right::Call ? spot - o.strike : o.strike - spot);
}

double cdf(double x) {
    return 0.5 * std::erfc(-x / std::numbers::sqrt2);
}

}  // namespace

Valuation bsm(const Option& o) {
    validate(o);
    const double sign = o.right == Right::Call ? 1 : -1;
    const double root = std::sqrt(o.years);
    const double width = o.volatility * root;
    const double d1 =
        (std::log(o.spot / o.strike) + (o.rate - o.yield) * o.years) / width + width / 2;
    const double d2 = d1 - width;
    const double density = std::exp(-0.5 * d1 * d1) / std::sqrt(2 * std::numbers::pi);
    const double carry = std::exp(-o.yield * o.years);
    const double s = o.spot * carry;
    const double k = o.strike * std::exp(-o.rate * o.years);
    const double a = sign * cdf(sign * d1);
    const double b = sign * cdf(sign * d2);
    return {checked(s * a - k * b),
            checked(carry * a),
            checked(carry * density / (o.spot * width)),
            checked(-s * density * o.volatility / (2 * root) + o.yield * s * a - o.rate * k * b),
            checked(s * density * root),
            checked(k * o.years * b)};
}

double implied_vol(Option o, double premium) {
    o.volatility = 1;
    validate(o);
    const double s = checked(o.spot * std::exp(-o.yield * o.years));
    const double k = checked(o.strike * std::exp(-o.rate * o.years));
    const double upper = o.right == Right::Call ? s : k;
    const double lower = std::max(0.0, o.right == Right::Call ? s - k : k - s);
    if (!(premium >= lower && premium < upper)) {
        throw std::invalid_argument("premium outside discounted bounds");
    }
    if (premium == lower) return 0;
    // Expand the bracket first. Bisection stays stable when vega is nearly zero.
    while (bsm(o).price < premium) {
        if (o.volatility >= 1024) throw std::range_error("unable to bracket volatility");
        o.volatility *= 2;
    }
    double lo = 0, hi = o.volatility;
    for (int i = 0; i < 80; ++i) {
        o.volatility = (lo + hi) / 2;
        if (bsm(o).price < premium)
            lo = o.volatility;
        else
            hi = o.volatility;
    }
    return (lo + hi) / 2;
}

double binomial(const Option& o, unsigned steps, bool american) {
    validate(o);
    if (!steps || steps > 20000) throw std::invalid_argument("expected 1 to 20000 steps");
    const double dt = o.years / steps;
    const double h = o.volatility * std::sqrt(dt);
    const double discount = checked(std::exp(-o.rate * dt));
    const double p = std::expm1((o.rate - o.yield) * dt + h) / std::expm1(2 * h);
    if (!(p >= 0 && p <= 1)) throw std::domain_error("invalid tree probability, increase steps");
    auto node = [&](unsigned level, unsigned up) {
        return checked(o.spot * std::exp((2.0 * up - level) * h));
    };
    std::vector<double> values(steps + 1);
    for (unsigned j = 0; j <= steps; ++j) values[j] = payoff(o, node(steps, j));
    for (unsigned i = steps; i > 0; --i) {
        for (unsigned j = 0; j < i; ++j) {
            const double hold = discount * ((1 - p) * values[j] + p * values[j + 1]);
            values[j] = american ? std::max(hold, payoff(o, node(i - 1, j))) : hold;
        }
    }
    return checked(values.front());
}

Estimate monte_carlo(const Option& o, unsigned paths, std::uint64_t seed) {
    validate(o);
    if (paths < 2) throw std::invalid_argument("need at least two paths");
    std::mt19937_64 rng(seed);
    std::normal_distribution<double> normal;
    const double drift = (o.rate - o.yield - 0.5 * o.volatility * o.volatility) * o.years;
    const double width = o.volatility * std::sqrt(o.years);
    const double discount = std::exp(-o.rate * o.years);
    double mean = 0, m2 = 0;
    for (unsigned i = 0; i < paths; ++i) {
        const double spot = checked(o.spot * std::exp(drift + width * normal(rng)));
        const double x = discount * payoff(o, spot);
        const double diff = x - mean;
        mean += diff / (i + 1);
        m2 += diff * (x - mean);
    }
    return {checked(mean), checked(std::sqrt(m2 / (paths - 1) / paths))};
}

}  // namespace fulcrum
