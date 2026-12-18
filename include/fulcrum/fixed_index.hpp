#pragma once
#include <bit>
#include <cstddef>
#include <stdexcept>
#include <vector>

#include "fulcrum/types.hpp"

namespace fulcrum {
// Linear probing with backward-shift deletion. At most half of the slots are
// occupied, so an unsuccessful probe always terminates at a free slot.
template <class T>
class FixedIndex {
    struct Slot {
        OrderId key{};
        T value{};
        bool used{};
    };
    std::vector<Slot> slots;
    std::size_t mask, limit, count{};
    static std::size_t capacity(std::size_t n) {
        if (!n || n > UINT32_MAX) throw std::invalid_argument("invalid live order capacity");
        return std::bit_ceil(n * 2);
    }
    std::size_t home(OrderId k) const {
        k ^= k >> 30;
        k *= 0xbf58476d1ce4e5b9ULL;
        k ^= k >> 27;
        k *= 0x94d049bb133111ebULL;
        return static_cast<std::size_t>(k ^ (k >> 31)) & mask;
    }
    std::size_t probe(OrderId k) const {
        auto i = home(k);
        while (slots[i].used && slots[i].key != k) i = (i + 1) & mask;
        return i;
    }

public:
    explicit FixedIndex(std::size_t n) : slots(capacity(n)), mask(slots.size() - 1), limit(n) {}
    [[nodiscard]] bool full() const { return count == limit; }
    const T* find(OrderId k) const {
        const auto& s = slots[probe(k)];
        return s.used ? &s.value : nullptr;
    }
    T* find(OrderId k) {
        auto& s = slots[probe(k)];
        return s.used ? &s.value : nullptr;
    }
    void add(OrderId k, T v) {
        emplace(k, [&] { return v; });
    }
    // The factory runs only after validation and must not mutate this index.
    template <class Factory>
    void emplace(OrderId k, Factory make) {
        auto& s = slots[probe(k)];
        if (s.used) throw std::invalid_argument("duplicate order id");
        if (full()) throw std::length_error("live order capacity");
        s = {k, make(), true};
        ++count;
    }
    void erase(OrderId k) {
        auto hole = probe(k);
        if (!slots[hole].used) throw std::logic_error("missing order id");
        erase_at(hole);
    }
    bool extract(OrderId k, T& value) {
        auto hole = probe(k);
        if (!slots[hole].used) return false;
        value = slots[hole].value;
        erase_at(hole);
        return true;
    }

private:
    void erase_at(std::size_t hole) {
        for (auto j = (hole + 1) & mask; slots[j].used; j = (j + 1) & mask) {
            auto base = home(slots[j].key);
            // Move a key only if its probe chain passes through the hole.
            if (((hole - base) & mask) < ((j - base) & mask)) {
                slots[hole] = slots[j];
                hole = j;
            }
        }
        slots[hole].used = false;
        --count;
    }
};
}  // namespace fulcrum
