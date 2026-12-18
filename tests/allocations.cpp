#include <cstdlib>
#include <iostream>
#include <new>
#include <random>
#include <string_view>

#include "../bench/depth_feed.hpp"
#include "../bench/map_book.hpp"
#include "../bench/map_depth.hpp"
namespace {
std::size_t allocations;
void* allocate(std::size_t n, std::size_t alignment = 0) {
    ++allocations;
    void* p = nullptr;
    if (alignment) {
        if (posix_memalign(&p, alignment, n ? n : 1)) throw std::bad_alloc();
    } else
        p = std::malloc(n ? n : 1);
    if (!p) throw std::bad_alloc();
    return p;
}
}  // namespace
void* operator new(std::size_t n) {
    return allocate(n);
}
void* operator new[](std::size_t n) {
    return allocate(n);
}
void* operator new(std::size_t n, std::align_val_t a) {
    return allocate(n, static_cast<std::size_t>(a));
}
void* operator new[](std::size_t n, std::align_val_t a) {
    return allocate(n, static_cast<std::size_t>(a));
}
void operator delete(void* p) noexcept {
    std::free(p);
}
void operator delete[](void* p) noexcept {
    std::free(p);
}
void operator delete(void* p, std::size_t) noexcept {
    std::free(p);
}
void operator delete[](void* p, std::size_t) noexcept {
    std::free(p);
}
void operator delete(void* p, std::align_val_t) noexcept {
    std::free(p);
}
void operator delete[](void* p, std::align_val_t) noexcept {
    std::free(p);
}
void operator delete(void* p, std::size_t, std::align_val_t) noexcept {
    std::free(p);
}
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept {
    std::free(p);
}

using namespace fulcrum;
template <class D>
std::pair<std::size_t, std::uint64_t> measure(std::span<const control::Frame> frames) {
    D depth;
    control::process(depth, frames.first(2048));
    allocations = 0;
    auto sum = control::process(depth, frames.subspan(2048));
    return {allocations, sum};
}
template <class B>
auto mix() {
    B book;
    std::mt19937 rng(912);
    auto step = [&] {
        const OrderId id = rng() % 1024;
        const Price price = static_cast<Price>(rng() % 32);
        const Qty qty = static_cast<Qty>(rng() % 25 + 1);
        if (book.remaining(id)) {
            if (rng() % 2) return static_cast<std::size_t>(book.cancel(id));
            return book.modify(id, price, qty).fills.size();
        }
        return book.submit({id, rng() % 2 ? Side::Buy : Side::Sell, price, qty}).fills.size();
    };
    for (int i = 0; i < 10000; ++i) step();
    allocations = 0;
    std::size_t checksum = 0;
    for (int i = 0; i < 200000; ++i) checksum += step();
    return std::pair{allocations, checksum};
}
int main(int argc, char** argv) {
    const std::string_view control_mode = argc == 2 ? argv[1] : "";
    auto frames = control::feed();
    auto [before, a] = measure<control::Depth>(frames);
    auto [after, b] =
        control_mode == "--old-depth" ? measure<control::Depth>(frames) : measure<Depth>(frames);
    std::cout << "ITCH frames=" << frames.size() - 2048 << " old=" << before << " new=" << after
              << '\n';
    if (!before || after || !a || a != b) return 1;
    auto [old_count, x] = mix<control::Book>();
    auto [new_count, y] = control_mode == "--old-book" ? mix<control::Book>() : mix<Book>();
    std::cout << "Book operations=200000 old=" << old_count << " new=" << new_count << '\n';
    if (!old_count || new_count || !x || x != y) return 1;
}
