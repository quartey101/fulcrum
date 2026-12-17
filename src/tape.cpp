#include <charconv>
#include <istream>
#include <string>
#include <string_view>

#include "fulcrum/replay.hpp"

namespace fulcrum {
namespace {

template <class T>
T number(std::string_view field) {
    T value{};
    const auto end = field.data() + field.size();
    const auto [ptr, ec] = std::from_chars(field.data(), end, value);
    if (ec != std::errc{} || ptr != end) throw std::invalid_argument("invalid integer");
    return value;
}

MarketEvent parse(std::string_view row) {
    auto take = [&]() {
        auto comma = row.find(',');
        if (comma == row.npos) throw std::invalid_argument("missing field");
        auto field = row.substr(0, comma);
        row.remove_prefix(comma + 1);
        return field;
    };
    const auto time = number<Timestamp>(take());
    const auto seq = number<SeqNum>(take());
    const auto kind = take();
    const auto price = number<Price>(take());
    const auto ask = number<Price>(take());
    if (kind == "top") {
        const Qty bid_qty = number<Qty>(take());
        const Qty ask_qty = number<Qty>(row);
        if (!bid_qty || !ask_qty) throw std::invalid_argument("missing side");
        return {time, seq, StockQuote{price, ask, bid_qty, ask_qty}};
    }
    if (kind == "unavailable" && !price && !ask && row == "0,0") return {time, seq, Unavailable{}};
    if (row.ends_with(",0") && row.find(',') == row.size() - 2 && kind != "stock") {
        row.remove_suffix(2);
    }
    const auto qty = number<Qty>(row);
    if (!qty) throw std::invalid_argument("zero size");
    if (kind == "stock") return {time, seq, StockQuote{price, ask, qty}};
    if ((kind != "buy" && kind != "sell") || ask != 0 || price < 0) {
        throw std::invalid_argument("invalid event type or option price");
    }
    return {time, seq,
            OptionFlow{kind == "buy" ? Side::Buy : Side::Sell, qty, price == 0 ? kNoPrice : price}};
}
}  // namespace

std::vector<MarketEvent> read_tape(std::istream& input) {
    std::vector<MarketEvent> tape;
    std::string line;
    std::size_t n = 0;
    while (std::getline(input, line)) {
        ++n;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (n == 1 && (line == "time_ns,seq,event,price_ticks,ask_ticks,qty" ||
                       line == "time_ns,seq,event,price_ticks,ask_ticks,qty,ask_qty"))
            continue;
        if (line.empty() || line.front() == '#') continue;
        try {
            tape.push_back(parse(line));
        } catch (const std::invalid_argument& ex) {
            throw std::invalid_argument("line " + std::to_string(n) + ": " + ex.what());
        }
    }
    if (!input.eof()) throw std::runtime_error("tape read failed");
    return tape;
}
}  // namespace fulcrum
