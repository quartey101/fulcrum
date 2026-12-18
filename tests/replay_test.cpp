#include "fulcrum/replay.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>

namespace {
using namespace fulcrum;
constexpr StockQuote start{999900, 1000100, 500};
constexpr OptionFlow buy{Side::Buy, 1};
constexpr OptionFlow sell{Side::Sell, 1};

TEST(Replay, OrdersByTimeThenSequenceBeforeDispatch) {
    std::string events;
    replay<char>({{2, 0, 'c'}, {1, 2, 'b'}, {1, 1, 'a'}}, [&](const auto& e) { events += e.data; });
    EXPECT_EQ(events, "abc");
    EXPECT_THROW(replay<char>({{0, 0, 'd'}, {1, 1, 'e'}, {1, 1, 'f'}},
                              [&](const auto& e) { events += e.data; }),
                 std::invalid_argument);
    EXPECT_EQ(events, "abc");
}

TEST(Replay, ReadsStrictCsvIncludingCrLf) {
    std::istringstream input(
        "time_ns,seq,event,price_ticks,ask_ticks,qty\r\n"
        "# customer order\r\n1,0,sell,24000,0,15\r\n");
    auto tape = read_tape(input);
    ASSERT_EQ(tape.size(), 1U);
    auto order = std::get<OptionFlow>(tape.at(0).data);
    EXPECT_EQ(order.qty, 15U);
    EXPECT_EQ(order.limit, 24000);
    EXPECT_EQ(order.side, Side::Sell);
    for (auto row : {"1,1,buy,0,0,-1", "0,1,buy,0,0,0", "2,0,buy,0,0,4294967296", "0,1,buy,0,0,1x",
                     "0,0,no,1,1,1", "1,2", "0,1,sell,1,2,3"}) {
        std::istringstream bad(row);
        EXPECT_THROW((void)read_tape(bad), std::invalid_argument) << row;
    }
}

TEST(Replay, InvalidTapeCannotPublishPartialResults) {
    std::ostringstream report;
    EXPECT_THROW((void)backtest({}, {}, report), std::invalid_argument);
    EXPECT_THROW((void)backtest({{1, 1, buy}}, {}, report), std::invalid_argument);
    EXPECT_THROW((void)backtest({{1, 1, start}, {2, 1, StockQuote{100, 99, 1}}}, {}, report),
                 std::invalid_argument);
    EXPECT_THROW((void)backtest({{0, 0, start}, {1, 0, OptionFlow{Side::Buy, 1, 999}}}, {}, report),
                 std::invalid_argument);
    EXPECT_THROW((void)backtest({{0, 0, start}, {3000000000000000ULL, 1, sell}}, {}, report),
                 std::invalid_argument);
    EXPECT_TRUE(report.str().empty());
}

TEST(Risk, ChecksBothDirectionsAndOverflow) {
    const Limits cap{100, 2, 3, 20000};
    EXPECT_EQ(check_order({1, Side::Buy, 100, 2}, 1, 100, cap), Rejection::None);
    EXPECT_EQ(check_order({1, Side::Buy, 100, 2}, 2, 100, cap), Rejection::Position);
    EXPECT_EQ(check_order({1, Side::Sell, 100, 2}, -2, 100, cap), Rejection::Position);
    EXPECT_EQ(check_order({1, Side::Buy, 200, 2}, 0, 100, cap), Rejection::Notional);
    EXPECT_EQ(check_order({1, Side::Buy, 120, 1}, 0, 100, cap), Rejection::PriceGrid);
    EXPECT_EQ(check_order({1, Side::Sell, 100, 3}, 0, 100, cap), Rejection::Size);
    constexpr Price max = std::numeric_limits<Price>::max();
    EXPECT_EQ(check_order({1, Side::Buy, max, 2}, 0, 100, {1, 2, 3, max}), Rejection::Notional);
    EXPECT_EQ(check_order({1, Side::Buy, 100, 1}, max, 100, cap), Rejection::Position);
}

TEST(Strategy, TradesAtPreviousQuoteAndHedgesAtAsk) {
    std::ostringstream out;
    const auto r = backtest({{0, 0, start}, {1, 0, OptionFlow{Side::Buy, 4}}}, {}, out);
    EXPECT_EQ(r.position.contracts, -1);
    EXPECT_EQ(r.position.shares, 53);
    EXPECT_EQ(r.position.cash, 25100 * 100 - 53 * start.ask);
    EXPECT_LE(std::abs(r.delta), 0.5);
    EXPECT_NEAR(r.pnl, 5.34383, 1e-4);
    EXPECT_NE(out.str().find("-1,25100,3,53,1000100"), std::string::npos);
}

TEST(Strategy, PutHedgeUsesOppositeDirection) {
    std::ostringstream out;
    Strategy cfg;
    cfg.option.right = Right::Put;
    const auto r = backtest({{0, 0, start}, {1, 0, buy}}, cfg, out);
    EXPECT_EQ(r.position.shares, -47);
    EXPECT_LE(std::abs(r.delta), 0.5);
}

TEST(Strategy, ExhaustedDepthStaysEmptyUntilRefresh) {
    std::ostringstream out;
    const auto r =
        backtest({{0, 0, StockQuote{start.bid, start.ask, 2}}, {1, 0, buy}, {2, 0, buy}}, {}, out);
    EXPECT_EQ(r.position.shares, 2);
    EXPECT_EQ(r.hedge_fills, 1U);
    EXPECT_LT(r.delta, -100);
}

TEST(Strategy, ReducingSideRemainsLiveAtLimit) {
    std::ostringstream out;
    Strategy cfg;
    cfg.options.max_position = 1;
    cfg.stock.max_order = 10;
    const auto r = backtest({{0, 0, start}, {0, 1, buy}, {0, 2, buy}, {0, 3, sell}}, cfg, out);
    EXPECT_EQ(r.option_fills, 2U);
    EXPECT_EQ(r.hedge_fills, 0U);
    EXPECT_EQ(r.position.contracts, 0);
    EXPECT_EQ(r.position.shares, 0);
    EXPECT_NE(out.str().find("hedge-size|ask-position"), std::string::npos);
    EXPECT_EQ(r.rejected, 4U);
}

TEST(Strategy, UnmarketableFlowDoesNotRest) {
    std::ostringstream out;
    auto r = backtest({{0, 0, start},
                       {1, 1, OptionFlow{Side::Buy, 1, 20000}},
                       {2, 1, StockQuote{949900, 950100, 500}}},
                      {}, out);
    EXPECT_EQ(r.option_fills, 0U);
    EXPECT_EQ(r.position.cash, 0);
}

TEST(Replay, SessionIsByteIdenticalAndReconciles) {
    std::ifstream file(FULCRUM_SESSION);
    ASSERT_TRUE(file);
    auto tape = read_tape(file);
    std::ostringstream first, second;
    const auto r = backtest(tape, {}, first);
    std::reverse(tape.begin(), tape.end());
    (void)backtest(tape, {}, second);
    EXPECT_EQ(first.str(), second.str());
    EXPECT_EQ(r.option_fills, 6U);
    EXPECT_EQ(r.hedge_fills, 8U);
    EXPECT_EQ(r.rejected, 3U);
    EXPECT_EQ(r.position.contracts, 0);
    EXPECT_EQ(r.position.shares, 0);
    EXPECT_EQ(r.position.cash, 153800);
    EXPECT_DOUBLE_EQ(r.pnl, 15.38);
}
}  // namespace

