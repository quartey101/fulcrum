#include "map_book.hpp"

#include <algorithm>
#include <iterator>
#include <stdexcept>

namespace fulcrum::control {

Book::Levels& Book::levels(Side side) {
    return side == Side::Buy ? bids_ : asks_;
}

Price Book::best(Side side) const {
    if (side == Side::Buy) return bids_.empty() ? kNoPrice : bids_.rbegin()->first;
    return asks_.empty() ? kNoPrice : asks_.begin()->first;
}

void Book::erase(Location location) {
    auto [level, it] = location;
    auto& side = levels(it->side);
    live_.erase(it->id);
    level->second.erase(it);
    if (level->second.empty()) side.erase(level);
}

bool Book::cancel(OrderId id) {
    const auto found = live_.find(id);
    if (found == live_.end()) return false;
    erase(found->second);
    return true;
}

Execution Book::modify(OrderId id, Price price, Qty qty) {
    if (qty == 0 || price == kNoPrice) throw std::invalid_argument("invalid replacement");
    auto location = live_.at(id);
    auto it = location.order;
    if (price == it->price && qty <= it->qty) {
        it->qty = qty;
        it->visible = std::min(it->visible, qty);
        return {};
    }
    const Order replacement{id, it->side, price, qty, std::min(it->peak, qty)};
    erase(location);
    return submit(replacement);
}

Execution Book::submit(Order order, Duration duration) {
    if (!order.qty || live_.contains(order.id)) throw std::invalid_argument("zero size or live ID");
    if (order.visible || order.peak > order.qty || (order.peak && order.price == kNoPrice)) {
        throw std::invalid_argument("invalid display quantity");
    }
    Execution result;
    const bool buy = order.side == Side::Buy;
    auto& contra = levels(opposite(order.side));
    auto crosses = [&](Price p) {
        return order.price == kNoPrice || (buy ? p <= order.price : p >= order.price);
    };
    if (duration == Duration::PostOnly &&
        (order.price == kNoPrice || (!contra.empty() && crosses(best(opposite(order.side)))))) {
        throw std::invalid_argument("post-only would take liquidity");
    }
    if (duration == Duration::FillOrKill) {
        // A single writer guarantees the available volume cannot change between passes.
        Qty needed = order.qty;
        auto scan = [&](auto first, auto end) {
            for (; first != end && crosses(first->first); ++first) {
                for (const auto& maker : first->second) {
                    needed -= std::min(needed, maker.qty);
                    if (!needed) return;
                }
            }
        };
        if (buy)
            scan(contra.begin(), contra.end());
        else
            scan(contra.rbegin(), contra.rend());
        if (needed) return {{}, order.qty};
    }
    while (order.qty && !contra.empty()) {
        const auto level = buy ? contra.begin() : std::prev(contra.end());
        const Price price = level->first;
        if (!crosses(price)) break;

        auto maker = level->second.begin();
        const Qty traded = std::min(order.qty, maker->peak ? maker->visible : maker->qty);
        result.fills.push_back({maker->id, order.id, price, traded});
        order.qty -= traded;
        maker->qty -= traded;
        if (maker->peak) maker->visible -= traded;
        if (!maker->qty) {
            erase({level, maker});
        } else if (maker->peak && !maker->visible) {
            maker->visible = std::min(maker->peak, maker->qty);
            auto& queue = level->second;
            queue.splice(queue.end(), queue, maker);
        }
    }

    if (order.price == kNoPrice || duration == Duration::ImmediateOrCancel) {
        result.expired = order.qty;
    } else if (order.qty) {
        auto level = levels(order.side).try_emplace(order.price).first;
        auto& queue = level->second;
        order.visible = std::min(order.peak, order.qty);
        queue.push_back(order);
        live_.emplace(order.id, Location{level, std::prev(queue.end())});
    }
    return result;
}

std::optional<std::uint64_t> Book::spread() const {
    if (bids_.empty() || asks_.empty()) return std::nullopt;
    return static_cast<std::uint64_t>(best(Side::Sell)) -
           static_cast<std::uint64_t>(best(Side::Buy));
}

std::uint64_t Book::depth(Side side, Price price) const {
    const auto& levels_by_price = side == Side::Buy ? bids_ : asks_;
    const auto level = levels_by_price.find(price);
    std::uint64_t sum = 0;
    if (level != levels_by_price.end()) {
        for (const auto& order : level->second) sum += order.peak ? order.visible : order.qty;
    }
    return sum;
}

Qty Book::remaining(OrderId id) const {
    const auto it = live_.find(id);
    return it == live_.end() ? 0 : it->second.order->qty;
}

void Book::restore(std::span<const Order> state) {
    Book staged;
    for (auto order : state) {
        if (!order.qty || order.price == kNoPrice || staged.live_.contains(order.id) ||
            order.visible > std::min(order.qty, order.peak) || (!order.visible && order.peak)) {
            throw std::invalid_argument("invalid book snapshot");
        }
        auto level = staged.levels(order.side).try_emplace(order.price).first;
        auto& queue = level->second;
        queue.push_back(order);
        staged.live_.emplace(order.id, Location{level, std::prev(queue.end())});
    }
    if (!staged.bids_.empty() && !staged.asks_.empty() &&
        staged.best(Side::Buy) >= staged.best(Side::Sell)) {
        throw std::invalid_argument("crossed snapshot");
    }
    bids_.swap(staged.bids_);
    asks_.swap(staged.asks_);
    live_.swap(staged.live_);
}

std::vector<Order> Book::snapshot() const {
    std::vector<Order> orders;
    orders.reserve(live_.size());
    for (auto it = bids_.rbegin(); it != bids_.rend(); ++it) {
        orders.insert(orders.end(), it->second.begin(), it->second.end());
    }
    for (const auto& [price, queue] : asks_) {
        orders.insert(orders.end(), queue.begin(), queue.end());
    }
    return orders;
}

}  // namespace fulcrum::control
