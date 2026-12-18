#include <cstdlib>
#include <iostream>
#include <new>

#include "../bench/depth_feed.hpp"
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
int main() {
    auto frames = control::feed();
    auto [before, a] = measure<control::Depth>(frames);
    auto [after, b] = measure<Depth>(frames);
    std::cout << "ITCH frames=" << frames.size() - 2048 << " old=" << before << " new=" << after
              << '\n';
    if (!before || after || !a || a != b) return 1;
}
