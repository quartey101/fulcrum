#include "fulcrum/replay.hpp"

#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <optional>
#include <sstream>
#include <utility>

#include "fulcrum/ledger.hpp"
#include "fulcrum/risk.hpp"

namespace fulcrum {

Rejection check_order(const Order& order, std::int64_t position, Qty multiplier, Limits limits) {
    if (limits.tick <= 0 || order.price <= 0 || order.price % limits.tick != 0) {
        return Rejection::PriceGrid;
    }
    if (!multiplier || !order.qty || order.qty > limits.max_order) return Rejection::Size;
    const std::int64_t cap = limits.max_position;
    const std::int64_t change = order.side == Side::Buy ? order.qty : -std::int64_t{order.qty};
    if (position > cap - change || position < -cap - change) return Rejection::Position;
    // Division avoids multiplying a hostile quantity by an extreme tick price.
    if (order.price > limits.max_notional / multiplier / order.qty) return Rejection::Notional;
    return Rejection::None;
}

namespace {
constexpr double year_ns = 365.0 * 24 * 60 * 60 * 1e9;

const char* reason(Rejection why) {
    switch (why) {
        case Rejection::None:
            return "ok";
        case Rejection::Size:
            return "size";
        case Rejection::PriceGrid:
            return "grid";
        case Rejection::Position:
            return "position";
        case Rejection::Notional:
            return "notional";
    }
    throw std::logic_error("unknown rejection");
}

// Only for positive model prices, with room for outward rounding.
Price to_ticks(double amount) {
    if (!std::isfinite(amount) || amount >= 0x1p63) throw std::overflow_error("price overflow");
    return amount <= 0 ? 0 : static_cast<Price>(amount);
}

class Simulation {
public:
    Simulation(const Strategy& config, std::ostream& output)
        : cfg(config), out(output), ledger({config.multiplier, 1}) {
        if (cfg.share_fee < 0 || !cfg.multiplier || cfg.half_spread <= 0 || cfg.options.tick <= 0 ||
            cfg.stock.tick <= 0 || !std::isfinite(cfg.max_stress) || cfg.max_stress < 0 ||
            !std::isfinite(cfg.max_drawdown) || cfg.max_drawdown <= 0) {
            throw std::invalid_argument("invalid strategy configuration");
        }
        out.imbue(std::locale::classic());
        out << std::fixed << std::setprecision(6)
            << "time_ns,seq,event,spot,fair,option_qty,option_ticks,expired,hedge_qty,hedge_ticks,"
               "unhedged_qty,bid_ticks,ask_ticks,contracts,shares,cash_ticks,delta,pnl,gamma,vega,"
               "stress,drawdown,rejections,hedge_fill_rate,option_fill_rate,hedge_full_rate,option_"
               "full_rate,hedge_slippage,slippage_per_share,slippage_bps,option_slippage\n";
    }