namespace {
TEST(Risk, StressRejectsBothQuotesBeforeTheyReachTheExchange) {
    Strategy cfg;
    cfg.max_stress = 1;
    std::ostringstream csv;
    auto r = backtest({{0, 0, start}, {1, 0, buy}}, cfg, csv);
    EXPECT_EQ(r.option_fills, 0U);
    EXPECT_NE(csv.str().find("bid-stress|ask-stress"), std::string::npos);
}

TEST(Risk, DrawdownLatchStopsQuotingAndKeepsHedging) {
    Strategy cfg;
    cfg.max_drawdown = 1;
    std::ostringstream csv;
    auto r = backtest({{0, 0, start},
                       {1, 0, buy},
                       {2, 0, StockQuote{1199900, 1200100, 500}},
                       {3, 0, sell},
                       {4, 0, start},
                       {5, 0, sell}},
                      cfg, csv);
    EXPECT_TRUE(r.halted);
    EXPECT_GT(r.max_drawdown, 1);
    EXPECT_EQ(r.option_fills, 1U);
    EXPECT_EQ(r.hedge_fills, 3U);
    EXPECT_NE(csv.str().find("quotes-drawdown"), std::string::npos);
}

TEST(Strategy, HedgeBandReducesTurnoverOnSameTape) {
    std::vector<MarketEvent> tape{{0, 0, start}, {1, 0, buy}, {2, 0, buy}};
    std::ostringstream csv;
    Strategy cfg;
    cfg.hedge_band = 60;
    auto band = backtest(tape, cfg, csv);
    EXPECT_EQ(band.hedge_fills, 1U);
    EXPECT_EQ(band.position.shares, 107);
    cfg.hedge_enabled = false;
    auto off = backtest(tape, cfg, csv);
    EXPECT_EQ(off.position.shares, 0);
    EXPECT_EQ(off.option_fills, band.option_fills);
    EXPECT_GT(off.peak_stress, band.peak_stress);
}
}  // namespace

namespace {
TEST(Risk, HedgedLongOptionsStillHaveVolatilityRisk) {
    std::ostringstream out;
    const auto r = backtest({{0, 0, start}, {1, 0, sell}}, {}, out);
    EXPECT_GT(r.peak_stress, 50);
    EXPECT_LE(std::abs(r.delta), 0.5);
}
}  // namespace

