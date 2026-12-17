#include "fulcrum/session.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace fulcrum {
Session::Session(std::vector<Instrument> assets, std::vector<Factor> factors, Price cash, Policy p)
    : assets_(std::move(assets)),
      risk_(assets_, std::move(factors), cash),
      opening_(cash),
      policy_(p),
      books_(assets_.size()) {
    if (cash < 0 || !p.order_cap || !p.position_cap || !p.orders_per_second || p.tick <= 0 ||
        p.fee_per_unit < 0 ||
        !(p.gross > 0 && p.net > 0 && p.stress > 0 && p.loss > 0 && p.price_deviation >= 0) ||
        !std::isfinite(p.gross + p.net + p.loss + p.price_deviation + p.stress)) {
        throw std::invalid_argument("invalid policy");
    }
}

double Session::equity() const {
    return static_cast<double>(risk_.ledger().cash()) / kTicksPerDollar + risk_.current().value;
}

void Session::monitor() {
    if (static_cast<double>(opening_) / kTicksPerDollar - equity() >= policy_.loss) stop();
    // Cancel outstanding commitments if the new mark invalidates their limits.
    for (auto it = orders_.begin(); it != orders_.end();) {
        const auto pending = it++->second;
        if (!check(pending.asset, pending.order).empty()) cancel(pending.order.id);
    }
}

void Session::clock(Timestamp t) {
    if (t < now_) throw std::invalid_argument("clock reversal");
    if (now_ != t) {
        risk_.advance(static_cast<double>(t) / (365.0 * 86400 * 1e9));
        now_ = t;
        monitor();
    }
}

void Session::market(std::size_t id, Factor factor) {
    risk_.market(id, factor);
    monitor();
}

std::string Session::check(std::size_t asset, Order order) const {
    const auto& p = policy_;
    if (halted_) return "halted";
    if (asset >= assets_.size()) return "asset";
    if (!order.qty || order.qty > p.order_cap) return "size";
    if (order.price <= 0 || order.price % p.tick || order.peak || order.visible) return "grid";
    const double mark = risk_.unit(asset).value;
    if (std::abs(static_cast<double>(order.price) / kTicksPerDollar - mark) >
        std::max(static_cast<double>(p.tick) / kTicksPerDollar, mark * p.price_deviation))
        return "band";
    const auto& current = risk_.current();
    double gross = current.gross, long_value = current.value, short_value = current.value;
    auto adverse = current.pnl;
    double position = static_cast<double>(risk_.ledger().holding(asset).quantity);
    long double cash = static_cast<long double>(risk_.ledger().cash());
    // Conservative envelope: each reservation can fill independently, in either order.
    auto include = [&](std::size_t i, Order o) {
        const auto& unit = risk_.unit(i);
        const double units = static_cast<double>(o.qty) * assets_[i].multiplier;
        const double sign = o.side == Side::Buy ? 1 : -1;
        if (i == asset && o.side == order.side) position += sign * o.qty;
        gross += units * unit.value;
        if (o.side == Side::Buy) {
            long_value += units * unit.value;
            cash -= static_cast<long double>(o.price) * static_cast<long double>(units);
        } else
            short_value -= units * unit.value;
        cash -= static_cast<long double>(p.fee_per_unit) * o.qty;
        for (std::size_t j = 0; j < adverse.size(); ++j) {
            adverse[j] += std::min(0.0, sign * units * unit.pnl[j]);
        }
    };
    for (const auto& [id, pending] : orders_) {
        if (id != order.id) include(pending.asset, pending.order);
    }
    include(asset, order);
    if (std::abs(position) > p.position_cap) return "position";
    if (cash < 0) return "cash";
    if (gross > p.gross) return "gross";
    if (long_value > p.net || short_value < -p.net) return "net";
    for (double change : adverse)
        if (change < -p.stress) return "stress";
    return {};
}

