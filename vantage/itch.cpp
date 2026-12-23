// Reconstruct *observed* depth with Fulcrum's ITCH pipeline, without re-matching.
#include "fulcrum/itch.hpp"

#include <array>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>

namespace {
using namespace fulcrum;
using Levels = std::map<std::pair<int, Price>, std::uint64_t>;

void emit(const Levels& values) {
    std::cout << '[';
    bool comma = false;
    for (const auto& [key, q] : values) {
        if (comma) std::cout << ',';
        comma = true;
        std::cout << '[' << key.first << ',' << key.second << ',' << q << ']';
    }
    std::cout << ']';
}

void convert(std::istream& input, std::string_view ticker, std::uint64_t max_events) {
    ItchDecoder decoder(ticker);
    Depth book;
    Levels levels;
    std::array<unsigned char, 65537> bytes{};
    std::uint64_t n = 0;
    std::cout << "{\"s\":0,\"n\":0,\"snap\":[],\"itch\":true}\n";
    for (SeqNum seq = 1; n < max_events; ++seq) {
        auto* ptr = reinterpret_cast<char*>(bytes.data());
        if (!input.read(ptr, 2)) {
            if (input.eof() && !input.gcount()) break;
            throw std::runtime_error("short frame length");
        }
        const auto len = static_cast<std::size_t>(bytes[0]) * 256 + bytes[1];
        if (!len || !input.read(ptr + 2, static_cast<std::streamsize>(len)))
            throw std::runtime_error("short ITCH frame");
        ItchEvent e{};
        auto decoded = decoder.decode({bytes.data(), len + 2}, seq, e);
        if (decoded == Decode::Skipped) continue;
        if (decoded == Decode::Malformed) throw std::runtime_error("bad ITCH frame");
        const bool add = e.type == ItchType::Add, replace = e.type == ItchType::Replace;
        const bool trade = e.type == ItchType::Execute;
        auto* prev = book.reference(e.id);
        if (!add && !prev) throw std::runtime_error("missing order");
        const bool buy = add ? e.side == Side::Buy : prev->buy;
        const int side = buy ? 1 : -1;
        const Price old = add ? e.price : prev->price;
        const Price price = e.price ? e.price : old;
        const Qty qty = e.type == ItchType::Delete ? prev->size : e.qty;
        book.apply(e);
        Levels touched;
        auto update = [&](Price p) {
            auto q = book.volume(buy, p);
            touched[{side, p}] = q;
            if (q)
                levels[{side, p}] = q;
            else
                levels.erase({side, p});
        };
        update(old);
        if (replace) update(price);
        auto* rest = book.reference(replace ? e.new_id : e.id);
        const int action = trade ? 5 : replace ? 4 : add ? (buy ? 1 : 2) : 3;
        std::cout << R"({"s":0,"n":)" << ++n << R"(,"t":)" << e.time / 1000 << R"(,"tag":)" << seq
                  << R"(,"a":)" << action << R"(,"id":")" << e.id << R"(","p":)" << price
                  << R"(,"side":)" << (trade ? -side : side) << R"(,"q":)" << qty << R"(,"left":)"
                  << (rest ? rest->size : 0) << R"(,"status":0,"expired":0,"fills":[)";
        if (trade) std::cout << R"([")" << e.id << R"(",)" << price << ',' << qty << ']';
        std::cout << R"(],"d":)";
        emit(touched);
        if (replace) std::cout << R"(,"replacement":")" << e.new_id << '"';
        if (n % 64 == 0) {
            std::cout << R"(,"snap":)";
            emit(levels);
        }
        std::cout << "}\n";
    }
    if (!n) throw std::runtime_error("no matching events");
}
}  // namespace

int main(int argc, char** argv) {
    try {
        if (argc < 3 || argc > 4)
            throw std::invalid_argument("fulcrum_vantage_itch FILE SYMBOL [events]");
        std::ifstream in(argv[1], std::ios::binary);
        if (!in) throw std::runtime_error("cannot open ITCH file");
        convert(in, argv[2], argc == 4 ? std::stoull(argv[3]) : UINT64_MAX);
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
