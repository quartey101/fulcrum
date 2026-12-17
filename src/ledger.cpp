#include "fulcrum/ledger.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace fulcrum {
Ledger::Ledger(std::vector<Qty> multipliers, Price opening_cash)
    : multipliers_(std::move(multipliers)), positions_(multipliers_.size()), cash_(opening_cash) {
    for (auto m : multipliers_)
        if (!m) throw std::invalid_argument("zero multiplier");
}

bool Ledger::apply(Transaction t) {
    if (auto it = executions_.find(t.execution); it != executions_.end()) {
        if (journal_[it->second] != t) throw std::invalid_argument("conflicting execution ID");
        return false;
    }
    if (!t.qty || t.price <= 0 || t.fee < 0) throw std::invalid_argument("bad fill");
    auto position = positions_.at(t.instrument);
    const auto m = multipliers_.at(t.instrument);
    const std::int64_t change = t.side == Side::Buy ? t.qty : -std::int64_t{t.qty};
    const auto old = position.quantity;
    Price amount{}, cash{};
    if (__builtin_mul_overflow(t.price, change, &amount) ||
        __builtin_mul_overflow(amount, m, &amount) ||
        __builtin_sub_overflow(cash_, amount, &cash) ||
        __builtin_sub_overflow(cash, t.fee, &cash) ||
        __builtin_add_overflow(position.fees, t.fee, &position.fees) ||
        __builtin_add_overflow(old, change, &position.quantity) ||
        position.quantity == std::numeric_limits<std::int64_t>::min()) {
        throw std::overflow_error("ledger overflow");
    }
    if (!old || (old > 0) == (change > 0)) {
        position.average += (static_cast<long double>(t.price) - position.average) *
                            static_cast<long double>(change) /
                            static_cast<long double>(position.quantity);
    } else {
        const auto closed = std::min(std::abs(old), std::abs(change));
        position.realized += (static_cast<long double>(t.price) - position.average) *
                             static_cast<long double>(closed) * m * (old > 0 ? 1 : -1);
        if (!position.quantity)
            position.average = 0;
        else if ((old > 0) != (position.quantity > 0))
            position.average = static_cast<long double>(t.price);
    }
    journal_.push_back(t);
    try {
        executions_.emplace(t.execution, journal_.size() - 1);
    } catch (...) {
        journal_.pop_back();
        throw;
    }
    cash_ = cash;
    positions_[t.instrument] = position;
    return true;
}

long double Ledger::unrealized(std::size_t id, double mark_ticks) const {
    const auto& p = positions_.at(id);
    return (static_cast<long double>(mark_ticks) - p.average) *
           static_cast<long double>(p.quantity) * multipliers_.at(id);
}
}  // namespace fulcrum
