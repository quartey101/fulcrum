#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <random>

#include "fulcrum/surrogate.hpp"

int main() {
    using namespace fulcrum;
    const Surrogate model;
    std::mt19937 rng(2026);
    std::uniform_real_distribution<double> uniform(0, 1);
    double squared = 0, max_error = 0, delta_squared = 0;
    constexpr unsigned n = 4096;
    for (unsigned i = 0; i < n; ++i) {
        const double t = 0.05 + 1.95 * uniform(rng);
        const double width = 0.04 + 0.41 * uniform(rng);
        const double z = 5 * uniform(rng) - 2.5;
        const double spot = 100 * std::exp(z * width - 0.02 * t);
        Option o{i % 2 ? Right::Call : Right::Put, spot, 100, t, 0.03, 0.01, width / std::sqrt(t)};
        const auto truth = bsm(o);
        const auto pred = model.predict(o);
        double e = pred.price - truth.price, d = pred.delta - truth.delta;
        squared += e * e;
        delta_squared += d * d;
        max_error = std::max(max_error, std::abs(e));
    }
    const double rmse = std::sqrt(squared / n);
    const double dr = std::sqrt(delta_squared / n);
    std::cout << std::setprecision(10) << "training,holdout,price_rmse,max_error,delta_rmse\n"
              << model.samples << ',' << n << ',' << rmse << ',' << max_error << ',' << dr << '\n';
    return rmse < 0.001 && max_error < 0.01 && dr < 0.0001 ? 0 : 1;
}
