#pragma once

#include <array>
#include <cstddef>
#include <iosfwd>
#include <optional>
#include <span>
#include <string_view>
#include <type_traits>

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

// Decode two-byte length-prefixed TotalView-ITCH 5.0 messages for one symbol.
// Emit replay-ready snapshots when the displayed top of book changes.
std::size_t itch_quotes(std::istream& feed, std::string_view symbol, std::ostream& csv,
                        bool detailed = false);

}  // namespace fulcrum
