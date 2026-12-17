#pragma once

#include <array>

#include "fulcrum/pricing.hpp"

namespace fulcrum {

// Combine flat and +/-5% spot with +/-5 vol points.
struct Stress {
    struct Shock {
        double spot_change, premium_change;
    };
    std::array<Shock, 6> changes;
    [[nodiscard]] double worst_loss(double option_units, double shares) const;
};

[[nodiscard]] Stress scenarios(const Option& contract, double base);
[[nodiscard]] inline Stress scenarios(const Option& o) {
    return scenarios(o, bsm(o).price);
}

}  // namespace fulcrum
