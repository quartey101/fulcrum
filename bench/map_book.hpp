#pragma once

#include <list>
#include <map>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include "fulcrum/book.hpp"
#include "fulcrum/types.hpp"
// Frozen allocation and latency control from accc9ef.
namespace fulcrum::control {
struct Execution {
    std::vector<Fill> fills;
    Qty expired = 0;
    bool operator==(const Execution&) const = default;
};

// One instrument. Orders retain FIFO priority within a price level.
class Book {
public:
    Book() = default;
    Book(const Book&) = delete;
    Book& operator=(const Book&) = delete;

    Execution submit(Order order, Duration duration = Duration::Rest);
    bool cancel(OrderId id);
    Execution modify(OrderId id, Price price, Qty qty);
    [[nodiscard]] std::optional<std::uint64_t> spread() const;
    [[nodiscard]] std::uint64_t depth(Side side, Price price) const;
    [[nodiscard]] Qty remaining(OrderId id) const;
    void restore(std::span<const Order> state);
    [[nodiscard]] Price best(Side side) const;
    [[nodiscard]] std::vector<Order> snapshot() const;  // bids then asks, best first

private:
    using Queue = std::list<Order>;
    using Levels = std::map<Price, Queue>;
    Levels bids_, asks_;
    // Both iterators stay valid until their specific level or order is erased.
    struct Location {
        Levels::iterator level;
        Queue::iterator order;
    };
    std::unordered_map<OrderId, Location> live_;
    Levels& levels(Side side);
    void erase(Location location);
};

}  // namespace fulcrum::control
