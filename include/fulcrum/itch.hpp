#pragma once
#include <array>
#include <cstddef>
#include <iosfwd>
#include <optional>
#include <span>
#include <string_view>
#include <type_traits>

#include "fulcrum/fixed_index.hpp"
#include "fulcrum/types.hpp"

namespace fulcrum {
enum class ItchType { Add, Cancel, Delete, Execute, Replace };
enum class Decode { Ok, Skipped, Malformed };
struct ItchEvent {
    Timestamp time{};
    SeqNum seq{};
    ItchType type{};
    Side side{};  // defined on Add only
    Price price{};
    Qty qty{};
    OrderId id{}, new_id{};
    bool operator==(const ItchEvent&) const = default;
};
static_assert(std::is_trivially_copyable_v<ItchEvent>);
class ItchDecoder {
    std::array<char, 8> symbol{};
    std::optional<std::uint64_t> locate;

public:
    explicit ItchDecoder(std::string_view ticker);
    Decode decode(std::span<const unsigned char> frame, SeqNum seq, ItchEvent& event) noexcept;
};

struct Top {
    Price bid{}, ask{};
    Qty bid_qty{}, ask_qty{};
    bool operator==(const Top&) const = default;
};

// Capture a snapshot after each applied event. A zeroed top signals loss
// of a previously valid market in detailed mode.
class Depth {
public:
    struct Display {
        bool buy;
        Price price;
        Qty size;
    };

private:
    struct Level {
        Price price;
        std::uint64_t qty;
    };
    FixedIndex<Display> orders;
    std::vector<Level> bids, asks;
    std::size_t limit;
    Top previous{};
    static auto locate(std::vector<Level>& levels, Price price);
    void add(OrderId id, Display order);

public:
    explicit Depth(std::size_t max_orders = 65536, std::size_t levels_per_side = 8192);
    void apply(const ItchEvent& e);
    const Display* reference(OrderId id) const { return orders.find(id); }
    std::uint64_t volume(bool buy, Price price) const;
    bool snapshot(Top& result, bool detailed = true);
};

struct DayStats {
    std::uint64_t frames{}, bytes{}, events{}, snapshots{}, invalidations{};
    std::array<Timestamp, 6> markers{};
};
// Full-day mode requires O S Q M E C in order, including the terminal C.
DayStats itch_day(std::istream& feed, std::string_view symbol, std::ostream& csv);

// Decode two-byte length-prefixed TotalView-ITCH 5.0 messages for one symbol.
// Emit replay-ready snapshots when the displayed top of book changes.
std::size_t itch_quotes(std::istream& feed, std::string_view symbol, std::ostream& csv,
                        bool detailed = false);

}  // namespace fulcrum
