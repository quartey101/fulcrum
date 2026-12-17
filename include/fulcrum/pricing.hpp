#pragma once

#include <cstdint>

namespace fulcrum {

enum class Right { Call, Put };
struct Option {
    Right right;
    double spot, strike, years, rate, yield, volatility;
};

// Prices per share. Theta per year, vega and rho per unit change.
struct Valuation {
    double price, delta, gamma, theta, vega, rho;
};

struct Estimate {
    double price, standard_error;
};

[[nodiscard]] Valuation bsm(const Option& option);
[[nodiscard]] double implied_vol(Option option, double premium);
[[nodiscard]] double binomial(const Option& option, unsigned steps, bool american = false);
[[nodiscard]] Estimate monte_carlo(const Option& option, unsigned paths, std::uint64_t seed);

}  // namespace fulcrum
