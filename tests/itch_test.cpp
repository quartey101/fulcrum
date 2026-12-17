#include "fulcrum/itch.hpp"

#include <gtest/gtest.h>

#include <sstream>
#include <stdexcept>
#include <string>

namespace {
std::string be(std::uint64_t n, unsigned width) {
    std::string s(width, '\0');
    while (width) {
        s[--width] = static_cast<char>(n & 255);
        n >>= 8;
    }
    return s;
}
std::string frame(char type, unsigned id, const std::string& tail, unsigned locate = 7) {
    auto data = type + be(locate, 2) + be(0, 2) + be(50000000000ULL, 6) + be(id, 8) + tail;
    return be(data.size(), 2) + data;
}
const auto bid = frame('A', 1, "B" + be(100, 4) + "XYZ     " + be(995000, 4));
const auto ask = frame('F', 2, "S" + be(80, 4) + "XYZ     " + be(996000, 4) + "TEST");

TEST(Itch, ReconstructsDisplayedTopWithoutMatchingAdds) {
    std::istringstream feed(
        bid + ask + frame('D', 2, "", 9) + frame('E', 1, be(40, 4) + be(10, 8)) +
        frame('C', 2, be(30, 4) + be(11, 8) + "Y" + be(995500, 4)) + frame('X', 1, be(15, 4)) +
        frame('U', 1, be(3, 8) + be(100, 4) + be(995100, 4)) + frame('D', 3, "") + bid);
    std::ostringstream csv;
    EXPECT_EQ(fulcrum::itch_quotes(feed, "XYZ", csv), 6U);
    EXPECT_EQ(csv.str(),
              "time_ns,seq,event,price_ticks,ask_ticks,qty\n"
              "50000000000,2,stock,995000,996000,80\n"
              "50000000000,4,stock,995000,996000,60\n"
              "50000000000,5,stock,995000,996000,50\n"
              "50000000000,6,stock,995000,996000,45\n"
              "50000000000,7,stock,995100,996000,50\n"
              "50000000000,9,stock,995000,996000,50\n");
}

TEST(Itch, RejectsTruncationCorruptSizeAndBadReferences) {
    for (const auto& bytes : {bid.substr(0, 1), ask.substr(0, 20), frame('A', 1, ""), bid + bid,
                              bid + frame('X', 1, be(101, 4)), bid + frame('D', 2, "")}) {
        std::istringstream feed(bytes);
        std::ostringstream csv;
        EXPECT_THROW(fulcrum::itch_quotes(feed, "XYZ", csv), std::invalid_argument);
    }
}
}  // namespace

namespace {
TEST(Itch, AsymmetricDepthAndInvalidations) {
    std::istringstream feed(bid + ask + frame('D', 2, "") + ask);
    std::ostringstream csv;
    EXPECT_EQ(fulcrum::itch_quotes(feed, "XYZ", csv, true), 2U);
    EXPECT_NE(csv.str().find("top,995000,996000,100,80"), std::string::npos);
    EXPECT_NE(csv.str().find("3,unavailable,0,0,0,0"), std::string::npos);
}
}  // namespace
