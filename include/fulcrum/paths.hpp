#pragma once
#include "fulcrum/pricing.hpp"

namespace fulcrum {
enum class Payoff { European, Asian };
struct PathConfig {
    unsigned paths = 16384;
    unsigned steps = 12;
    unsigned workers = 1;
    std::uint64_t seed = 42;
    bool antithetic = true;
    Payoff payoff = Payoff::European;
};
[[nodiscard]] Estimate simulate(const Option& o, PathConfig cfg);
[[nodiscard]] Valuation numerical_greeks(const Option& o);
}  // namespace fulcrum
