#pragma once
#include <deque>
#include <iosfwd>
#include <map>
#include <string>
#include <unordered_set>

#include "fulcrum/book.hpp"
#include "fulcrum/portfolio.hpp"

namespace fulcrum {
struct Policy {
    Qty order_cap = 100, position_cap = 500;
    double gross = 500000, net = 300000, stress = 50000, loss = 10000;
    double price_deviation = .25;
    unsigned orders_per_second = 100;
    Price tick = 100, fee_per_unit = 0;
};

struct Commitment {
    std::size_t asset;
    Order order;
};

class Session {
public:
    Session(std::vector<Instrument> assets, std::vector<Factor> factors, Price cash, Policy limits);
    void clock(Timestamp t);
    void market(std::size_t id, Factor factor);
    std::string reserve(std::size_t asset, Order order);
    std::string hedge(std::size_t stock, std::size_t option, OrderId first_id);
    bool cancel(OrderId id);
    void stop();
    Execution flow(std::size_t asset, Order order);
    [[nodiscard]] const PortfolioRisk& risk() const { return risk_; }
    [[nodiscard]] std::size_t pending() const { return orders_.size(); }
    [[nodiscard]] bool halted() const { return halted_; }
    [[nodiscard]] double equity() const;

private:
    std::vector<Instrument> assets_;
    PortfolioRisk risk_;
    Price opening_;
    Policy policy_;
    std::deque<Book> books_;
    std::map<OrderId, Commitment> orders_;
    std::unordered_set<OrderId> seen_;
    std::deque<Timestamp> frequency_;
    Timestamp now_ = 0;
    bool halted_ = false;
    void monitor();
    std::string check(std::size_t asset, Order order) const;
};
enum class View { Summary, Positions, Trades };
void run_portfolio(std::istream& input, std::ostream& output, View view = View::Summary);
}  // namespace fulcrum
