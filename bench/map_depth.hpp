#pragma once
// Map implementation from bd01c03, with snapshot formatting removed for a fair comparison.
#include <algorithm>
#include <map>
#include <unordered_map>

#include "fulcrum/itch.hpp"
namespace fulcrum::control {
struct Display {
    bool buy;
    Price price;
    Qty size;
};

// Historical adds may lock or cross. Reconstruct displayed depth without
// synthesizing trades. Only explicit feed updates remove shares.
class Depth {
    std::map<Price, std::uint64_t> bids, asks;
    std::unordered_map<OrderId, Display> orders;
    std::array<std::uint64_t, 4> previous{};

    void add(OrderId id, Display order) {
        if (!order.size || !order.price || !orders.emplace(id, order).second) {
            throw std::invalid_argument("invalid ITCH add or duplicate reference");
        }
        (order.buy ? bids : asks)[order.price] += order.size;
    }

public:
    void apply(const ItchEvent& e) {
        const auto id = e.id;
        if (e.type == ItchType::Add) {
            add(id, {e.side == Side::Buy, e.price, e.qty});
            return;
        }
        auto it = orders.find(id);
        if (it == orders.end()) throw std::invalid_argument("unknown ITCH order reference");
        auto& order = it->second;
        const bool buy = order.buy;
        auto& levels = buy ? bids : asks;
        const Qty n =
            e.type == ItchType::Delete || e.type == ItchType::Replace ? order.size : e.qty;
        if (!n || n > order.size) throw std::invalid_argument("invalid ITCH reduction");
        auto& total = levels.at(order.price);
        total -= n;
        if (!total) levels.erase(order.price);
        order.size -= n;
        if (!order.size) orders.erase(it);
        if (e.type == ItchType::Replace) add(e.new_id, {buy, e.price, e.qty});
    }

    bool snapshot(Top& result, bool detailed = true) {
        if (bids.empty() || asks.empty() || bids.rbegin()->first >= asks.begin()->first) {
            const bool changed = detailed && previous[0];
            previous = {};
            result = {};
            return changed;
        }
        const auto [bid, bid_qty] = *bids.rbegin();
        const auto [ask, ask_qty] = *asks.begin();
        const auto cap = std::uint64_t{std::numeric_limits<Qty>::max()};
        const auto depth = std::min({bid_qty, ask_qty, cap});
        const std::array<std::uint64_t, 4> top{
            static_cast<std::uint64_t>(bid), static_cast<std::uint64_t>(ask),
            detailed ? std::min(cap, bid_qty) : depth, detailed ? std::min(cap, ask_qty) : 0};
        if (top == previous) return false;
        previous = top;
        result = {bid, ask, static_cast<Qty>(top[2]), static_cast<Qty>(top[3])};
        return true;
    }
};
}  // namespace fulcrum::control
