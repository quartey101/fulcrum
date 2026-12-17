#include "fulcrum/venue.hpp"

#include <deque>
#include <stdexcept>

namespace fulcrum {
Venue::Venue(Price tick, Qty cap) : tick_(tick), cap_(cap) {
    if (tick <= 0 || !cap) throw std::invalid_argument("invalid trading rules");
}

void Venue::record(OrderId id, const std::string& state, Qty left, std::optional<Fill> fill) {
    reports_.push_back({reports_.size() + 1, id, state, left, fill});
}

void Venue::dispatch(OrderId id, Execution execution) {
    std::deque<Pending> triggered;
    for (;;) {
        Qty leaves = book_.remaining(id) + execution.expired;
        for (const auto& fill : execution.fills) leaves += fill.qty;
        for (const auto& fill : execution.fills) {
            leaves -= fill.qty;
            record(id, "trade", leaves, fill);
            for (auto it = pending_.begin(); it != pending_.end();) {
                if (it->order.side == Side::Buy ? fill.price >= it->stop : fill.price <= it->stop) {
                    triggered.push_back(*it);
                    it = pending_.erase(it);
                } else
                    ++it;
            }
        }
        const Qty left = book_.remaining(id);
        record(id,
               execution.expired ? "expired"
               : left            ? "resting"
                                 : "filled",
               execution.expired ? execution.expired : left);
        if (triggered.empty()) break;
        const auto next = triggered.front();
        triggered.pop_front();
        id = next.order.id;
        record(id, "triggered", next.order.qty);
        execution = book_.submit(next.order, next.tif);
    }
}

void Venue::enter(Order order, Duration tif, Price stop) {
    const auto id = order.id;
    if (!seen_.insert(id).second) return record(id, "duplicate", 0);
    if (!order.qty || order.qty > cap_ || (order.price != kNoPrice && order.price % tick_) ||
        order.peak > order.qty || order.visible || (order.peak && order.price == kNoPrice)) {
        return record(id, "invalid", 0);
    }
    if (stop != kNoPrice) {
        if (stop % tick_ || tif == Duration::PostOnly) return record(id, "invalid-stop", 0);
        pending_.push_back({order, tif, stop});
        return record(id, "pending", order.qty);
    }
    try {
        dispatch(id, book_.submit(order, tif));
    } catch (const std::invalid_argument& e) {
        record(id, e.what(), 0);
    }
}

void Venue::cancel(OrderId id) {
    for (auto it = pending_.begin(); it != pending_.end(); ++it) {
        if (it->order.id == id) {
            pending_.erase(it);
            return record(id, "cancelled", 0);
        }
    }
    record(id, book_.cancel(id) ? "cancelled" : "unknown", 0);
}

void Venue::replace(OrderId id, Price price, Qty qty) {
    if (!book_.remaining(id)) return record(id, "unknown", 0);
    if (price == kNoPrice || price % tick_ || !qty || qty > cap_) {
        return record(id, "invalid", book_.remaining(id));
    }
    dispatch(id, book_.modify(id, price, qty));
}
}  // namespace fulcrum
