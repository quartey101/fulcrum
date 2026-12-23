#include "fulcrum/itch.hpp"

#include <algorithm>
#include <array>
#include <istream>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string>

#include "fulcrum/types.hpp"

namespace fulcrum {
namespace {

using Bytes = std::array<unsigned char, 65537>;

std::uint64_t read_be(std::span<const unsigned char> msg, unsigned offset, unsigned count) {
    std::uint64_t value = 0;
    for (unsigned i = 0; i < count; ++i) value = (value << 8) | msg[offset + i];
    return value;
}

unsigned length(unsigned char type) {
    switch (type) {
        case 'A':
        case 'C':
            return 36;
        case 'F':
            return 40;
        case 'E':
            return 31;
        case 'X':
            return 23;
        case 'D':
            return 19;
        case 'U':
            return 35;
        default:
            return 0;
    }
}

}  // namespace

Depth::Depth(std::size_t max_orders, std::size_t levels_per_side)
    : orders(max_orders), limit(levels_per_side) {
    if (!limit) throw std::invalid_argument("invalid depth capacity");
    bids.reserve(limit);
    asks.reserve(limit);
}
auto Depth::locate(std::vector<Level>& levels, Price price) {
    return std::lower_bound(levels.begin(), levels.end(), price,
                            [](const Level& level, Price p) { return level.price < p; });
}
std::uint64_t Depth::volume(bool buy, Price p) const {
    const auto& side = buy ? bids : asks;
    auto it = std::lower_bound(side.begin(), side.end(), p,
                               [](const Level& l, Price value) { return l.price < value; });
    return it != side.end() && it->price == p ? it->qty : 0;
}
void Depth::add(OrderId id, Display order) {
    auto& levels = order.buy ? bids : asks;
    auto it = locate(levels, order.price);
    bool fresh = it == levels.end() || it->price != order.price;
    if (fresh && levels.size() == limit) throw std::length_error("ITCH price level capacity");
    orders.add(id, order);
    if (fresh) it = levels.insert(it, {order.price, 0});
    it->qty += order.size;
}
void Depth::apply(const ItchEvent& e) {
    bool replace = e.type == ItchType::Replace;
    if ((replace || e.type == ItchType::Add) && (!e.qty || e.price <= 0))
        throw std::invalid_argument("invalid ITCH add");
    if (e.type == ItchType::Add) return add(e.id, {e.side == Side::Buy, e.price, e.qty});
    auto* order = orders.find(e.id);
    if (!order) throw std::invalid_argument("unknown ITCH order reference");
    const bool buy = order->buy;
    auto& levels = buy ? bids : asks;
    auto it = locate(levels, order->price);
    Qty n = replace || e.type == ItchType::Delete ? order->size : e.qty;
    if (!n || n > order->size) throw std::invalid_argument("invalid ITCH reduction");
    if (replace) {
        if (e.new_id != e.id && orders.find(e.new_id))
            throw std::invalid_argument("duplicate reference");
        auto to = locate(levels, e.price);
        if (it->qty > n && levels.size() == limit && (to == levels.end() || to->price != e.price))
            throw std::length_error("ITCH replacement capacity");
    }
    it->qty -= n;
    if (!it->qty) levels.erase(it);
    order->size -= n;
    if (!order->size) orders.erase(e.id);
    if (replace) add(e.new_id, {buy, e.price, e.qty});
}
bool Depth::snapshot(Top& result, bool detailed) {
    if (bids.empty() || asks.empty() || bids.back().price >= asks.front().price) {
        bool changed = detailed && previous.bid;
        previous = {};
        result = {};
        return changed;
    }
    const auto [bid, b] = bids.back();
    const auto [ask, a] = asks.front();
    constexpr std::uint64_t cap = UINT32_MAX;
    const Top top{bid, ask, static_cast<Qty>(std::min(cap, detailed ? b : std::min(b, a))),
                  static_cast<Qty>(detailed ? std::min(cap, a) : 0)};
    if (top == previous) return false;
    previous = result = top;
    return true;
}

ItchDecoder::ItchDecoder(std::string_view ticker) {
    if (ticker.empty() || ticker.size() > 8)
        throw std::invalid_argument("expected 1-8 byte symbol");
    symbol.fill(' ');
    std::copy(ticker.begin(), ticker.end(), symbol.begin());
}

Decode ItchDecoder::decode(std::span<const unsigned char> frame, SeqNum seq,
                           ItchEvent& event) noexcept {
    if (frame.size() < 3 || read_be(frame, 0, 2) != frame.size() - 2) return Decode::Malformed;
    const auto msg = frame.subspan(2);
    const auto type = msg[0];
    const auto size = length(type);
    if (!size) return Decode::Skipped;
    if (size != msg.size()) return Decode::Malformed;
    const auto code = read_be(msg, 1, 2);
    if (locate && code != *locate) return Decode::Skipped;
    const bool add = type == 'A' || type == 'F';
    if (!locate && (!add || !std::equal(symbol.begin(), symbol.end(), msg.begin() + 24)))
        return Decode::Skipped;
    ItchEvent e{};
    e.seq = seq;
    e.time = read_be(msg, 5, 6);
    e.id = read_be(msg, 11, 8);
    auto qty = [&](unsigned i) { return static_cast<Qty>(read_be(msg, i, 4)); };
    if (add) {
        if (msg[19] != 'B' && msg[19] != 'S') return Decode::Malformed;
        e.type = ItchType::Add;
        e.side = msg[19] == 'B' ? Side::Buy : Side::Sell;
        e.price = qty(32);
        e.qty = qty(20);
    } else if (type == 'U') {
        e.type = ItchType::Replace;
        e.new_id = read_be(msg, 19, 8);
        e.price = qty(31);
        e.qty = qty(27);
    } else if (type == 'D')
        e.type = ItchType::Delete;
    else {
        e.type = type == 'X' ? ItchType::Cancel : ItchType::Execute;
        e.qty = qty(19);
        if (type == 'C') e.price = qty(32);
    }
    if ((e.type != ItchType::Delete && !e.qty) || ((add || type == 'U') && !e.price))
        return Decode::Malformed;
    locate = code;
    event = e;
    return Decode::Ok;
}

static DayStats scan(std::istream& feed, std::string_view symbol, std::ostream& csv, bool detailed,
                     bool full_day) {
    DayStats stats;
    constexpr std::string_view codes = "OSQMEC";
    std::size_t marker = 0;
    ItchDecoder decoder(symbol);
    Depth book;
    Bytes msg{};
    csv << "time_ns,seq,event,price_ticks,ask_ticks,qty" << (detailed ? ",ask_qty\n" : "\n");
    for (SeqNum seq = 1;; ++seq) {
        auto* data = reinterpret_cast<char*>(msg.data());
        if (!feed.read(data, 2)) {
            if (feed.eof() && feed.gcount() == 0) break;
            throw std::invalid_argument("short ITCH length prefix");
        }
        const auto size = read_be(msg, 0, 2);
        if (!size || !feed.read(data + 2, static_cast<std::streamsize>(size))) {
            throw std::invalid_argument("empty or truncated ITCH frame");
        }
        stats.frames = seq;
        stats.bytes += size + 2;
        if (full_day) {
            if (marker == codes.size() || (!marker && msg[2] != 'S'))
                throw std::invalid_argument("frame outside ITCH session");
            if (msg[2] == 'S') {
                if (size != 12 || msg[13] != static_cast<unsigned char>(codes[marker]))
                    throw std::invalid_argument("unexpected ITCH session marker");
                const auto t = read_be(msg, 7, 6);
                if ((marker && t < stats.markers[marker - 1]) || t >= 86400000000000ULL)
                    throw std::invalid_argument("invalid ITCH session timestamp");
                stats.markers[marker++] = t;
            }
        }
        ItchEvent event;
        const auto status = decoder.decode({msg.data(), size + 2}, seq, event);
        if (status == Decode::Skipped) continue;
        if (status == Decode::Malformed) throw std::invalid_argument("malformed ITCH frame");
        book.apply(event);
        ++stats.events;
        Top top;
        if (!book.snapshot(top, detailed)) continue;
        csv << event.time << ',' << event.seq;
        if (!top.bid) {
            ++stats.invalidations;
            csv << ",unavailable,0,0,0,0\n";
            continue;
        }
        csv << (detailed ? ",top," : ",stock,") << top.bid << ',' << top.ask << ',' << top.bid_qty;
        if (detailed) csv << ',' << top.ask_qty;
        csv << '\n';
        ++stats.snapshots;
    }
    if (!csv) throw std::runtime_error("ITCH output failed");
    if (full_day && marker != codes.size()) throw std::invalid_argument("incomplete ITCH day");
    if (!stats.snapshots) throw std::invalid_argument("no usable two-sided quotes for symbol");
    return stats;
}
DayStats itch_day(std::istream& feed, std::string_view symbol, std::ostream& csv) {
    return scan(feed, symbol, csv, true, true);
}
std::size_t itch_quotes(std::istream& feed, std::string_view symbol, std::ostream& csv,
                        bool detailed) {
    return scan(feed, symbol, csv, detailed, false).snapshots;
}

}  // namespace fulcrum
