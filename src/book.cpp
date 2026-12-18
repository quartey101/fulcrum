#include "fulcrum/book.hpp"

#include <bit>
#include <utility>

namespace fulcrum {
namespace {
std::uint64_t key_for(Price p) {
    return static_cast<std::uint64_t>(p) ^ (std::uint64_t{1} << 63);
}
std::size_t slots_for(std::size_t limit) {
    if (!limit || limit > UINT32_MAX / 2) throw std::invalid_argument("invalid price capacity");
    return limit * 2 - 1;
}
}  // namespace
Book::Ladder::Ladder(std::size_t limit, bool descending)
    : slots(slots_for(limit)),
      hints(std::bit_ceil(2 * limit), none),
      shift(64 - std::countr_zero(hints.size())),
      high(descending),
      free(0) {
    for (Index i = 1; i < slots.size(); ++i) slots[i - 1].parent = i;
}
Book::Index Book::Ladder::take() {
    if (free == none) throw std::length_error("level pool exhausted");
    auto i = free;
    free = slots[i].parent;
    slots[i] = {};
    return i;
}
void Book::Ladder::release(Index i) {
    slots[i].parent = free;
    free = i;
}
Book::Index Book::Ladder::descend(std::uint64_t key) const {
    Index i = root;
    while (i != none && slots[i].bit) i = slots[i].child[(key & slots[i].bit) != 0];
    return i;
}
Book::Index Book::Ladder::find(Price p) const {
    auto k = key_for(p);
    auto i = descend(k);
    return i != none && slots[i].key == k ? i : none;
}
std::size_t Book::Ladder::bucket(std::uint64_t key) const {
    return (key * 0x9e3779b97f4a7c15ULL) >> shift;
}
Book::Index Book::Ladder::ensure(Price p) {
    const auto k = key_for(p);
    auto& hint = hints[bucket(k)];
    if (hint != none && slots[hint].key == k) return hint;
    hint = insert(k);
    return hint;
}
Book::Index Book::Ladder::insert(std::uint64_t k) {
    auto leaf = descend(k);
    if (leaf != none && slots[leaf].key == k) return leaf;
    if (count == (slots.size() + 1) / 2) throw std::length_error("price level capacity");
    Index added = take();
    slots[added].key = k;
    ++count;
    if (best == none || (high ? k > slots[best].key : k < slots[best].key)) best = added;
    if (leaf == none) {
        root = added;
        return added;
    }
    // Insert a branch above the first less significant differing bit.
    auto split = std::bit_floor(k ^ slots[leaf].key);
    // Walk back from the neighboring leaf instead of descending from root twice.
    Index old = leaf, parent = slots[old].parent;
    while (parent != none && slots[parent].bit < split) {
        old = parent;
        parent = slots[old].parent;
    }
    auto branch = take();
    auto& fork = slots[branch];
    fork.bit = split;
    fork.parent = parent;
    bool right = (k & split) != 0;
    fork.child[right] = added;
    fork.child[!right] = old;
    slots[old].parent = slots[added].parent = branch;
    if (parent == none)
        root = branch;
    else
        slots[parent].child[slots[parent].child[1] == old] = branch;
    return added;
}
void Book::Ladder::remove(Index i) {
    auto& hint = hints[bucket(slots[i].key)];
    if (hint == i) hint = none;
    if (best == i) best = next(i);
    auto parent = slots[i].parent;
    if (parent == none)
        root = none;
    else {
        Index sibling = slots[parent].child[slots[parent].child[0] == i];
        Index above = slots[parent].parent;
        slots[sibling].parent = above;
        if (above == none)
            root = sibling;
        else
            slots[above].child[slots[above].child[1] == parent] = sibling;
        release(parent);
    }
    release(i);
    --count;
}
Book::Index Book::Ladder::next(Index i) const {
    while (slots[i].parent != none) {
        auto parent = slots[i].parent;
        if (slots[parent].child[high] == i) {
            i = slots[parent].child[!high];
            while (slots[i].bit) i = slots[i].child[high];
            return i;
        }
        i = parent;
    }
    return none;
}

Book::Book(std::size_t max_orders, std::size_t levels_per_side)
    : live_(max_orders),
      nodes_(max_orders),
      bids_(levels_per_side, true),
      asks_(levels_per_side, false) {
    for (Index i = 1; i < nodes_.size(); ++i) nodes_[i - 1].next = i;
}
Price Book::best(Side side) const {
    const auto& lane = levels(side);
    auto i = lane.best;
    return i == none ? kNoPrice
                     : std::bit_cast<Price>(lane.slots[i].key ^ (std::uint64_t{1} << 63));
}
void Book::append(Index i, Level& level) {
    auto& node = nodes_[i];
    node.prev = level.tail;
    node.next = none;
    if (level.tail == none)
        level.head = i;
    else
        nodes_[level.tail].next = i;
    level.tail = i;
}
bool Book::passive(Side side, Price price) const {
    const auto other = best(opposite(side));
    return other == kNoPrice || (side == Side::Buy ? price < other : price > other);
}
void Book::rest(Order order) {
    live_.emplace(order.id, [&] {
        auto& lane = levels(order.side);
        Index level = lane.ensure(order.price);
        Index i = free_;
        free_ = nodes_[i].next;
        nodes_[i].order = order;
        nodes_[i].level = level;
        append(i, lane.slots[level]);
        return i;
    });
}
void Book::unlink(Index i) {
    auto& node = nodes_[i];
    auto& lane = levels(node.order.side);
    auto& level = lane.slots[node.level];
    if (node.prev != none)
        nodes_[node.prev].next = node.next;
    else
        level.head = node.next;
    if (node.next != none)
        nodes_[node.next].prev = node.prev;
    else
        level.tail = node.prev;
    if (level.head == none) lane.remove(node.level);
}
void Book::release(Index i) {
    unlink(i);
    nodes_[i].next = free_;
    free_ = i;
}
void Book::erase(Index i) {
    live_.erase(nodes_[i].order.id);
    release(i);
}
bool Book::cancel(OrderId id) {
    Index i;
    if (!live_.extract(id, i)) return false;
    release(i);
    return true;
}
Execution Book::modify(OrderId id, Price price, Qty qty) {
    if (!qty || price == kNoPrice) throw std::invalid_argument("invalid replacement");
    auto pos = live_.find(id);
    if (!pos) throw std::out_of_range("missing order");
    const auto i = *pos;
    auto& node = nodes_[i];
    auto& o = node.order;
    if (o.price == price && qty <= o.qty) {
        o.qty = qty;
        o.visible = std::min(o.visible, qty);
        return {};
    }
    Order replacement{id, o.side, price, qty, std::min(o.peak, qty)};
    auto& lane = levels(o.side);
    if (price == o.price) {
        // Size increases lose priority, but a tail order is already last.
        if (node.next != none) {
            unlink(i);
            append(i, lane.slots[node.level]);
        }
    } else {
        if (!passive(o.side, price)) return execute(replacement, Duration::Rest, i);
        // A singleton releases a price slot. Otherwise reserve the destination
        // before unlinking so a full ladder rejects without changing priority.
        if (node.prev == none && node.next == none) {
            unlink(i);
            node.level = lane.ensure(price);
        } else {
            const auto destination = lane.ensure(price);
            unlink(i);
            node.level = destination;
        }
        append(i, lane.slots[node.level]);
    }
    replacement.visible = replacement.peak;
    o = replacement;
    return {};
}
Execution Book::submit(Order order, Duration duration) {
    if (!order.qty) throw std::invalid_argument("zero size");
    if (order.visible || order.peak > order.qty || (order.peak && order.price == kNoPrice))
        throw std::invalid_argument("invalid display quantity");
    if (order.price != kNoPrice && (duration == Duration::Rest || duration == Duration::PostOnly) &&
        passive(order.side, order.price)) {
        order.visible = order.peak;
        rest(order);
        return {};
    }
    if (live_.find(order.id)) throw std::invalid_argument("duplicate order id");
    return execute(order, duration, none);
}
Execution Book::execute(Order order, Duration duration, Index replacing) {
    const bool market = order.price == kNoPrice;
    const bool high = order.side == Side::Sell;
    auto& contra = levels(opposite(order.side));
    auto& own = levels(order.side);
    auto crosses = [&](Index i) {
        if (i == none) return false;
        auto p = nodes_[contra.slots[i].head].order.price;
        return market || (high ? p >= order.price : p <= order.price);
    };
    auto level = contra.best;
    if (duration == Duration::PostOnly && (market || crosses(level)))
        throw std::invalid_argument("post-only would take liquidity");
    const bool may_rest = !market && (duration == Duration::Rest || duration == Duration::PostOnly);
    bool bounded = may_rest && (live_.full() || own.count == (own.slots.size() + 1) / 2);
    // Check capacity and FOK before removing a replacement or touching makers.
    if (bounded || duration == Duration::FillOrKill || order.qty > Fills::capacity) {
        Qty left = order.qty;
        bool frees = false;
        for (auto l = level; left && crosses(l); l = contra.next(l)) {
            for (auto i = contra.slots[l].head; left && i != none; i = nodes_[i].next) {
                const auto n = nodes_[i].order.qty;
                if (left >= n) frees = true;
                left -= std::min(n, left);
            }
        }
        if (left && duration == Duration::FillOrKill) return {{}, order.qty};
        if (left && bounded) {
            if (replacing == none && !frees && live_.full())
                throw std::length_error("live order capacity");
            bool removes = replacing != none && nodes_[replacing].prev == none &&
                           nodes_[replacing].next == none;
            if (!removes && own.count == (own.slots.size() + 1) / 2 &&
                own.find(order.price) == none)
                throw std::length_error("price level capacity");
        }
        // Preflight large sweeps in FIFO rounds, including replenished slices.
        if (order.qty > Fills::capacity) {
            std::size_t fills = 0;
            Qty target = order.qty - left;
            for (auto l = level; target; l = contra.next(l)) {
                bool more = true;
                for (std::uint64_t round = 0; target && more; ++round) {
                    more = false;
                    for (auto i = contra.slots[l].head; target && i != none; i = nodes_[i].next) {
                        const auto& m = nodes_[i].order;
                        auto used = round ? (m.peak ? m.visible + (round - 1) * m.peak : m.qty) : 0;
                        if (used >= m.qty) continue;
                        auto size = m.peak ? (round ? m.peak : m.visible) : m.qty;
                        auto slice = std::min(size, static_cast<Qty>(m.qty - used));
                        more |= used + slice < m.qty;
                        target -= std::min(target, slice);
                        if (++fills > Fills::capacity)
                            throw std::length_error("execution capacity");
                    }
                }
            }
        }
    }
    if (replacing != none) erase(replacing);
    Execution result;
    while (order.qty && crosses(level)) {
        auto& queue = contra.slots[level];
        auto i = queue.head;
        auto& node = nodes_[i];
        auto& maker = node.order;
        auto traded = std::min(order.qty, maker.peak ? maker.visible : maker.qty);
        result.fills.push_back({maker.id, order.id, maker.price, traded});
        order.qty -= traded;
        maker.qty -= traded;
        if (maker.peak) maker.visible -= traded;
        if (!maker.qty) {
            bool last = node.next == none;
            erase(i);
            if (last && order.qty) level = contra.best;
        } else if (maker.peak && !maker.visible) {
            maker.visible = std::min(maker.peak, maker.qty);
            if (node.next != none) {
                queue.head = node.next;
                nodes_[queue.head].prev = none;
                append(i, queue);
            }
        }
    }
    if (order.qty && may_rest) {
        order.visible = std::min(order.peak, order.qty);
        rest(order);
    } else
        result.expired = order.qty;
    return result;
}
std::optional<std::uint64_t> Book::spread() const {
    if (!bids_.count || !asks_.count) return std::nullopt;
    return static_cast<std::uint64_t>(best(Side::Sell)) -
           static_cast<std::uint64_t>(best(Side::Buy));
}
std::uint64_t Book::depth(Side side, Price p) const {
    auto& lane = levels(side);
    auto l = lane.find(p);
    if (l == none) return 0;
    std::uint64_t sum = 0;
    for (auto i = lane.slots[l].head; i != none; i = nodes_[i].next) {
        auto& o = nodes_[i].order;
        sum += o.peak ? o.visible : o.qty;
    }
    return sum;
}
Qty Book::remaining(OrderId id) const {
    auto i = live_.find(id);
    return i ? nodes_[*i].order.qty : 0;
}
void Book::restore(std::span<const Order> state) {
    Book temp(nodes_.size(), (bids_.slots.size() + 1) / 2);
    for (auto o : state) {
        if (!o.qty || o.price == kNoPrice || temp.live_.find(o.id) ||
            o.visible > std::min(o.qty, o.peak) || (!o.visible && o.peak))
            throw std::invalid_argument("invalid book snapshot");
        temp.rest(o);
    }
    if (temp.bids_.count && temp.asks_.count && temp.best(Side::Buy) >= temp.best(Side::Sell))
        throw std::invalid_argument("crossed snapshot");
    std::swap(live_, temp.live_);
    nodes_.swap(temp.nodes_);
    std::swap(free_, temp.free_);
    std::swap(bids_, temp.bids_);
    std::swap(asks_, temp.asks_);
}
std::vector<Order> Book::snapshot() const {
    std::vector<Order> result;
    for (auto side : {Side::Buy, Side::Sell}) {
        auto& lane = levels(side);
        for (auto l = lane.best; l != none; l = lane.next(l)) {
            for (auto i = lane.slots[l].head; i != none; i = nodes_[i].next)
                result.push_back(nodes_[i].order);
        }
    }
    return result;
}
}  // namespace fulcrum
