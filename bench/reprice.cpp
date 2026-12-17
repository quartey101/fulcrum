#include <algorithm>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <stdexcept>

#include "fulcrum/portfolio.hpp"

namespace {
using namespace fulcrum;
using Clock = std::chrono::steady_clock;

void experiment(std::size_t n, std::size_t factors, unsigned repetition) {
    std::vector<Instrument> assets;
    for (std::size_t i = 0; i < n; ++i) {
        assets.push_back({i % factors, 100, 85.0 + static_cast<double>(i % 31), 1,
                          i % 2 ? Right::Call : Right::Put});
    }
    std::vector<Factor> markets(factors, Factor{100, 0.2, 0.03, 0.01});
    PortfolioRisk full(assets, markets), cached(assets, markets);
    for (std::size_t i = 0; i < n; ++i) {
        Transaction t{i + 1, i, i % 3 ? Side::Buy : Side::Sell, 1, 20000};
        full.fill(t);
        cached.fill(t);
    }
    std::vector<double> times[2];
    double error = 0;
    const unsigned samples = n < 1000 ? 300 : 80;
    for (unsigned k = 0; k < samples + 10; ++k) {
        const Factor market{100 + std::sin(0.1 * k), 0.2, 0.03, 0.01};
        for (unsigned pass = 0; pass < 2; ++pass) {
            const unsigned which = (repetition + k + pass) % 2;
            auto& engine = which ? cached : full;
            auto start = Clock::now();
            engine.market(0, market, which == 0);
            auto end = Clock::now();
            if (k >= 10)
                times[which].push_back(
                    std::chrono::duration<double, std::nano>(end - start).count());
        }
        const auto& a = cached.current();
        const auto& b = full.current();
        error = std::max({error, std::abs(a.value - b.value), std::abs(a.stress() - b.stress())});
    }
    if (error > 1e-5) throw std::runtime_error("risk mismatch");
    std::cout << n << ',' << factors << ',' << repetition << ',' << samples;
    for (auto& t : times) {
        std::sort(t.begin(), t.end());
        std::cout << ',' << t[t.size() / 2] << ',' << t[(t.size() * 99 - 1) / 100];
    }
    std::cout << ',' << error << '\n';
}
}  // namespace

int main() {
    std::cout << std::setprecision(12)
              << "positions,factors,replicate,updates,full_p50_ns,full_p99_ns,cached_p50_ns,cached_"
                 "p99_ns,max_error\n";
    for (unsigned r = 0; r < 10; ++r) {
        for (unsigned n : {10U, 100U, 1000U}) {
            for (unsigned factors : {1U, 10U, n}) {
                if (n == 10 && factors == 10) continue;
                experiment(n, factors, r);
            }
            if (n == 10) experiment(n, n, r);
        }
    }
}