std::string Session::reserve(std::size_t asset, Order order) {
    if (!seen_.insert(order.id).second) return "duplicate";
    while (!frequency_.empty() && now_ - frequency_.front() >= 1'000'000'000)
        frequency_.pop_front();
    if (frequency_.size() >= policy_.orders_per_second) return "frequency";
    frequency_.push_back(now_);
    auto rejection = check(asset, order);
    if (!rejection.empty()) return rejection;
    try {
        books_[asset].submit(order, Duration::PostOnly);
    } catch (const std::invalid_argument&) {
        return "self-cross";
    }
    orders_.emplace(order.id, Commitment{asset, order});
    return "accepted";
}

bool Session::cancel(OrderId id) {
    auto it = orders_.find(id);
    if (it == orders_.end()) return false;
    books_[it->second.asset].cancel(id);
    orders_.erase(it);
    return true;
}

void Session::stop() {
    halted_ = true;
    while (!orders_.empty()) cancel(orders_.begin()->first);
}

Execution Session::flow(std::size_t asset, Order order) {
    if (!seen_.insert(order.id).second) throw std::invalid_argument("duplicate flow");
    if (order.price != kNoPrice && (order.price <= 0 || order.price % policy_.tick)) {
        throw std::invalid_argument("bad flow price");
    }
    auto execution = books_.at(asset).submit(order, Duration::ImmediateOrCancel);
    for (const auto& fill : execution.fills) {
        auto& maker = orders_.at(fill.maker).order;
        Price fee{};
        if (__builtin_mul_overflow(policy_.fee_per_unit, fill.qty, &fee)) {
            throw std::overflow_error("fee overflow");
        }
        risk_.fill(
            {risk_.ledger().journal().size() + 1, asset, maker.side, fill.qty, fill.price, fee});
        maker.qty -= fill.qty;
        if (!maker.qty) orders_.erase(fill.maker);
    }
    monitor();
    return execution;
}

namespace {
template <class... T>
void parse(std::istream& row, T&... args) {
    auto field = [&](auto& value) {
        row >> std::ws;
        if constexpr (std::is_unsigned_v<std::remove_reference_t<decltype(value)>>) {
            if (row.peek() == '-') throw std::invalid_argument("negative unsigned field");
        }
        if (!(row >> value)) throw std::invalid_argument("missing or invalid fields");
    };
    (field(args), ...);
    std::string extra;
    if (row >> extra) throw std::invalid_argument("unexpected field");
}
}  // namespace

void run_portfolio(std::istream& input, std::ostream& output, View view) {
    std::vector<Factor> factors;
    std::vector<Instrument> assets;
    Policy policy;
    Price cash = 0;
    std::optional<Session> session;
    std::ostringstream trace;
    trace << std::setprecision(14)
          << "event,time_ns,command,result,open_orders,executions,cash_ticks,equity,realized,"
             "unrealized,"
             "fees,gross,net,delta,gamma,theta,vega,rho,stress,halted,updates\n";
    std::string line;
    std::ostringstream detail;
    detail << std::setprecision(17);
    if (view == View::Trades)
        detail << "event,time_ns,execution,asset,side,qty,price_ticks,fee_ticks\n";
    if (view == View::Positions)
        detail << "event,time_ns,asset,factor,multiplier,strike,expiry,right,spot,vol,rate,yield,"
                  "qty,average_ticks,mark,delta,gamma,vega,theta,rho\n";
    unsigned seq = 0;
    std::size_t published = 0;
    while (std::getline(input, line)) {
        if (line.empty() || line.front() == '#') continue;
        std::istringstream row(line);
        std::string command;
        if (!session) {
            row >> command;
            if (command == "factor") {
                Factor f{};
                parse(row, f.spot, f.vol, f.rate, f.yield);
                factors.push_back(f);
            } else if (command == "asset") {
                Instrument a{};
                std::string type;
                parse(row, a.factor, a.multiplier, type, a.strike, a.expiry);
                if ((type != "stock" && type != "put" && type != "call") ||
                    ((type == "stock") != (a.strike == 0)))
                    throw std::invalid_argument("asset type");
                a.right = type == "put" ? Right::Put : Right::Call;
                assets.push_back(a);
            } else if (command == "policy") {
                parse(row, policy.order_cap, policy.position_cap, policy.gross, policy.net,
                      policy.stress, policy.loss, policy.price_deviation, policy.orders_per_second,
                      policy.tick, policy.fee_per_unit);
            } else if (command == "begin") {
                parse(row, cash);
                if (assets.empty()) throw std::invalid_argument("empty portfolio definition");
                session.emplace(assets, factors, cash, policy);
            } else
                throw std::invalid_argument("expected portfolio definition");
            continue;
        }
        Timestamp time{};
        if (row.peek() == '-' || !(row >> time >> command))
            throw std::invalid_argument("invalid event");
        session->clock(time);
        std::size_t id{};
        Order order{};
        std::string status = "ok";
        if (command == "market") {
            Factor f{};
            parse(row, id, f.spot, f.vol, f.rate, f.yield);
            session->market(id, f);
            factors.at(id) = f;
        } else if (command == "order" || command == "flow") {
            std::string side;
            parse(row, id, order.id, side, order.price, order.qty);
            if (side != "B" && side != "S") throw std::invalid_argument("bad side");
            order.side = side == "B" ? Side::Buy : Side::Sell;
            if (command == "order")
                status = session->reserve(id, order);
            else {
                if (!order.price) order.price = kNoPrice;
                const auto exec = session->flow(id, order);
                status = "expired-" + std::to_string(exec.expired);
            }
        } else if (command == "hedge") {
            std::size_t derivative{};
            parse(row, id, derivative, order.id);
            status = session->hedge(id, derivative, order.id);
        } else if (command == "cancel") {
            parse(row, order.id);
            if (!session->cancel(order.id)) status = "unknown";
        } else if (command == "stop") {
            std::string trailing;
            if (row >> trailing) throw std::invalid_argument("unexpected stop arguments");
            session->stop();
        } else
            throw std::invalid_argument("unknown portfolio command");
        const auto& risk = session->risk();
        const auto& book = risk.ledger();
        const auto& e = risk.current();
        if (view == View::Trades) {
            while (published < book.journal().size()) {
                const auto& t = book.journal().at(published++);
                detail << seq + 1 << ',' << time << ',' << t.execution << ',' << t.instrument << ','
                       << (t.side == Side::Buy ? "B" : "S") << ',' << t.qty << ',' << t.price << ','
                       << t.fee << '\n';
            }
        }
        long double realized = 0, unrealized = 0, fees = 0;
        for (std::size_t i = 0; i < assets.size(); ++i) {
            if (view == View::Positions) {
                const auto& a = assets[i];
                const auto& f = factors[a.factor];
                const auto& u = risk.unit(i);
                detail << seq + 1 << ',' << time << ',' << i << ',' << a.factor << ','
                       << a.multiplier << ',' << a.strike << ',' << a.expiry << ','
                       << (a.right == Right::Call ? "call" : "put") << ',' << f.spot << ',' << f.vol
                       << ',' << f.rate << ',' << f.yield << ',' << book.holding(i).quantity << ','
                       << book.holding(i).average << ',' << u.value << ',' << u.delta << ','
                       << u.gamma << ',' << u.vega << ',' << u.theta << ',' << u.rho << '\n';
            }
            realized += book.holding(i).realized;
            unrealized += book.unrealized(i, risk.unit(i).value * kTicksPerDollar);
            fees += static_cast<long double>(book.holding(i).fees);
        }
        const double pnl = session->equity() - static_cast<double>(cash) / kTicksPerDollar;
        if (std::abs(pnl - static_cast<double>((realized + unrealized - fees) / kTicksPerDollar)) >
            1e-6) {
            throw std::logic_error("P&L reconciliation failed");
        }
        trace << ++seq << ',' << time << ',' << command << ',' << status << ','
              << session->pending() << ',' << book.journal().size() << ',' << book.cash() << ','
              << session->equity() << ',' << realized / kTicksPerDollar << ','
              << unrealized / kTicksPerDollar << ',' << fees / kTicksPerDollar << ',' << e.gross
              << ',' << e.value << ',' << e.delta << ',' << e.gamma << ',' << e.theta << ','
              << e.vega << ',' << e.rho << ',' << e.stress() << ',' << session->halted() << ','
              << risk.repriced() << '\n';
    }
    if (!input.eof() || !seq) throw std::invalid_argument("incomplete session");
    output << (view == View::Summary ? std::move(trace).str() : std::move(detail).str());
}
}  // namespace fulcrum

