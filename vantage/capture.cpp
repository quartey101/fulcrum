#include "capture.hpp"

#include <atomic>
#include <chrono>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <thread>
#include <unordered_map>

namespace fulcrum::vantage {
namespace {
using namespace std::chrono;
using Key = std::pair<Side, Price>;
using Depth = std::map<Key, std::uint64_t>;
constexpr std::size_t capacity = 1 << 16;
static_assert(std::atomic<std::size_t>::is_always_lock_free);

struct Event {
    Request request;
    Reply reply;
    std::int64_t time;
};

void levels(std::ostream& out, const Depth& depth) {
    out << '[';
    bool comma = false;
    for (auto [key, qty] : depth) {
        if (comma) out << ',';
        comma = true;
        out << '[' << (key.first == Side::Buy ? 1 : -1) << ',' << key.second << ',' << qty << ']';
    }
    out << ']';
}

struct Mirror {
    Book book;
    std::unordered_map<OrderId, Key> locations;
    Depth depth;
    std::uint64_t seq{};

    void init(std::ostream& out, std::size_t symbol, const std::vector<Order>& orders) {
        book.restore(orders);
        for (const auto& o : orders) {
            Key key{o.side, o.price};
            locations.emplace(o.id, key);
            depth[key] += o.peak ? o.visible : o.qty;
        }
        out << R"({"s":)" << symbol << R"(,"n":0,"snap":)";
        levels(out, depth);
        out << "}\n";
    }

    void record(std::ostream& out, const Event& e) {
        const auto& r = e.request;
        Execution result;
        auto reply = trace_match(book, r, result);
        if (reply != e.reply) throw std::logic_error("Vantage mirror diverged");
        Depth touched;
        auto prev = locations.find(r.id);
        int side = 0;
        if (r.action == Action::Buy || r.action == Action::Sell)
            side = r.action == Action::Buy ? 1 : -1;
        else if (prev != locations.end())
            side = prev->second.first == Side::Buy ? 1 : -1;
        if (reply.status == Status::Ok) {
            if (prev != locations.end()) touched[prev->second] = 0;
            for (const auto& f : result.fills) {
                touched[locations.at(f.maker)] = 0;
                if (!book.remaining(f.maker)) locations.erase(f.maker);
            }
            if (reply.remaining) {
                Key key{side == 1 ? Side::Buy : Side::Sell, r.price};
                locations[r.id] = key;
                touched[key] = 0;
            } else {
                locations.erase(r.id);
            }
            for (auto& [key, qty] : touched) {
                qty = book.depth(key.first, key.second);
                if (qty)
                    depth[key] = qty;
                else
                    depth.erase(key);
            }
        }
        out << R"({"s":)" << r.symbol << R"(,"n":)" << ++seq << R"(,"t":)" << e.time << R"(,"tag":)"
            << r.sequence << R"(,"a":)" << static_cast<unsigned>(r.action) << R"(,"id":")" << r.id
            << R"(","side":)" << side << R"(,"p":)";
        if (r.price == kNoPrice)
            out << "null";
        else
            out << r.price;
        out << R"(,"q":)" << r.qty << R"(,"status":)" << static_cast<unsigned>(reply.status)
            << R"(,"left":)" << reply.remaining << R"(,"expired":)" << result.expired
            << R"(,"fills":[)";
        bool comma = false;
        for (const auto& f : result.fills) {
            if (comma) out << ',';
            comma = true;
            out << R"([")" << f.maker << R"(",)" << f.price << ',' << f.qty << ']';
        }
        out << R"(],"d":)";
        levels(out, touched);
        if (seq % 64 == 0) {
            out << R"(,"snap":)";
            levels(out, depth);
        }
        out << "}\n";
    }
};
}  // namespace

struct Capture::State {
    struct Batch {
        std::int64_t time;
        std::size_t count;
    };
    // One metadata entry per possible batch start. Parallel arrays let the
    // dispatcher publish contiguous spans instead of interleaving each record.
    std::vector<Request> requests = std::vector<Request>(capacity);
    std::vector<Reply> replies = std::vector<Reply>(capacity);
    std::vector<Batch> batches = std::vector<Batch>(capacity);
    alignas(128) std::atomic<std::size_t> write{};
    alignas(128) std::atomic<std::size_t> read{};
    std::atomic<bool> closed{}, failed{};
    std::deque<Mirror> mirrors;
    std::ofstream stream;
    std::thread writer;

    State(const char* path, const ShardedExchange& engine, std::size_t symbols) : mirrors(symbols) {
        if (std::filesystem::exists(path))
            throw std::invalid_argument("Vantage needs a new recording path");
        stream.open(path);
        stream.exceptions(std::ios::badbit | std::ios::failbit);
        for (std::size_t i = 0; i < symbols; ++i) mirrors[i].init(stream, i, engine.snapshot(i));
        stream.flush();
        writer = std::thread([this] { drain(); });
    }
    ~State() {
        closed.store(true);
        writer.join();
    }

    void drain() noexcept {
        try {
            std::size_t cursor = 0;
            for (;;) {
                const bool end = closed.load() || failed.load();
                const auto stop = write.load(std::memory_order_acquire);
                if (cursor == stop) {
                    if (end) break;
                    std::this_thread::sleep_for(microseconds(500));
                    continue;
                }
                while (cursor != stop) {
                    const auto batch = batches[cursor % capacity];
                    const auto end_pos = cursor + batch.count;
                    for (; cursor < end_pos; ++cursor) {
                        auto i = cursor % capacity;
                        const auto& r = requests[i];
                        if (r.symbol < mirrors.size())
                            mirrors[r.symbol].record(stream, {r, replies[i], batch.time});
                    }
                    read.store(cursor, std::memory_order_release);
                }
                stream.flush();
            }
            if (failed.load()) {
                stream << "{\"error\":\"capture overflow\"}\n" << std::flush;
                std::cerr << "Vantage capture overflow. Recording ended.\n";
            }
        } catch (const std::exception& e) {
            failed.store(true);
            std::cerr << "Vantage stopped: " << e.what() << '\n';
        }
    }
};

Capture::Capture(const char* path, const ShardedExchange& engine, std::size_t symbols)
    : state(std::make_unique<State>(path, engine, symbols)) {}
Capture::~Capture() = default;

void Capture::publish(std::span<const Request> input, std::span<const Reply> output) noexcept {
    if (input.empty() || state->failed.load()) return;
    const auto pos = state->write.load(std::memory_order_relaxed);
    if (pos - state->read.load(std::memory_order_acquire) + input.size() > capacity) {
        state->failed.store(true);
        return;
    }
    const auto t = duration_cast<microseconds>(system_clock::now().time_since_epoch()).count();
    const auto i = pos % capacity;
    const auto first = std::min(capacity - i, input.size());
    state->batches[i] = {t, input.size()};
    std::copy_n(input.data(), first, state->requests.data() + i);
    std::copy_n(output.data(), first, state->replies.data() + i);
    if (first < input.size()) {
        std::copy_n(input.data() + first, input.size() - first, state->requests.data());
        std::copy_n(output.data() + first, input.size() - first, state->replies.data());
    }
    state->write.store(pos + input.size(), std::memory_order_release);
}
}  // namespace fulcrum::vantage
