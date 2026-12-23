// Time dispatcher work and publication separately from observer drain.
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>

#include "../vantage/capture.hpp"
using namespace fulcrum;

namespace {
using Clock = std::chrono::steady_clock;
constexpr unsigned batch = 1024, passes = 48;
std::vector<Request> workload() {
    std::vector<Request> tape;
    for (unsigned i = 0; i < batch; ++i) {
        const auto action =
            std::array{Action::Buy, Action::Modify, Action::Sell, Action::Cancel}[i / 256];
        const auto id = i % 256;
        auto price = static_cast<Price>(10000 + id);
        if (action == Action::Modify) ++price;
        if (action == Action::Sell) price = kNoPrice;
        if (action == Action::Cancel) price = 0;
        const Qty q = action == Action::Cancel ? 0U : action == Action::Sell ? 1U : 3U;
        tape.push_back({action, static_cast<std::uint16_t>(id % 4), i,
                        id + (action == Action::Sell ? batch : 0), price, q});
    }
    return tape;
}

void run(const std::string& path, int pair, bool on) {
    auto tape = workload();
    std::vector<Reply> replies(batch);
    ShardedExchange engine(4, 1, batch);
    std::optional<vantage::Capture> capture;
    if (on) capture.emplace(path.c_str(), engine, 4);
    auto start = Clock::now();
    for (unsigned pass = 0; pass < passes; ++pass) {
        engine.process(tape, replies);
        if (capture) capture->publish(tape, replies);
    }
    auto finish = Clock::now();
    capture.reset();
    auto drained = Clock::now();
    if (on) {
        std::ifstream file(path);
        std::size_t lines = 0;
        for (std::string line; std::getline(file, line);) {
            if (line.find("error") != std::string::npos) throw std::runtime_error(line);
            ++lines;
        }
        if (lines != 4 + batch * passes) throw std::runtime_error("truncated capture");
        std::filesystem::remove(path);
    }
    if (pair < 0) return;
    std::cout << pair << ',' << on << ',' << batch * passes << ','
              << std::chrono::duration_cast<std::chrono::nanoseconds>(finish - start).count() << ','
              << std::chrono::duration_cast<std::chrono::nanoseconds>(drained - start).count()
              << '\n';
}
}  // namespace
int main() {
    auto path = (std::filesystem::temp_directory_path() /
                 ("vantage-" + std::to_string(Clock::now().time_since_epoch().count()) + ".ndjson"))
                    .string();
    std::cout << "pair,capture,requests,dispatch_ns,including_drain_ns\n";
    for (int i = -1; i < 9; ++i) {
        run(path, i, i % 2 == 0);
        run(path, i, i % 2 != 0);
    }
}