    void on_event(const MarketEvent& event) {
        auto& pos = result.position;
        rejections.clear();
        std::int64_t option_qty = 0;
        Price option_ticks = 0;
        Qty expired = 0;
        const char* kind = "stock";
        if (const auto* quote = std::get_if<StockQuote>(&event.data)) {
            refresh(*quote);
        } else if (std::holds_alternative<Unavailable>(event.data)) {
            if (spot == 0) throw std::invalid_argument("missing initial quote");
            stock.cancel(1);
            stock.cancel(2);
            options.cancel(bid_id);
            options.cancel(ask_id);
            previous = {};
            valid = false;
            kind = "unavailable";
        } else {
            if (spot == 0) throw std::invalid_argument("stock quote required before customer flow");
            const auto flow = std::get<OptionFlow>(event.data);
            if (flow.limit != kNoPrice && (flow.limit <= 0 || flow.limit % cfg.options.tick)) {
                throw std::invalid_argument("invalid customer limit");
            }
            kind = flow.side == Side::Buy ? "buy" : "sell";
            const auto exec = options.submit({next++, flow.side, flow.limit, flow.qty},
                                             Duration::ImmediateOrCancel);
            expired = exec.expired;
            result.option_stats.record(flow.qty, flow.qty - expired);
            for (const auto& fill : exec.fills) {
                const auto before = pos.contracts;
                settle(0, opposite(flow.side), fill);
                option_qty += pos.contracts - before;
                option_ticks = fill.price;
                ++result.option_fills;
            }
        }

        // Customer orders see only previously posted quotes. After each input,
        // cancel stale quotes, revalue, hedge, then post the next pair.
        options.cancel(bid_id);
        options.cancel(ask_id);
        auto contract = cfg.option;
        contract.spot = spot;
        contract.years -= static_cast<double>(event.time) / year_ns;
        const auto mark = bsm(contract);
        if (option_qty) {
            result.option_slippage +=
                (static_cast<double>(option_ticks) - mark.price * kTicksPerDollar) *
                static_cast<double>(option_qty) * cfg.multiplier / kTicksPerDollar;
        }
        const double units = static_cast<double>(pos.contracts) * cfg.multiplier;
        const double exposure = units * mark.delta;
        if (!std::isfinite(exposure) || std::abs(exposure) >= 0x1p62) {
            throw std::overflow_error("delta overflow");
        }
        const auto need = -std::llround(exposure) - pos.shares;
        stress = scenarios(contract, mark.price);
        const auto before = pos.shares;
        const auto hedge_ticks = schedule(need, event.time);
        const auto traded = pos.shares - before;

        const double tick = static_cast<double>(cfg.options.tick);
        const double half = static_cast<double>(cfg.half_spread);
        const double fair = mark.price * kTicksPerDollar;
        const Price bid = to_ticks(std::floor((fair - half) / tick) * tick);
        const Price ask = to_ticks(std::ceil((fair + half) / tick) * tick);
        if (bid >= ask) throw std::overflow_error("quote spread lost at model precision");
        result.delta = exposure + static_cast<double>(pos.shares);
        result.pnl = static_cast<double>(pos.cash) / kTicksPerDollar +
                     static_cast<double>(pos.shares) * spot + units * mark.price;
        high_water = std::max(high_water, result.pnl);
        const double drawdown = high_water - result.pnl;
        const double loss = stress.worst_loss(units, static_cast<double>(pos.shares));
        result.peak_stress = std::max(result.peak_stress, loss);
        result.max_drawdown = std::max(result.max_drawdown, drawdown);
        result.halted = result.max_drawdown >= cfg.max_drawdown;
        if (!valid) {
            reject("quotes", "unavailable");
        } else if (result.halted) {
            reject("quotes", "drawdown");
        } else {
            bid_id = post(Side::Buy, bid);
            ask_id = post(Side::Sell, ask);
        }
        out << event.time << ',' << event.seq << ',' << kind << ',' << spot << ',' << mark.price
            << ',' << option_qty << ',' << option_ticks << ',' << expired << ',' << traded << ','
            << hedge_ticks << ',' << need - traded << ',' << displayed(Side::Buy) << ','
            << displayed(Side::Sell) << ',' << pos.contracts << ',' << pos.shares << ',' << pos.cash
            << ',' << result.delta << ',' << result.pnl << ',' << units * mark.gamma << ','
            << units * mark.vega / 100 << ',' << loss << ',' << drawdown << ',' << rejections << ','
            << result.hedge_stats.volume_rate() << ',' << result.option_stats.volume_rate() << ','
            << result.hedge_stats.order_rate() << ',' << result.option_stats.order_rate() << ','
            << result.hedge_slippage.dollars() << ','
            << result.hedge_slippage.per_share(result.hedge_stats.filled) << ','
            << result.hedge_slippage.bps() << ',' << result.option_slippage << '\n';
    }

    Result result;

private:
    const Strategy& cfg;
    std::ostream& out;
    Ledger ledger;
    void settle(std::size_t instrument, Side side, Fill fill) {
        Price fee{};
        if (instrument == 1 && __builtin_mul_overflow(cfg.share_fee, fill.qty, &fee)) {
            throw std::overflow_error("fee overflow");
        }
        ledger.apply({ledger.journal().size() + 1, instrument, side, fill.qty, fill.price, fee});
        result.position = {ledger.holding(0).quantity, ledger.holding(1).quantity, ledger.cash()};
    }
    // This strategy posts at most one resting order per side on each book.
    Book stock{2, 1}, options{2, 1};
    OrderId next = 3, bid_id = 0, ask_id = 0;
    double spot = 0, high_water = 0;
    Stress stress{};
    StockQuote previous{};
    bool valid = false;
    std::string rejections;

    Price displayed(Side side) const {
        const Price p = options.best(side);
        return p == kNoPrice ? 0 : p;
    }

    void refresh(StockQuote q) {
        if (q.bid <= 0 || q.ask <= q.bid || q.bid % cfg.stock.tick || q.ask % cfg.stock.tick ||
            !q.depth)
            throw std::invalid_argument("invalid stock quote or depth");
        // For same-price incremental updates subtract simulated consumption.
        // A new price or complete legacy snapshot resets that side.
        auto update = [&](OrderId id, Price price, Price old, Qty size, Qty prior) {
            const Qty used = q.ask_depth && price == old && previous.ask_depth
                                 ? prior - std::min(prior, stock.remaining(id))
                                 : 0;
            stock.cancel(id);
            return size > used ? size - used : Qty{0};
        };
        const Qty bids = update(1, q.bid, previous.bid, q.depth, previous.depth);
        const Qty asks =
            update(2, q.ask, previous.ask, q.ask_depth ? q.ask_depth : q.depth, previous.ask_depth);
        if (bids) stock.submit({1, Side::Buy, q.bid, bids});
        if (asks) stock.submit({2, Side::Sell, q.ask, asks});
        previous = q;
        valid = true;
        const double prior_spot = spot;
        spot = (static_cast<double>(q.bid) + static_cast<double>(q.ask)) / (2 * kTicksPerDollar);
        if (prior_spot > 0) {
            const double move = std::log(spot / prior_spot);
            variance = 0.94 * variance + 0.06 * move * move;
        }
    }

