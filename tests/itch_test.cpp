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

#include <fstream>
namespace {
using namespace fulcrum;
TEST(Itch, OriginalFeedGoldens) {
    for (std::string name : {"top", "legacy", "demo"}) {
        std::ifstream raw(FULCRUM_GOLDEN + name + ".bin", std::ios::binary),
            golden(FULCRUM_GOLDEN + name + ".csv", std::ios::binary);
        ASSERT_TRUE(raw && golden);
        std::ostringstream out, expected;
        expected << golden.rdbuf();
        itch_quotes(raw, name == "demo" ? "DEMO" : "XYZ", out, name != "legacy");
        EXPECT_EQ(out.str(), expected.str());
    }
}
TEST(Itch, ExactNormalizedEvents) {
    ItchDecoder decoder("XYZ");
    ItchEvent e{};
    auto decode = [&](const std::string& s) {
        return decoder.decode({reinterpret_cast<const unsigned char*>(s.data()), s.size()}, 5, e);
    };
    constexpr auto t = 50000000000ULL;
    auto check = [&](const std::string& s, ItchEvent expected) {
        ASSERT_EQ(decode(s), Decode::Ok);
        EXPECT_EQ(e, expected);
    };
    check(bid, {t, 5, ItchType::Add, Side::Buy, 995000, 100, 1});
    check(ask, {t, 5, ItchType::Add, Side::Sell, 996000, 80, 2});
    check(frame('E', 1, be(40, 4) + be(1, 8)), {t, 5, ItchType::Execute, {}, 0, 40, 1});
    check(frame('C', 2, be(30, 4) + be(11, 8) + "Y" + be(995500, 4)),
          {t, 5, ItchType::Execute, {}, 995500, 30, 2});
    check(frame('D', 1, ""), {t, 5, ItchType::Delete, {}, 0, 0, 1});
    check(frame('U', 1, be(3, 8) + be(100, 4) + be(995100, 4)),
          {t, 5, ItchType::Replace, {}, 995100, 100, 1, 3});
    check(frame('X', 1, be(15, 4)), {t, 5, ItchType::Cancel, {}, 0, 15, 1});
    EXPECT_EQ(decode(frame('D', 2, "", 9)), Decode::Skipped);
    EXPECT_EQ(decode(bid.substr(1)), Decode::Malformed);
}
}  // namespace

namespace {
TEST(Itch, CapacityAndReplaceAreAtomic) {
    Depth book(3, 1);
    book.apply({0, 0, ItchType::Add, Side::Buy, 100, 10, 1});
    book.apply({0, 0, ItchType::Add, Side::Buy, 100, 4, 2});
    book.apply({0, 0, ItchType::Add, Side::Sell, 110, 5, 3});
    EXPECT_THROW(book.apply({0, 0, ItchType::Add, Side::Buy, 100, 1, 4}), std::length_error);
    EXPECT_THROW(book.apply({0, 0, ItchType::Replace, {}, 101, 10, 1, 4}), std::length_error);
    Top top;
    ASSERT_TRUE(book.snapshot(top));
    EXPECT_EQ(top, (Top{100, 110, 14, 5}));
    book.apply({0, 0, ItchType::Delete, {}, 0, 0, 2});
    book.apply({0, 0, ItchType::Replace, {}, 101, 10, 1, 4});
    ASSERT_TRUE(book.snapshot(top));
    EXPECT_EQ(top, (Top{101, 110, 10, 5}));
}
}  // namespace

namespace {
TEST(Itch, RequiresOrderedSessionBoundaries) {
    auto marker = [](char c) { return be(12, 2) + 'S' + be(0, 4) + be(1, 6) + c; };
    const auto day = marker('O') + marker('S') + marker('Q') + bid + ask + marker('M') +
                     marker('E') + marker('C');
    std::ostringstream out;
    std::istringstream feed(day);
    auto stats = fulcrum::itch_day(feed, "XYZ", out);
    EXPECT_EQ(stats.frames, 8U);
    EXPECT_EQ(stats.bytes, day.size());
    EXPECT_EQ(stats.events, 2U);
    EXPECT_EQ(stats.snapshots, 1U);
    for (auto bad :
         {day.substr(14), day.substr(0, day.size() - 14), day + ask, marker('O') + day}) {
        std::istringstream input(bad);
        EXPECT_THROW(fulcrum::itch_day(input, "XYZ", out), std::invalid_argument);
    }
}
}  // namespace
