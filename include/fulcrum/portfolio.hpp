#pragma once
#include <array>
#include <span>

#include "fulcrum/ledger.hpp"
#include "fulcrum/pricing.hpp"

namespace fulcrum {

struct Factor {
    double spot, vol, rate, yield;
};
struct Instrument {
    std::size_t factor;
    Qty multiplier;
    double strike, expiry;  // strike = 0 denotes stock
    Right right;
};

struct Shock {
    double spot, vol, rate;
};
using Shocks = std::array<Shock, 8>;
constexpr Shocks standard_shocks{{{-0.05, -0.05, 0},
                                  {-0.05, 0.05, 0},
                                  {0, -0.05, 0},
                                  {0, 0.05, 0},
                                  {0.05, -0.05, 0},
                                  {0.05, 0.05, 0},
                                  {-0.2, 0.15, -0.01},
                                  {0, 0, 0.01}}};

struct Exposure {
    double value{}, gross{}, delta{}, gamma{}, theta{}, vega{}, rho{};
    std::array<double, 8> pnl{};
    void add(const Exposure& e, double scale);
    [[nodiscard]] double stress() const;
};

class PortfolioRisk {
public:
    PortfolioRisk(std::vector<Instrument> assets, std::vector<Factor> markets, Price cash = 0);
    bool fill(Transaction trade);
    void market(std::size_t id, Factor next, bool force_full = false);
    void advance(double years_from_start);
    void scenarios(Shocks shocks);
    void rebuild();
    [[nodiscard]] Exposure full() const;
    [[nodiscard]] const Exposure& current() const { return total_; }
    [[nodiscard]] const Exposure& by_factor(std::size_t id) const { return buckets_.at(id); }
    [[nodiscard]] const Exposure& unit(std::size_t id) const { return marks_.at(id); }
    [[nodiscard]] const Ledger& ledger() const { return ledger_; }
    [[nodiscard]] std::size_t repriced() const { return repriced_; }

private:
    std::vector<Instrument> assets_;
    std::vector<Factor> markets_;
    Ledger ledger_;
    std::vector<std::vector<std::size_t>> dependents_;
    std::vector<Exposure> marks_, buckets_;
    Exposure total_{};
    Shocks shocks_ = standard_shocks;
    double time_ = 0;
    std::size_t repriced_ = 0;
    [[nodiscard]] Exposure price(std::size_t i, Factor market, double t,
                                 const Shocks& shocks) const;
    void adjust(std::size_t i, double quantity, double sign);
};

struct Tail {
    double var, es;
};
[[nodiscard]] Tail empirical_tail(std::vector<double> losses, double confidence);

}  // namespace fulcrum
