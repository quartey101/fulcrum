// Deterministic working set for Linux perf and Cachegrind. No timers in the loop.
#include <iostream>
#if defined(__linux__) && defined(__x86_64__)
#include <x86intrin.h>
// Reference-clock ticks. This counter does not follow core frequency.
static auto timestamp() {
    _mm_lfence();
    const auto t = __rdtsc();
    _mm_lfence();
    return t;
}
#endif

#include "fulcrum/book.hpp"

int main() {
    using namespace fulcrum;
    Book b;
    for (OrderId i = 0; i < 4096; ++i) b.submit({i, Side::Buy, 10000 + static_cast<Price>(i), 1});
    std::uint64_t sum = 0;
    constexpr unsigned rounds = 250000;
#if defined(__linux__) && defined(__x86_64__)
    const auto start = timestamp();
#endif
    for (OrderId i = 1; i <= rounds; ++i) {
        const auto id = i + 4096;
        const auto px = 10000 + static_cast<Price>((i * 977) % 4096);
        b.submit({id, Side::Buy, px, 2});
        b.modify(id, px == 14095 ? 10000 : px + 1, 3);
        sum += b.remaining(id);
        if (!b.cancel(id)) return 1;
    }
#if defined(__linux__) && defined(__x86_64__)
    const auto ticks = timestamp() - start;
    std::cout << "reference_ticks=" << ticks << " ticks_per_iteration="
              << static_cast<double>(ticks) / rounds << '\n';
#endif
    std::cout << "iterations=" << rounds << " checksum=" << sum << '\n';
    return sum == rounds * 3 && b.snapshot().size() == 4096 ? 0 : 1;
}
