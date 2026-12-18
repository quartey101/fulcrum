#pragma once
#include <algorithm>

#include "fulcrum/itch.hpp"
namespace fulcrum::control {
struct Frame {
    std::array<unsigned char, 38> data{};
    std::size_t size{};
};
inline auto feed() {
    std::vector<Frame> frames;
    for (unsigned round = 0; round < 64; ++round) {
        for (bool add : {true, false}) {
            for (unsigned i = 0; i < 1024; ++i) {
                Frame f{};
                auto put = [&](unsigned k, std::uint64_t x, unsigned len) {
                    while (len) {
                        --len;
                        f.data[k + len] = static_cast<unsigned char>(x);
                        x >>= 8;
                    }
                };
                f.size = add ? 38 : 21;
                put(0, f.size - 2, 2);
                f.data[2] = add ? 'A' : 'D';
                put(3, 7, 2);
                put(7, frames.size(), 6);
                put(13, round * 1024 + i, 8);
                if (add) {
                    f.data[21] = i % 2 ? 'B' : 'S';
                    put(22, 100, 4);
                    std::copy_n("DEMO    ", 8, f.data.begin() + 26);
                    put(34, i % 2 ? 99999 - (i / 2) % 64 : 100001 + (i / 2) % 64, 4);
                }
                frames.push_back(f);
            }
        }
    }
    return frames;
}
template <class Book>
std::uint64_t process(Book& book, std::span<const Frame> frames) {
    ItchDecoder decoder("DEMO");
    ItchEvent e;
    Top top;
    SeqNum seq = 0;
    std::uint64_t sum = 0;
    for (const auto& f : frames) {
        if (decoder.decode({f.data.data(), f.size}, ++seq, e) != Decode::Ok)
            throw std::logic_error("bad fixture");
        book.apply(e);
        if (book.snapshot(top)) sum += top.ask_qty + top.bid_qty;
    }
    return sum;
}
}  // namespace fulcrum::control
