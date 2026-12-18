#pragma once
#include <list>
#include <string>
#include <unordered_set>

#include "fulcrum/book.hpp"

namespace fulcrum {
struct Report {
    SeqNum seq;
    OrderId id;
    std::string status;
    Qty remaining;
    std::optional<Fill> trade;
};

// Session IDs never repeat. A stop triggers on a trade, after its parent command completes.
class Venue {
public:
    explicit Venue(Price tick = 1, Qty cap = 1'000'000);
    void enter(Order order, Duration tif = Duration::Rest, Price stop = kNoPrice);
    void cancel(OrderId id);
    void replace(OrderId id, Price price, Qty qty);
    [[nodiscard]] const Book& book() const { return book_; }
    [[nodiscard]] const auto& reports() const { return reports_; }

private:
    struct Pending {
        Order order;
        Duration tif;
        Price stop;
    };
    Price tick_;
    Qty cap_;
    Book book_;
    std::unordered_set<OrderId> seen_;
    std::list<Pending> pending_;
    std::vector<Report> reports_;
    void record(OrderId id, const std::string& state, Qty left, std::optional<Fill> fill = {});
    void dispatch(OrderId id, Execution execution);
};
}  // namespace fulcrum
