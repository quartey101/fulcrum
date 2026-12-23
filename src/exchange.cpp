#include "fulcrum/exchange.hpp"

namespace fulcrum {
template <class Observer>
static Reply apply_request(Book& book, const Request& r, Observer observe) {
    Reply reply;
    auto record = [&](const Execution& execution) {
        observe(execution);
        for (const auto& fill : execution.fills) {
            reply.traded += fill.qty;
            reply.last = fill.price;
        }
    };
    try {
        switch (r.action) {
            case Action::Buy:
            case Action::Sell:
                record(book.submit(
                    {r.id, r.action == Action::Buy ? Side::Buy : Side::Sell, r.price, r.qty}));
                break;
            case Action::Cancel:
                if (r.qty || r.price)
                    reply.status = Status::Invalid;
                else if (!book.cancel(r.id))
                    reply.status = Status::Missing;
                break;
            case Action::Modify:
                record(book.modify(r.id, r.price, r.qty));
                break;
            default:
                reply.status = Status::Invalid;
        }
    } catch (const std::invalid_argument&) {
        reply.status = Status::Invalid;
    } catch (const std::out_of_range&) {
        reply.status = Status::Missing;
    } catch (const std::length_error&) {
        reply.status = Status::Capacity;
    }
    reply.remaining = book.remaining(r.id);
    reply.bid = book.best(Side::Buy);
    reply.ask = book.best(Side::Sell);
    return reply;
}

Reply match(Book& book, const Request& r) {
    return apply_request(book, r, [](const Execution&) {});
}

Reply trace_match(Book& book, const Request& r, Execution& execution) {
    execution = {};
    return apply_request(book, r, [&](const Execution& result) { execution = result; });
}
}  // namespace fulcrum
