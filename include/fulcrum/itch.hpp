#pragma once

#include <cstddef>
#include <iosfwd>
#include <string_view>

namespace fulcrum {

// Decode two-byte length-prefixed TotalView-ITCH 5.0 messages for one symbol.
// Emit replay-ready snapshots when the displayed top of book changes.
std::size_t itch_quotes(std::istream& feed, std::string_view symbol, std::ostream& csv,
                        bool detailed = false);

}  // namespace fulcrum