namespace {
TEST(Replay, StaleQuotesCannotExecuteAndBidChangesPreserveConsumedAskDepth) {
    std::istringstream input(
        "0,0,top,999900,1000100,500,20\n1,0,buy,0,0,1,0\n"
        "2,0,top,999800,1000100,400,20\n3,0,unavailable,0,0,0,0\n4,0,buy,0,0,1,0\n");
    std::ostringstream out;
    auto result = backtest(read_tape(input), {}, out);
    EXPECT_EQ(result.option_fills, 1U);
    EXPECT_EQ(result.position.shares, 20);
    EXPECT_NE(out.str().find("quotes-unavailable"), std::string::npos);
}
}  // namespace

namespace {
TEST(Strategy, FeesAndArrivalTime) {
    Strategy cfg;
    cfg.share_fee = 10;
    cfg.latency = 5;
    std::ostringstream out;
    auto r = backtest({{0, 0, start}, {1, 0, buy}, {5, 0, start}}, cfg, out);
    EXPECT_EQ(r.hedge_fills, 0U);
    r = backtest({{0, 0, start}, {1, 0, buy}, {6, 0, start}}, cfg, out);
    EXPECT_EQ(r.position.cash, 25100 * 100 - 53 * (start.ask + 10));
    r = backtest({{0, 0, start}, {1, 0, buy}, {6, 0, sell}}, cfg, out);
    EXPECT_EQ(r.hedge_fills, 0U);
}
}  // namespace

namespace {
TEST(Strategy, VolumeAndWholeOrderRates) {
    Strategy cfg;
    cfg.multiplier = 22;  // 22 * 0.534... rounds to 12 shares
    std::ostringstream out;
    const StockQuote thin{start.bid, start.ask, 8};
    auto r = backtest({{0, 0, thin}, {1, 0, OptionFlow{Side::Buy, 2}}}, cfg, out);
    EXPECT_EQ(r.hedge_stats.requested, 12U);
    EXPECT_DOUBLE_EQ(r.hedge_stats.volume_rate(), 8.0 / 12);
    EXPECT_DOUBLE_EQ(r.hedge_stats.order_rate(), 0);
    EXPECT_DOUBLE_EQ(r.option_stats.volume_rate(), 0.5);
    EXPECT_DOUBLE_EQ(r.option_stats.order_rate(), 0);
    r = backtest({{0, 0, start}, {1, 0, buy}}, cfg, out);
    EXPECT_DOUBLE_EQ(r.hedge_stats.volume_rate(), 1);
    EXPECT_DOUBLE_EQ(r.option_stats.volume_rate(), 1);
    EXPECT_DOUBLE_EQ(r.hedge_stats.order_rate(), 1);
    EXPECT_DOUBLE_EQ(r.option_stats.order_rate(), 1);
    r = backtest({{0, 0, start}}, cfg, out);
    EXPECT_EQ(r.hedge_stats.volume_rate(), -1);
    EXPECT_EQ(r.option_stats.order_rate(), -1);
    const std::vector<MarketEvent> tape{{0, 0, start}, {1, 0, buy}, {6, 0, thin}};
    EXPECT_EQ(backtest(tape, cfg, out).hedge_stats.volume_rate(), 1);
    cfg.latency = 5;
    r = backtest(tape, cfg, out);
    EXPECT_EQ(r.hedge_stats.attempts, 1U);
    EXPECT_DOUBLE_EQ(r.hedge_stats.volume_rate(), 8.0 / 12);
}
}  // namespace

namespace {
TEST(Slippage, MultipleFillsAndHalfTickPrecision) {
    Slippage s;
    s.record(Side::Buy, 1000200, 6, 999900, 1000100);
    s.record(Side::Buy, 1000300, 4, 999900, 1000100);
    EXPECT_DOUBLE_EQ(s.dollars(), 0.24);
    EXPECT_DOUBLE_EQ(s.per_share(10), 0.024);
    EXPECT_DOUBLE_EQ(s.bps(), 2.4);
    Slippage sell_cost;
    sell_cost.record(Side::Sell, 999800, 10, 999900, 1000100);
    EXPECT_DOUBLE_EQ(sell_cost.dollars(), 0.2);
    sell_cost.record(Side::Sell, 1000100, 1, 999900, 1000101);
    EXPECT_DOUBLE_EQ(sell_cost.dollars(), 0.19005);
}
TEST(Slippage, ArrivalPreservesDecisionMid) {
    std::ostringstream out;
    Strategy cfg;
    auto r = backtest({{0, 0, start}, {1, 0, buy}}, cfg, out);
    EXPECT_DOUBLE_EQ(r.hedge_slippage.dollars(), 0.53);
    EXPECT_DOUBLE_EQ(r.hedge_slippage.per_share(53), 0.01);
    EXPECT_DOUBLE_EQ(r.hedge_slippage.bps(), 1);
    EXPECT_LT(r.option_slippage, 0);
    cfg.latency = 5;
    r = backtest({{0, 0, start}, {1, 0, buy}, {6, 0, StockQuote{1009900, 1010100, 500}}}, cfg, out);
    EXPECT_EQ(r.position.shares, 53);
    EXPECT_DOUBLE_EQ(r.hedge_slippage.dollars(), 53.53);
    EXPECT_DOUBLE_EQ(r.hedge_slippage.bps(), 101);
}
}  // namespace