    void reject(const char* leg, const char* why) {
        if (!rejections.empty()) rejections += '|';
        rejections += leg;
        rejections += '-';
        rejections += why;
        ++result.rejected;
    }

    bool approved(Order order, bool is_stock) {
        const auto why =
            is_stock ? check_order(order, result.position.shares, 1, cfg.stock)
                     : check_order(order, result.position.contracts, cfg.multiplier, cfg.options);
        const char* leg = is_stock ? "hedge" : (order.side == Side::Buy ? "bid" : "ask");
        if (why != Rejection::None) {
            reject(leg, reason(why));
            return false;
        }
        // Above the stress limit, still permit a strictly risk-reducing fill.
        const double units = static_cast<double>(result.position.contracts) * cfg.multiplier;
        const double shares = static_cast<double>(result.position.shares);
        const double change = (order.side == Side::Buy ? 1.0 : -1.0) * order.qty;
        const double after = is_stock ? stress.worst_loss(units, shares + change)
                                      : stress.worst_loss(units + change * cfg.multiplier, shares);
        if (after > cfg.max_stress && after >= stress.worst_loss(units, shares)) {
            reject(leg, "stress");
            return false;
        }
        return true;
    }

    OrderId post(Side side, Price price) {
        const Order order{next++, side, price, cfg.quote_size};
        if (!approved(order, false)) return 0;
        options.submit(order);
        return order.id;
    }

    double variance = 1e-6;
    std::optional<Timestamp> bucket;
    struct Pending {
        Timestamp time;
        std::int64_t quantity;
        Price bid, ask;
    };
    std::optional<Pending> pending;

    Price schedule(std::int64_t need, Timestamp now) {
        if (!cfg.hedge_enabled || !valid) {
            pending.reset();
            return 0;
        }
        if (pending) {
            if (now - pending->time < cfg.latency) return 0;
            const auto [time, requested, bid, ask] = *pending;
            pending.reset();
            // Revalidate at arrival. Never send a stale hedge in the wrong direction.
            if ((requested > 0) != (need > 0) || !need) return 0;
            return hedge(std::abs(requested) < std::abs(need) ? requested : need, bid, ask);
        }
        if (cfg.interval) {
            const auto key = now / cfg.interval;
            if (bucket == key) return 0;
            bucket = key;
        }
        double band = cfg.hedge_band;
        if (cfg.adaptive) band = std::clamp(0.01 / std::sqrt(variance + 1e-12), 1.0, 30.0);
        if (cfg.cost_aware) {
            const double spread = static_cast<double>(previous.ask - previous.bid) / 2;
            // Reduced-form objective: 0.001 dollars per squared residual share.
            band = (spread + static_cast<double>(cfg.share_fee)) / (0.001 * kTicksPerDollar);
        }
        if (std::abs(static_cast<double>(need)) <= band) return 0;
        if (cfg.latency) {
            pending = Pending{now, need, previous.bid, previous.ask};
            return 0;
        }
        return hedge(need, previous.bid, previous.ask);
    }

    Price hedge(std::int64_t need, Price bid, Price ask) {
        const Side side = need > 0 ? Side::Buy : Side::Sell;
        const Price price = stock.best(opposite(side));
        if (price == kNoPrice) return 0;
        if (std::abs(need) > std::numeric_limits<Qty>::max()) {
            reject("hedge", "size");
            return 0;
        }
        const Order order{next++, side, price, static_cast<Qty>(std::abs(need))};
        if (!approved(order, true)) return 0;
        const auto exec = stock.submit(order, Duration::ImmediateOrCancel);
        result.hedge_stats.record(order.qty, order.qty - exec.expired);
        for (const auto& fill : exec.fills) {
            settle(1, side, fill);
            result.hedge_slippage.record(side, fill.price, fill.qty, bid, ask);
            ++result.hedge_fills;
        }
        return price;
    }
};
}  // namespace

Result backtest(std::vector<MarketEvent> tape, const Strategy& config, std::ostream& report) {
    if (tape.empty()) throw std::invalid_argument("empty tape");
    std::ostringstream buffer;
    Simulation simulation(config, buffer);
    replay(std::move(tape), [&](const MarketEvent& event) { simulation.on_event(event); });
    report << std::move(buffer).str();
    if (!report) throw std::runtime_error("report write failed");
    return simulation.result;
}

}  // namespace fulcrum
