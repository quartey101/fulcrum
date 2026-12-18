#pragma once

#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <vector>

#include "fulcrum/fixed_index.hpp"
#include "fulcrum/types.hpp"

namespace fulcrum {

struct Order {
    OrderId id;
    Side side;
    Price price;  // kNoPrice submits a market order
    Qty qty;
    Qty peak = 0;     // zero displays the entire remainder
    Qty visible = 0;  // current iceberg slice, owned by the book
    bool operator==(const Order&) const = default;
};

struct Fill {
    OrderId maker;
    OrderId taker;
    Price price;
    Qty qty;
    bool operator==(const Fill&) const = default;
};

enum class Duration { Rest, ImmediateOrCancel, FillOrKill, PostOnly };

class Fills {
public:
    static constexpr std::size_t capacity = 1024;
    // Copy only active slots. Do not clear the unused tail for passive orders.
    Fills() noexcept {}
    Fills(const Fills& other) noexcept { *this = other; }
    Fills& operator=(const Fills& other) noexcept {
        if (this != &other) {
            used = other.used;
            std::copy_n(other.data(), used, storage.data());
        }
        return *this;
    }
    const Fill* data() const { return storage.data(); }
    const Fill* begin() const { return data(); }
    const Fill* end() const { return data() + used; }
    const Fill& operator[](std::size_t i) const { return storage[i]; }
    const Fill& at(std::size_t i) const {
        if (i >= used) throw std::out_of_range("fill");
        return storage[i];
    }
    const Fill& front() const { return at(0); }
    const Fill& back() const { return at(used - 1); }
    std::size_t size() const { return used; }
    bool empty() const { return !used; }
    void push_back(Fill f) {
        if (used == capacity) throw std::length_error("execution capacity");
        storage[used++] = f;
    }
    bool operator==(const Fills& b) const { return std::equal(begin(), end(), b.begin(), b.end()); }
    bool operator==(const std::vector<Fill>& b) const {
        return std::equal(begin(), end(), b.begin(), b.end());
    }

private:
    std::array<Fill, capacity> storage;
    std::size_t used = 0;
};

struct Execution {
    Fills fills;
    Qty expired = 0;
    bool operator==(const Execution&) const = default;
};

// One instrument. Orders retain FIFO priority within a price level.
class Book {
public:
    explicit Book(std::size_t max_orders = 8192, std::size_t levels_per_side = 4096);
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
    using Index = std::uint32_t;
    static constexpr Index none = UINT32_MAX;
    struct Node {
        Order order{};
        Index prev = none, next = none, level = none;
    };
    // A compressed binary price trie in a flat slab. Each internal node
    // distinguishes one bit. Leaves store intrusive FIFO endpoints.
    struct Level {
        std::uint64_t key{}, bit{};
        Index parent = none;
        Index child[2]{none, none};
        Index head = none, tail = none;
    };
    struct Ladder {
        Ladder(std::size_t limit, bool high);
        std::vector<Level> slots;
        // Direct-mapped hints. Only the trie owns levels and orders them.
        std::vector<Index> hints;
        int shift;
        bool high;
        Index root = none, free = none, best = none;
        std::size_t bucket(std::uint64_t key) const;
        Index insert(std::uint64_t key);
        std::size_t count = 0;
        Index take();
        void release(Index i);
        Index descend(std::uint64_t key) const;
        Index find(Price p) const;
        Index ensure(Price p);
        Index next(Index i) const;
        void remove(Index i);
    };
    FixedIndex<Index> live_;
    std::vector<Node> nodes_;
    Index free_ = 0;
    Ladder bids_, asks_;
    Ladder& levels(Side side) { return side == Side::Buy ? bids_ : asks_; }
    const Ladder& levels(Side side) const { return side == Side::Buy ? bids_ : asks_; }
    bool passive(Side side, Price price) const;
    void unlink(Index i);
    void release(Index i);
    void erase(Index i);
    void rest(Order order);
    void append(Index i, Level& level);
    Execution execute(Order order, Duration duration, Index replacing);
};
}  // namespace fulcrum
