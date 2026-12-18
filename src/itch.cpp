#include "fulcrum/itch.hpp"

#include <algorithm>
#include <array>
#include <istream>
#include <map>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <unordered_map>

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

    bool emit(Timestamp time, SeqNum seq, std::ostream& out, bool detailed) {
        if (bids.empty() || asks.empty() || bids.rbegin()->first >= asks.begin()->first) {
            if (detailed && previous[0]) out << time << ',' << seq << ",unavailable,0,0,0,0\n";
            previous = {};
            return false;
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
        out << time << ',' << seq << (detailed ? ",top," : ",stock,") << bid << ',' << ask << ','
            << top[2];
        if (detailed) out << ',' << top[3];
        out << '\n';
        return true;
    }
};

}  // namespace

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

std::size_t itch_quotes(std::istream& feed, std::string_view symbol, std::ostream& csv,
                        bool detailed) {
    ItchDecoder decoder(symbol);
    Depth book;
    Bytes msg{};
    std::size_t count = 0;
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
        ItchEvent event;
        const auto status = decoder.decode({msg.data(), size + 2}, seq, event);
        if (status == Decode::Skipped) continue;
        if (status == Decode::Malformed) throw std::invalid_argument("malformed ITCH frame");
        book.apply(event);
        if (book.emit(event.time, event.seq, csv, detailed)) ++count;
    }
    if (!csv) throw std::runtime_error("ITCH output failed");
    if (!count) throw std::invalid_argument("no usable two-sided quotes for symbol");
    return count;
}

}  // namespace fulcrum
