#include "fulcrum/surrogate.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace fulcrum {
namespace {
constexpr double mid = 0.245, radius = 0.205, span = 2.5;

template <unsigned N>
std::array<double, N> basis(double x) {
    std::array<double, N> f{1.0, x};
    for (unsigned i = 2; i < N; ++i) f[i] = 2 * x * f[i - 1] - f[i - 2];
    return f;
}

double node(unsigned i, unsigned n) {
    return std::cos(std::numbers::pi * (i + 0.5) / n);
}
}  // namespace

Surrogate::Surrogate() {
    std::array<double, nx * ny> norm{};
    for (unsigned i = 0; i < 32; ++i) {
        const double x = node(i, 32);
        const auto u = basis<nx>(x);
        for (unsigned j = 0; j < 16; ++j) {
            const double y = node(j, 16);
            const auto v = basis<ny>(y);
            const double width = mid + radius * y;
            const double forward = std::exp(x * span * width);
            auto label = bsm({Right::Call, forward, 1, 1, 0, 0, width});
            for (unsigned k = 0; k < weights.size(); ++k) {
                const double feature = u[k / ny] * v[k % ny];
                norm[k] += feature * feature;
                weights[k].price += feature * label.price;
                weights[k].delta += feature * label.delta;
            }
        }
    }
    // The training grid makes X'X diagonal, so each coefficient solves independently.
    constexpr double lambda = 1e-9;
    for (unsigned k = 0; k < weights.size(); ++k) {
        weights[k].price /= norm[k] + lambda;
        weights[k].delta /= norm[k] + lambda;
    }
}

Prediction Surrogate::predict(const Option& o) const {
    const double width = o.volatility * std::sqrt(o.years);
    const double x = (std::log(o.spot / o.strike) + (o.rate - o.yield) * o.years) / (span * width);
    const double y = (width - mid) / radius;
    if (!(o.spot > 0 && o.strike > 0 && std::abs(x) <= 1.0000000001 && std::abs(y) <= 1.0000000001))
        throw std::domain_error("outside surrogate domain");
    const auto u = basis<nx>(x);
    const auto v = basis<ny>(y);
    Prediction prediction{};
    for (unsigned k = 0; k < weights.size(); ++k) {
        const double feature = u[k / ny] * v[k % ny];
        prediction.price += feature * weights[k].price;
        prediction.delta += feature * weights[k].delta;
    }
    const double k = o.strike * std::exp(-o.rate * o.years);
    const double carry = std::exp(-o.yield * o.years);
    const double s = o.spot * carry;
    if (!(k > 0 && s > 0 && std::isfinite(k) && std::isfinite(s))) {
        throw std::overflow_error("surrogate scale outside range");
    }
    const double call = std::clamp(prediction.price * k, std::max(0.0, s - k), s);
    const double delta = std::clamp(prediction.delta, 0.0, 1.0) * carry;
    return o.right == Right::Call ? Prediction{call, delta}
                                  : Prediction{call - (s - k), delta - carry};
}

}  // namespace fulcrum
