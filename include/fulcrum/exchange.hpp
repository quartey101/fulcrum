#pragma once

#include "fulcrum/book.hpp"

namespace fulcrum {
enum class Action : std::uint8_t { Buy = 1, Sell, Cancel, Modify };
enum class Status : std::uint8_t { Ok, Invalid, Missing, Capacity, UnknownSymbol };

struct Request {
    Action action;
    std::uint16_t symbol;
    std::uint32_t sequence;
    OrderId id;
    Price price;
    Qty qty;
};

struct Reply {
    Status status{};
    Qty traded{}, remaining{};
    Price last = kNoPrice, bid = kNoPrice, ask = kNoPrice;
    bool operator==(const Reply&) const = default;
};

// The caller routes by symbol. IDs are local to that symbol.
Reply match(Book& book, const Request& request);
// Replay observers also need each individual maker fill.
Reply trace_match(Book& book, const Request& request, Execution& execution);
}  // namespace fulcrum
