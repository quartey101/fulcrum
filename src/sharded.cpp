#include "fulcrum/sharded.hpp"

#include <condition_variable>
#include <deque>
#include <exception>
#include <mutex>
#include <thread>

namespace fulcrum {
struct ShardedExchange::State {
    std::deque<Book> books;
    std::vector<std::vector<std::size_t>> routes;
    const std::size_t limit;
    std::mutex mutex;
    std::condition_variable ready, done;
    std::size_t epoch{}, pending{};
    bool stop{};
    std::exception_ptr error;
    std::span<const Request> requests;
    std::span<Reply> replies;
    std::vector<std::thread> threads;

    State(std::size_t symbols, std::size_t n, std::size_t capacity)
        : books(symbols), routes(n), limit(capacity) {
        for (auto& route : routes) route.reserve(limit);
        if (n == 1) return;
        threads.reserve(n);
        try {
            for (std::size_t i = 0; i < n; ++i) threads.emplace_back([this, i] { worker(i); });
        } catch (...) {
            shutdown();
            throw;
        }
    }
    void shutdown() {
        {
            std::lock_guard lock(mutex);
            stop = true;
        }
        ready.notify_all();
        for (auto& t : threads) t.join();
    }
    ~State() { shutdown(); }
    void worker(std::size_t index) {
        std::size_t seen = 0;
        std::unique_lock lock(mutex);
        for (;;) {
            ready.wait(lock, [&] { return stop || seen != epoch; });
            if (stop) return;
            seen = epoch;
            lock.unlock();
            std::exception_ptr failure;
            try {
                for (auto pos : routes[index]) {
                    const auto& r = requests[pos];
                    replies[pos] = match(books[r.symbol], r);
                }
            } catch (...) {
                failure = std::current_exception();
            }
            lock.lock();
            if (failure) error = failure;
            if (!--pending) done.notify_one();
        }
    }
    void dispatch(std::span<const Request> input, std::span<Reply> output) {
        if (input.size() > limit || output.size() != input.size())
            throw std::invalid_argument("invalid exchange batch size");
        if (input.empty()) return;
        if (routes.size() == 1) {
            for (std::size_t i = 0; i < input.size(); ++i) {
                const auto& r = input[i];
                output[i] = r.symbol < books.size() ? match(books[r.symbol], r)
                                                    : Reply{Status::UnknownSymbol};
            }
            return;
        }
        for (auto& route : routes) route.clear();
        for (std::size_t i = 0; i < input.size(); ++i) {
            auto symbol = input[i].symbol;
            if (symbol >= books.size())
                output[i] = {Status::UnknownSymbol};
            else
                routes[symbol % routes.size()].push_back(i);
        }
        std::unique_lock lock(mutex);
        requests = input;
        replies = output;
        pending = routes.size();
        error = nullptr;
        ++epoch;
        ready.notify_all();
        done.wait(lock, [&] { return pending == 0; });
        if (error) std::rethrow_exception(error);
    }
};

ShardedExchange::ShardedExchange(std::size_t symbols, std::size_t workers, std::size_t max_batch) {
    if (!workers || workers > symbols || symbols > 65536 || !max_batch)
        throw std::invalid_argument("invalid exchange size");
    state = std::make_unique<State>(symbols, workers, max_batch);
}
ShardedExchange::~ShardedExchange() = default;
std::vector<Order> ShardedExchange::snapshot(std::size_t symbol) const {
    return state->books.at(symbol).snapshot();
}
void ShardedExchange::restore(std::size_t symbol, std::span<const Order> orders) {
    state->books.at(symbol).restore(orders);
}
void ShardedExchange::process(std::span<const Request> input, std::span<Reply> output) {
    state->dispatch(input, output);
}
}  // namespace fulcrum
