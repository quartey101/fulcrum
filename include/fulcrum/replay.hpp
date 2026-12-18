#pragma once

#include <algorithm>
#include <cstdint>
#include <iosfwd>
#include <stdexcept>
#include <tuple>
#include <variant>
#include <vector>

#include "fulcrum/book.hpp"
#include "fulcrum/pricing.hpp"

namespace fulcrum {

template <class Payload>
struct Event {
    Timestamp time;
    SeqNum seq;
    Payload data;
};

// Validate the entire ordering before any side effects. The callback receives
// only the current event, never the remaining tape.
template <class Payload, class Handler>
void replay(std::vector<Event<Payload>> tape, Handler&& handler) {
    auto key = [](const auto& event) { return std::tie(event.time, event.seq); };
    std::sort(tape.begin(), tape.end(),
              [&](const auto& a, const auto& b) { return key(a) < key(b); });
    for (std::size_t i = 1; i < tape.size(); ++i) {
        if (key(tape[i - 1]) == key(tape[i])) throw std::invalid_argument("duplicate event key");
    }
    for (const auto& event : tape) handler(event);
}

struct StockQuote {
    Price bid, ask;
    Qty depth;          // bid depth, also ask depth for legacy snapshots
    Qty ask_depth = 0;  // positive for independent top-of-book updates
};

struct Unavailable {};

struct OptionFlow {
    Side side;  // customer's side
    Qty qty;
    Price limit = kNoPrice;
};

using MarketEvent = Event<std::variant<StockQuote, OptionFlow, Unavailable>>;

struct Limits {
    Price tick;
    Qty max_order;
    Qty max_position;
    Price max_notional;  // ticks, inclusive of multiplier
};

enum class Rejection { None, PriceGrid, Size, Position, Notional };
[[nodiscard]] Rejection check_order(const Order& order, std::int64_t position, Qty multiplier,
                                    Limits limits);

struct Strategy {
    Option option{Right::Call, 100, 100, 30.0 / 365, 0.04, 0, 0.2};  // spot from tape
    Qty multiplier = 100;
    Price half_spread = 500;
    Qty quote_size = 1;
    bool hedge_enabled = true;
    bool adaptive = false;
    bool cost_aware = false;
    Timestamp interval = 0;      // ns, first event after each boundary
    Timestamp latency = 0;       // ns, execute at first event after delay
    Price share_fee = 0;         // ticks
    Qty hedge_band = 0;          // tolerate this many whole shares of residual exposure
    double max_stress = 2500;    // dollars
    double max_drawdown = 1000;  // dollars, latches quoting off for the session
    Limits options{100, 5, 3, 10000 * kTicksPerDollar};
    Limits stock{100, 500, 500, 50000 * kTicksPerDollar};
};

struct Portfolio {
    std::int64_t contracts = 0;
    std::int64_t shares = 0;
    Price cash = 0;
};

struct FillStats {
    std::uint64_t requested{}, filled{}, attempts{}, complete{};
    void record(std::uint64_t size, std::uint64_t executed) {
        if (!size || executed > size) throw std::logic_error("invalid fill");
        if (size > UINT64_MAX - requested) throw std::overflow_error("requested volume");
        requested += size;
        filled += executed;
        ++attempts;
        if (size == executed) ++complete;
    }
    // -1 distinguishes an undefined fraction from an attempted order with no fills.
    double volume_rate() const {
        return requested ? static_cast<double>(filled) / static_cast<double>(requested) : -1;
    }
    double order_rate() const {
        return attempts ? static_cast<double>(complete) / static_cast<double>(attempts) : -1;
    }
};

struct Result {
    FillStats option_stats, hedge_stats;
    Portfolio position;
    double pnl = 0;  // marked dollars, initial capital zero
    double delta = 0;
    double max_drawdown = 0, peak_stress = 0;
    bool halted = false;
    std::size_t option_fills = 0, hedge_fills = 0, rejected = 0;
};

[[nodiscard]] std::vector<MarketEvent> read_tape(std::istream& input);
[[nodiscard]] Result backtest(std::vector<MarketEvent> tape, const Strategy& config,
                              std::ostream& report);

}  // namespace fulcrum
