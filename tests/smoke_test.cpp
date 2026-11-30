// Phase 0 smoke tests: prove the toolchain, the test framework and the
// sanitizer wiring work. Real tests start in Phase 1.

#include <gtest/gtest.h>

#include <type_traits>

#include "fulcrum/build_info.hpp"
#include "fulcrum/types.hpp"

// GCC announces sanitizers with __SANITIZE_*__; Clang with __has_feature.
#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define FULCRUM_HAS_ASAN 1
#  endif
#  if __has_feature(thread_sanitizer)
#    define FULCRUM_HAS_TSAN 1
#  endif
#endif
#if defined(__SANITIZE_ADDRESS__)
#  define FULCRUM_HAS_ASAN 1
#endif
#if defined(__SANITIZE_THREAD__)
#  define FULCRUM_HAS_TSAN 1
#endif

namespace {

using namespace fulcrum;

TEST(Smoke, TypesHaveLockedWidthsAndSignedness) {
    EXPECT_TRUE((std::is_same_v<Price, std::int64_t>));
    EXPECT_TRUE((std::is_same_v<Qty, std::uint32_t>));
    EXPECT_TRUE((std::is_same_v<OrderId, std::uint64_t>));
    EXPECT_TRUE((std::is_same_v<Timestamp, std::uint64_t>));
}

TEST(Smoke, TickScaleMatchesItch) {
    // $123.45 is 1'234'500 ticks at 4 implied decimal places.
    constexpr Price p = 123 * kTicksPerDollar + 4500;
    EXPECT_EQ(p, 1'234'500);
}

TEST(Smoke, NoPriceSentinelIsBelowEveryRealPrice) {
    EXPECT_LT(kNoPrice, Price{0});
    EXPECT_LT(kNoPrice, -1'000'000 * kTicksPerDollar);
}

TEST(Smoke, OppositeSide) {
    EXPECT_EQ(opposite(Side::Buy), Side::Sell);
    EXPECT_EQ(opposite(Side::Sell), Side::Buy);
}

TEST(Smoke, BuildInfoIsPopulated) {
    const BuildInfo info = build_info();
    EXPECT_FALSE(info.compiler_id.empty());
    EXPECT_FALSE(info.compiler_version.empty());
    EXPECT_FALSE(info.build_type.empty());
}

// Guards against a "green" run that was never actually instrumented.
TEST(Smoke, SanitizerIsActiveWhenPresetRequestsIt) {
#if defined(FULCRUM_EXPECT_ASAN)
#  if !defined(FULCRUM_HAS_ASAN)
    FAIL() << "Preset requested ASan but the binary is not instrumented";
#  endif
#endif
#if defined(FULCRUM_EXPECT_TSAN)
#  if !defined(FULCRUM_HAS_TSAN)
    FAIL() << "Preset requested TSan but the binary is not instrumented";
#  endif
#endif
    SUCCEED();
}

}  // namespace
