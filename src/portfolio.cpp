#include "fulcrum/portfolio.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace fulcrum {
namespace {
std::vector<Qty> multipliers(std::span<const Instrument> assets) {
    std::vector<Qty> result;
    for (const auto& asset : assets) result.push_back(asset.multiplier);
    return result;
}
}  // namespace

void Exposure::add(const Exposure& e, double scale) {
    value += scale * e.value;
    gross += scale * e.gross;
    delta += scale * e.delta;
    gamma += scale * e.gamma;
    theta += scale * e.theta;
    vega += scale * e.vega;
    rho += scale * e.rho;
    for (std::size_t i = 0; i < pnl.size(); ++i) pnl[i] += scale * e.pnl[i];
}

double Exposure::stress() const {
    return std::max(0.0, -*std::min_element(pnl.begin(), pnl.end()));
}

PortfolioRisk::PortfolioRisk(std::vector<Instrument> assets, std::vector<Factor> markets,
                             Price cash)
    : assets_(std::move(assets)),
      markets_(std::move(markets)),
      ledger_(multipliers(assets_), cash),
      dependents_(markets_.size()),
      marks_(assets_.size()),
      buckets_(markets_.size()) {
    for (std::size_t i = 0; i < assets_.size(); ++i) dependents_.at(assets_[i].factor).push_back(i);
    rebuild();
}

Exposure PortfolioRisk::price(std::size_t i, Factor f, double t, const Shocks& shocks) const {
    const auto& a = assets_[i];
    if (!(f.spot > 0 && f.vol > 0) || !std::isfinite(f.spot) || !std::isfinite(f.vol) ||
        !std::isfinite(f.rate) || !std::isfinite(f.yield))
        throw std::invalid_argument("bad factor");
    auto mark = [&](Shock s) {
        if (!(s.spot > -1) || !std::isfinite(s.spot) || !std::isfinite(s.vol) ||
            !std::isfinite(s.rate))
            throw std::invalid_argument("bad scenario");
        const double spot = f.spot * (1 + s.spot);
        if (!std::isfinite(spot)) throw std::overflow_error("scenario overflow");
        if (a.strike == 0) return Valuation{spot, 1, 0, 0, 0, 0};
        return bsm({a.right, spot, a.strike, a.expiry - t, f.rate + s.rate, f.yield,
                    std::max(1e-6, f.vol + s.vol)});
    };
    const auto v = mark({});
    Exposure e{v.price, 0, v.delta, v.gamma, v.theta, v.vega, v.rho, {}};
    for (std::size_t j = 0; j < shocks.size(); ++j) e.pnl[j] = mark(shocks[j]).price - v.price;
    return e;
}

void PortfolioRisk::adjust(std::size_t i, double quantity, double sign) {
    const auto& a = assets_[i];
    const double units = a.multiplier * quantity;
    for (Exposure* e : {&total_, &buckets_[a.factor]}) {
        e->add(marks_[i], units * sign);
        e->gross += std::abs(marks_[i].value * units) * sign;
    }
}

bool PortfolioRisk::fill(Transaction t) {
    const double old = static_cast<double>(ledger_.holding(t.instrument).quantity);
    if (!ledger_.apply(t)) return false;
    adjust(t.instrument, old, -1);
    adjust(t.instrument, static_cast<double>(ledger_.holding(t.instrument).quantity), 1);
    return true;
}

void PortfolioRisk::market(std::size_t id, Factor next, bool force_full) {
    if (force_full) {
        const auto old = markets_.at(id);
        markets_[id] = next;
        try {
            rebuild();
        } catch (...) {
            markets_[id] = old;
            throw;
        }
        return;
    }
    const auto& affected = dependents_.at(id);
    if (affected.empty()) throw std::invalid_argument("factor has no instruments");
    std::vector<Exposure> staged;
    staged.reserve(affected.size());
    for (auto i : affected) staged.push_back(price(i, next, time_, shocks_));
    markets_[id] = next;
    std::size_t j = 0;
    for (auto i : affected) {
        const double q = static_cast<double>(ledger_.holding(i).quantity);
        adjust(i, q, -1);
        marks_[i] = staged[j++];
        adjust(i, q, 1);
    }
    repriced_ += affected.size();
}

void PortfolioRisk::advance(double t) {
    if (!std::isfinite(t) || t < time_) throw std::invalid_argument("invalid clock");
    if (time_ == t) return;
    const double old = time_;
    time_ = t;
    try {
        rebuild();
    } catch (...) {
        time_ = old;
        throw;
    }
}

void PortfolioRisk::scenarios(Shocks shocks) {
    const auto old = shocks_;
    shocks_ = shocks;
    try {
        rebuild();
    } catch (...) {
        shocks_ = old;
        throw;
    }
}

void PortfolioRisk::rebuild() {
    std::vector<Exposure> staged;
    staged.reserve(assets_.size());
    for (std::size_t i = 0; i < assets_.size(); ++i) {
        staged.push_back(price(i, markets_[assets_[i].factor], time_, shocks_));
    }
    marks_.swap(staged);
    total_ = {};
    std::fill(buckets_.begin(), buckets_.end(), Exposure{});
    for (std::size_t i = 0; i < assets_.size(); ++i) {
        adjust(i, static_cast<double>(ledger_.holding(i).quantity), 1);
    }
    repriced_ += assets_.size();
}

Exposure PortfolioRisk::full() const {
    Exposure answer;
    for (std::size_t i = 0; i < assets_.size(); ++i) {
        const auto& a = assets_[i];
        auto e = price(i, markets_[a.factor], time_, shocks_);
        const double units = static_cast<double>(ledger_.holding(i).quantity) * a.multiplier;
        answer.add(e, units);
        answer.gross += std::abs(e.value * units);
    }
    return answer;
}

Tail empirical_tail(std::vector<double> losses, double confidence) {
    if (losses.empty() || !(confidence > 0 && confidence < 1)) {
        throw std::invalid_argument("invalid tail inputs");
    }
    for (double x : losses)
        if (!std::isfinite(x)) throw std::invalid_argument("invalid loss");
    std::sort(losses.begin(), losses.end());
    const double n = static_cast<double>(losses.size());
    const double mass = n * (1 - confidence);
    double sum = 0;
    for (std::size_t i = 0; i < losses.size() && static_cast<double>(i) < mass; ++i) {
        sum += std::min(1.0, mass - static_cast<double>(i)) * losses[losses.size() - 1 - i];
    }
    const auto k = static_cast<std::size_t>(std::ceil(n * confidence));
    return {losses[k - 1], sum / mass};
}
}  // namespace fulcrum
