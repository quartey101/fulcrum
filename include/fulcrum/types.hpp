#pragma once
// Core vocabulary types shared by every Fulcrum module.
//
// Design decisions (locked; see docs/decisions.md):
//   * Prices are signed 64-bit integer TICKS, never float/double.
//       - Exact equality: a price level lookup must never miss because
//         0.1 + 0.2 != 0.3 in binary floating point.
//       - Deterministic: integer arithmetic gives bit-identical results on
//         every compiler/CPU, which the byte-identical replay test relies on.
//       - Signed, because price DIFFERENCES (spreads, P&L per share, price
//         band checks) are naturally negative, and some instruments
//         (spreads, futures calendars) trade at negative prices.
//   * 1 tick = $0.0001 (kTicksPerDollar = 10'000). This is the fixed-point
//     scale Nasdaq ITCH 5.0 uses for prices, so the parser needs no rescaling.
//     The exchange's minimum price increment for a given instrument is a
//     separate, per-instrument setting (e.g. 100 ticks = $0.01), checked by
//     pre-trade risk, not baked into the type.
//   * Quantity is unsigned 32-bit (an order can never have negative size).
//   * OrderId is unsigned 64-bit (never wraps in practice: 2^64 ids).
//   * Timestamp is unsigned 64-bit nanoseconds (since midnight for ITCH,
//     since simulation start for synthetic runs). 2^64 ns ~= 584 years.
//
// These are plain aliases, not strong types. Trade-off: aliases keep Phase 1
// code simple, but the compiler will not stop you passing a Qty where a Price
// is expected. -Wconversion / -Wsign-conversion catch the signed/unsigned
// mixes; tests must catch the rest. Revisit if that bites.

#include <cstdint>
#include <limits>

namespace fulcrum {

using Price     = std::int64_t;   // ticks
using Qty       = std::uint32_t;  // shares / contracts
using OrderId   = std::uint64_t;
using Timestamp = std::uint64_t;  // nanoseconds
using SeqNum    = std::uint64_t;  // tie-breaker for events with equal Timestamp

inline constexpr Price kTicksPerDollar = 10'000;

// Sentinel for "no price" (e.g. a market order, or an empty side's best price).
// Using the minimum value means a missing price can never be mistaken for a
// real, positive one.
inline constexpr Price kNoPrice = std::numeric_limits<Price>::min();

enum class Side : std::uint8_t { Buy, Sell };

[[nodiscard]] constexpr Side opposite(Side s) noexcept {
    return s == Side::Buy ? Side::Sell : Side::Buy;
}

// Compile-time guarantees other modules are allowed to rely on.
static_assert(sizeof(Price) == 8 && std::numeric_limits<Price>::is_signed);
static_assert(sizeof(Qty) == 4 && !std::numeric_limits<Qty>::is_signed);
static_assert(sizeof(OrderId) == 8 && sizeof(Timestamp) == 8);
static_assert(sizeof(Side) == 1);

}  // namespace fulcrum