namespace fulcrum {
std::string Session::hedge(std::size_t stock, std::size_t option, OrderId first_id) {
    const auto& a = assets_.at(stock);
    const auto& b = assets_.at(option);
    if (a.strike != 0 || b.strike <= 0 || a.factor != b.factor ||
        first_id == std::numeric_limits<OrderId>::max())
        return "invalid-hedge";
    const auto& current = risk_.by_factor(a.factor);
    const auto& greeks = risk_.unit(option);
    const double gamma = greeks.gamma * b.multiplier;
    if (!(gamma > 1e-9)) return "ill-conditioned";
    const double contracts = std::round(-current.gamma / gamma);
    const double shares =
        std::round(-(current.delta + contracts * greeks.delta * b.multiplier) / a.multiplier);
    auto propose = [&](std::size_t asset, OrderId id, double count) -> std::string {
        if (count == 0) return "flat";
        if (!(std::abs(count) <= policy_.order_cap)) return "size";
        const double tick = static_cast<double>(policy_.tick);
        const double px = std::round(risk_.unit(asset).value * kTicksPerDollar / tick) * tick;
        if (!(px > 0 && px < 0x1p63)) return "grid";
        return reserve(asset, {id, count > 0 ? Side::Buy : Side::Sell, static_cast<Price>(px),
                               static_cast<Qty>(std::abs(count))});
    };
    const std::string first = propose(option, first_id, contracts);
    if (first != "accepted" && first != "flat") return first;
    const auto second = propose(stock, first_id + 1, shares);
    if (second != "accepted" && second != "flat") {
        if (first == "accepted") cancel(first_id);
        return second;
    }
    return first + "/" + second;
}
}  // namespace fulcrum
