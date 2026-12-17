#pragma once

#include <array>

#include "fulcrum/pricing.hpp"

namespace fulcrum {

struct Prediction {
    double price, delta;
};

// Multi-output ridge regression on a tensor of Chebyshev features.
// Training labels are analytical European values, never observed market prices.
class Surrogate {
public:
    static constexpr unsigned samples = 32 * 16;
    Surrogate();
    [[nodiscard]] Prediction predict(const Option& option) const;

private:
    static constexpr unsigned nx = 15, ny = 7;
    std::array<Prediction, nx * ny> weights{};
};

}  // namespace fulcrum
