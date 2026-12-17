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

using Bytes = std::array<unsigned char, 65535>;

std::uint64_t read_be(const Bytes& msg, unsigned offset, unsigned count) {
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
    void apply(const Bytes& msg) {
        const auto type = msg[0];
        const auto id = read_be(msg, 11, 8);
        if (type == 'A' || type == 'F') {
            if (msg[19] != 'B' && msg[19] != 'S') throw std::invalid_argument("invalid ITCH side");
            add(id, {msg[19] == 'B', static_cast<Price>(read_be(msg, 32, 4)),
                     static_cast<Qty>(read_be(msg, 20, 4))});
            return;
        }
        auto it = orders.find(id);
        if (it == orders.end()) throw std::invalid_argument("unknown ITCH order reference");
        auto& order = it->second;
        const bool buy = order.buy;
        auto& levels = buy ? bids : asks;
        const Qty n =
            type == 'D' || type == 'U' ? order.size : static_cast<Qty>(read_be(msg, 19, 4));
        if (!n || n > order.size) throw std::invalid_argument("invalid ITCH reduction");
        auto& total = levels.at(order.price);
        total -= n;
        if (!total) levels.erase(order.price);
        order.size -= n;
        if (!order.size) orders.erase(it);
        if (type == 'U') {
            add(read_be(msg, 19, 8), {buy, static_cast<Price>(read_be(msg, 31, 4)),
                                      static_cast<Qty>(read_be(msg, 27, 4))});
        }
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

std::size_t itch_quotes(std::istream& feed, std::string_view symbol, std::ostream& csv,
                        bool detailed) {
    if (symbol.empty() || symbol.size() > 8)
        throw std::invalid_argument("expected 1-8 byte symbol");
    std::string padded(symbol);
    padded.resize(8, ' ');
    Depth book;
    Bytes msg{};
    std::optional<std::uint64_t> locate;
    std::size_t count = 0;
    csv << "time_ns,seq,event,price_ticks,ask_ticks,qty" << (detailed ? ",ask_qty\n" : "\n");
    for (SeqNum seq = 1;; ++seq) {
        auto* data = reinterpret_cast<char*>(msg.data());
        if (!feed.read(data, 2)) {
            if (feed.eof() && feed.gcount() == 0) break;
            throw std::invalid_argument("short ITCH length prefix");
        }
        const auto size = read_be(msg, 0, 2);
        if (!size || !feed.read(data, static_cast<std::streamsize>(size))) {
            throw std::invalid_argument("empty or truncated ITCH frame");
        }
        const auto expected = length(msg[0]);
        if (!expected) continue;
        if (size != expected) throw std::invalid_argument("wrong ITCH message length");
        const auto code = read_be(msg, 1, 2);
        if (!locate) {
            if ((msg[0] != 'A' && msg[0] != 'F') || std::string_view(data + 24, 8) != padded)
                continue;
            locate = code;
        }
        if (code != *locate) continue;
        book.apply(msg);
        if (book.emit(read_be(msg, 5, 6), seq, csv, detailed)) ++count;
    }
    if (!csv) throw std::runtime_error("ITCH output failed");
    if (!count) throw std::invalid_argument("no usable two-sided quotes for symbol");
    return count;
}

}  // namespace fulcrum
