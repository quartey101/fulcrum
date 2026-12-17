#include <array>
#include <atomic>
#include <chrono>
#include <iostream>
#include <list>
#include <memory_resource>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

#include "fulcrum/book.hpp"

namespace {
using namespace fulcrum;
constexpr std::size_t capacity = 1024;
constexpr unsigned count = 100000;
struct MutexQueue {
    std::array<OrderId, capacity> ring{};
    std::size_t read{}, write{};
    std::mutex mutex;
    bool push(OrderId id) {
        std::lock_guard guard(mutex);
        if (write - read == capacity) return false;
        ring[write++ % capacity] = id;
        return true;
    }
    bool pop(OrderId& id) {
        std::lock_guard guard(mutex);
        if (write == read) return false;
        id = ring[read++ % capacity];
        return true;
    }
};

struct SingleProducerQueue {
    std::array<OrderId, capacity> ring{};
    alignas(128) std::atomic<std::size_t> read{0};
    alignas(128) std::atomic<std::size_t> write{0};
    bool push(OrderId id) {
        auto w = write.load(std::memory_order_relaxed);
        if (w - read.load(std::memory_order_acquire) == capacity) return false;
        ring[w % capacity] = id;
        write.store(w + 1, std::memory_order_release);
        return true;
    }
    bool pop(OrderId& id) {
        auto r = read.load(std::memory_order_relaxed);
        if (r == write.load(std::memory_order_acquire)) return false;
        id = ring[r % capacity];
        read.store(r + 1, std::memory_order_release);
        return true;
    }
};

template <class Queue>
std::uint64_t transfer() {
    Queue q;
    std::jthread producer([&] {
        for (OrderId i = 1; i <= count; ++i)
            while (!q.push(i)) std::this_thread::yield();
    });
    std::uint64_t sum = 0;
    for (OrderId i = 1; i <= count; ++i) {
        OrderId x{};
        while (!q.pop(x)) std::this_thread::yield();
        if (x != i) throw std::logic_error("wrong FIFO sequence");
        sum += x;
    }
    return sum;
}

std::uint64_t allocation(bool pool) {
    std::pmr::unsynchronized_pool_resource resource;
    std::pmr::list<Order> fifo(pool ? &resource : std::pmr::get_default_resource());
    std::uint64_t sum = 0;
    for (OrderId i = 1; i <= count; ++i) {
        fifo.push_back({i, Side::Buy, 10000, 1});
        if (fifo.size() >= capacity) {
            sum += fifo.front().id;
            fifo.pop_front();
        }
    }
    for (auto order : fifo) sum += order.id;
    return sum;
}

std::uint64_t instruments(bool parallel) {
    std::array<std::uint64_t, 4> sums{};
    auto run = [&](std::size_t index) {
        Book book;
        std::uint64_t total = 0;
        for (OrderId i = index + 1; i <= count; i += 4) {
            book.submit({i, Side::Buy, 10000, 1});
            const auto exec = book.submit({count + i, Side::Sell, 10000, 1});
            total += exec.fills.at(0).maker;
        }
        sums[index] = total;
    };
    {
        std::vector<std::jthread> threads;
        for (std::size_t i = 0; i < sums.size(); ++i) {
            if (parallel)
                threads.emplace_back(run, i);
            else
                run(i);
        }
    }
    return sums[0] + sums[1] + sums[2] + sums[3];
}

template <class Fn>
void measure(const char* name, unsigned rep, Fn fn) {
    const auto start = std::chrono::steady_clock::now();
    auto sum = fn();
    const auto end = std::chrono::steady_clock::now();
    if (sum != std::uint64_t{count} * (count + 1) / 2) throw std::logic_error("lost event");
    if (rep)
        std::cout << name << ',' << rep << ',' << count << ',' << sum << ','
                  << std::chrono::duration<double>(end - start).count() << '\n';
}
}  // namespace

int main() {
    std::cout << "case,repetition,operations,checksum,seconds\n";
    for (unsigned i = 0; i <= 5; ++i) {
        for (unsigned pass = 0; pass < 2; ++pass) {
            const bool alt = (i + pass) % 2 != 0;
            if (alt)
                measure("spsc", i, transfer<SingleProducerQueue>);
            else
                measure("mutex", i, transfer<MutexQueue>);
            measure(alt ? "pool" : "heap", i, [=] { return allocation(alt); });
            measure(alt ? "four_writers" : "serial", i, [=] { return instruments(alt); });
        }
    }
}
