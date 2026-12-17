#include "fulcrum/paths.hpp"

#include <algorithm>
#include <cmath>
#include <future>
#include <random>
#include <stdexcept>
#include <vector>

namespace fulcrum {
namespace {
struct Moments {
    double mean = 0, m2 = 0;
    unsigned count = 0;
    void push(double sample) {
        const double diff = sample - mean;
        mean += diff / ++count;
        m2 += diff * (sample - mean);
    }
    void combine(Moments other) {
        const double diff = other.mean - mean;
        const unsigned total = count + other.count;
        m2 += other.m2 + diff * diff * count * other.count / total;
        mean += diff * other.count / total;
        count = total;
    }
};
}  // namespace

Estimate simulate(const Option& o, PathConfig cfg) {
    (void)bsm(o);
    if (cfg.workers == 0 || cfg.workers > 64 || !cfg.steps || cfg.paths < 4 ||
        (cfg.antithetic && cfg.paths % 2))
        throw std::invalid_argument("invalid path configuration");
    const double dt = o.years / cfg.steps;
    const double drift = (o.rate - o.yield - 0.5 * o.volatility * o.volatility) * dt;
    const double diffusion = o.volatility * std::sqrt(dt);
    const double discount = std::exp(-o.rate * o.years);
    const unsigned n = cfg.antithetic ? cfg.paths / 2 : cfg.paths;
    constexpr unsigned block = 256;
    std::vector<Moments> results(1 + (n - 1) / block);
    auto worker = [&](unsigned start) {
        for (unsigned j = start; j < results.size(); j += cfg.workers) {
            std::seed_seq keys{static_cast<unsigned>(cfg.seed),
                               static_cast<unsigned>(cfg.seed >> 32), j};
            std::mt19937_64 rng(keys);
            std::normal_distribution<double> normal;
            Moments m;
            const unsigned count = std::min(block, n - block * j);
            for (unsigned i = 0; i < count; ++i) {
                double up = o.spot, down = o.spot, sum_up = 0, sum_down = 0;
                for (unsigned k = 0; k < cfg.steps; ++k) {
                    const double shock = diffusion * normal(rng);
                    up *= std::exp(drift + shock);
                    sum_up += up;
                    if (cfg.antithetic) {
                        down *= std::exp(drift - shock);
                        sum_down += down;
                    }
                }
                auto value = [&](double terminal, double sum) {
                    double level = cfg.payoff == Payoff::Asian ? sum / cfg.steps : terminal;
                    if (!std::isfinite(level)) throw std::overflow_error("path overflow");
                    return discount * std::max(0.0, o.right == Right::Call ? level - o.strike
                                                                           : o.strike - level);
                };
                double sample = value(up, sum_up);
                // The two payoffs are correlated. Their mean is one observation.
                if (cfg.antithetic) sample = (sample + value(down, sum_down)) / 2;
                m.push(sample);
            }
            results[j] = m;
        }
    };
    std::vector<std::future<void>> jobs;
    for (unsigned i = 1; i < cfg.workers && i < results.size(); ++i) {
        jobs.push_back(std::async(std::launch::async, worker, i));
    }
    worker(0);
    for (auto& job : jobs) job.get();
    Moments all;
    for (auto m : results) all.combine(m);
    if (!std::isfinite(all.m2)) throw std::overflow_error("variance overflow");
    return {all.mean, std::sqrt(all.m2 / (all.count - 1) / all.count)};
}

Valuation numerical_greeks(const Option& o) {
    const double base = bsm(o).price;
    auto slope = [&](double Option::* member, double h) {
        auto up = o, down = o;
        up.*member += h;
        down.*member -= h;
        return (bsm(up).price - bsm(down).price) / (2 * h);
    };
    const double h = o.spot * 1e-4;
    auto up = o, down = o;
    up.spot += h;
    down.spot -= h;
    return {base,
            slope(&Option::spot, h),
            (bsm(up).price + bsm(down).price - 2 * base) / (h * h),
            -slope(&Option::years, std::min(o.years / 4, 1e-5)),
            slope(&Option::volatility, std::min(o.volatility / 4, 1e-5)),
            slope(&Option::rate, 1e-5)};
}
}  // namespace fulcrum
