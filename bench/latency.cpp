#include <algorithm>
#include <chrono>
#include <iostream>
#include <vector>

#include "fulcrum/book.hpp"
#include "fulcrum/build_info.hpp"

namespace {
using namespace fulcrum;

template <class Op>
void measure(const char* name, Op op) {
    using Clock = std::chrono::steady_clock;
    constexpr unsigned samples = 100000;
    std::vector<double> times;
    times.reserve(samples);
    for (unsigned i = 0; i < 10000; ++i) op();
    for (unsigned i = 0; i < samples; ++i) {
        const auto start = Clock::now();
        op();
        const auto end = Clock::now();
        times.push_back(std::chrono::duration<double, std::nano>(end - start).count());
    }
    std::sort(times.begin(), times.end());
    std::cout << name << ',' << samples;
    for (unsigned p : {500U, 950U, 990U, 999U}) std::cout << ',' << times[samples * p / 1000 - 1];
    std::cout << ',' << times.back() << '\n';
}
}  // namespace

int main() {
    const auto info = build_info();
    std::cerr << info.system << ' ' << info.compiler_id << ' ' << info.compiler_version << ' '
              << info.build_type << ' ' << info.native_flag << '\n';
    std::cout << "workload,samples,p50_ns,p95_ns,p99_ns,p999_ns,max_ns\n";
    measure("clock_pair", [] {});
    Book book;
    for (OrderId i = 0; i < 4096; ++i) book.submit({i, Side::Buy, static_cast<Price>(i), 1});
    OrderId next = 4096;
    measure("add_cancel", [&]() {
        book.submit({next, Side::Buy, 2048, 1});
        book.cancel(next++);
    });
    measure("match_refill", [&]() {
        book.submit({next++, Side::Sell, 4095, 1});
        book.submit({next++, Side::Buy, 4095, 1});
    });
}
