#include "fulcrum/risk.hpp"

#include <algorithm>

namespace fulcrum {

Stress scenarios(const Option& contract, double base) {
    Stress stress{};
    std::size_t i = 0;
    for (double direction : {-0.05, 0.0, 0.05}) {
        for (double bump : {-0.05, 0.05}) {
            Option shocked = contract;
            shocked.spot *= 1 + direction;
            shocked.volatility = std::max(1e-6, contract.volatility + bump);
            stress.changes[i++] = {shocked.spot - contract.spot, bsm(shocked).price - base};
        }
    }
    return stress;
}

double Stress::worst_loss(double option_units, double shares) const {
    double loss = 0;
    for (auto [ds, dv] : changes) loss = std::max(loss, -(shares * ds + option_units * dv));
    return loss;
}

}  // namespace fulcrum
