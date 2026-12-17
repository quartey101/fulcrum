#pragma once
#include <cstddef>
#include <unordered_map>
#include <vector>

#include "fulcrum/types.hpp"

namespace fulcrum {

struct Transaction {
    std::uint64_t execution;
    std::size_t instrument;
    Side side;
    Qty qty;
    Price price;
    Price fee = 0;
    bool operator==(const Transaction&) const = default;
};

struct Holding {
    std::int64_t quantity = 0;
    long double average = 0;   // ticks per unit, never round the cost basis
    long double realized = 0;  // gross realized ticks
    Price fees = 0;
};

class Ledger {
public:
    explicit Ledger(std::vector<Qty> multipliers, Price opening_cash = 0);
    bool apply(Transaction trade);
    [[nodiscard]] Price cash() const { return cash_; }
    [[nodiscard]] const Holding& holding(std::size_t id) const { return positions_.at(id); }
    [[nodiscard]] const auto& journal() const { return journal_; }
    [[nodiscard]] long double unrealized(std::size_t id, double mark_ticks) const;

private:
    std::vector<Qty> multipliers_;
    std::vector<Holding> positions_;
    Price cash_;
    std::vector<Transaction> journal_;
    std::unordered_map<std::uint64_t, std::size_t> executions_;
};

}  // namespace fulcrum
