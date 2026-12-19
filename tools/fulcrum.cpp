#include <charconv>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "fulcrum/itch.hpp"
#include "fulcrum/paths.hpp"
#include "fulcrum/replay.hpp"
#include "fulcrum/session.hpp"

namespace {
using namespace fulcrum;

constexpr auto usage =
    "Usage:\n"
    "  fulcrum replay TAPE.csv [call|put STRIKE DAYS RATE YIELD VOL]\n"
    "  fulcrum study TAPE.csv BAND|off|adaptive|cost|interval [FEE_TICKS DELAY_MS [call|put STRIKE "
    "DAYS RATE YIELD VOL]]\n"
    "  fulcrum itch-day SYMBOL < SESSION.bin\n"
    "  fulcrum itch|itch-legacy SESSION.bin SYMBOL\n"
    "  fulcrum price SPOT call|put STRIKE DAYS RATE YIELD VOL [PREMIUM]\n"
    "  fulcrum portfolio|positions|trades SESSION.txt\n"
    "  fulcrum grid < cases.txt  (spot right strike days rate yield vol)\n"
    "  fulcrum monte-carlo PATHS WORKERS STEPS SEED asian|european paired|plain\n"
    "Use dollars and decimal annual rates. Replay writes CSV to stdout.\n";

double decimal(const std::string& input) {
    std::size_t n = 0;
    const double value = std::stod(input, &n);
    if (n != input.size()) throw std::invalid_argument("invalid decimal: " + input);
    return value;
}

Option contract(char** args, double spot) {
    const std::string_view right = args[0];
    if (right != "call" && right != "put") throw std::invalid_argument("expected call or put");
    return {right == "call" ? Right::Call : Right::Put,
            spot,
            decimal(args[1]),
            decimal(args[2]) / 365,
            decimal(args[3]),
            decimal(args[4]),
            decimal(args[5])};
}

unsigned integer(std::string_view arg) {
    unsigned n{};
    const auto end = arg.data() + arg.size();
    const auto [p, ec] = std::from_chars(arg.data(), end, n);
    if (ec != std::errc{} || p != end) throw std::invalid_argument("invalid integer");
    return n;
}

void price(const Option& o, const char* premium) {
    const auto mark = bsm(o);
    const auto tree = binomial(o, 1000);
    const auto mc = monte_carlo(o, 100000, 42);
    const auto iv = implied_vol(o, premium ? decimal(premium) : mark.price);
    std::cout << std::fixed << std::setprecision(8) << "BSM " << mark.price << "\nDelta "
              << mark.delta << "\nGamma " << mark.gamma << "\nTheta " << mark.theta << "\nVega "
              << mark.vega << "\nRho " << mark.rho << "\nBinomial " << tree << "\nMonte Carlo "
              << mc.price << "\nStandard error " << mc.standard_error << "\nImplied volatility "
              << iv << '\n';
}
}  // namespace

int main(int argc, char** argv) {
    try {
        const std::string_view command = argc > 1 ? argv[1] : "";
        if ((command == "portfolio" || command == "positions" || command == "trades") &&
            argc == 3) {
            std::ifstream session(argv[2]);
            if (!session) throw std::invalid_argument("cannot open portfolio session");
            run_portfolio(session, std::cout,
                          command == "positions" ? View::Positions
                          : command == "trades"  ? View::Trades
                                                 : View::Summary);
        } else if (command == "grid" && argc == 2) {
            std::cout << std::setprecision(17)
                      << "price,delta,gamma,theta,vega,rho,tree,american\n";
            Option o{};
            std::string right;
            while (std::cin >> std::ws && !std::cin.eof()) {
                if (!(std::cin >> o.spot >> right >> o.strike >> o.years >> o.rate >> o.yield >>
                      o.volatility) ||
                    (right != "call" && right != "put")) {
                    throw std::invalid_argument("bad grid row");
                }
                o.right = right == "call" ? Right::Call : Right::Put;
                o.years /= 365;
                auto v = bsm(o);
                std::cout << v.price << ',' << v.delta << ',' << v.gamma << ',' << v.theta << ','
                          << v.vega << ',' << v.rho << ',' << binomial(o, 500) << ','
                          << binomial(o, 500, true) << '\n';
            }
        } else if (command == "monte-carlo" && argc == 8) {
            const std::string_view kind = argv[6], method = argv[7];
            if ((kind != "asian" && kind != "european") ||
                (method != "paired" && method != "plain"))
                throw std::invalid_argument("bad mode");
            PathConfig cfg{integer(argv[2]),   integer(argv[4]),
                           integer(argv[3]),   integer(argv[5]),
                           method == "paired", kind == "asian" ? Payoff::Asian : Payoff::European};
            const auto v = simulate({Right::Call, 100, 100, 1, 0.05, 0, 0.2}, cfg);
            std::cout << std::setprecision(17) << "price,se,lower,upper\n"
                      << v.price << ',' << v.standard_error << ','
                      << v.price - 1.96 * v.standard_error << ','
                      << v.price + 1.96 * v.standard_error << '\n';
        } else if (command == "itch-day" && argc == 3) {
            std::ios::sync_with_stdio(false);
            std::cin.tie(nullptr);
            const auto s = itch_day(std::cin, argv[2], std::cout);
            std::cerr << "{\"frames\":" << s.frames << ",\"bytes\":" << s.bytes
                      << ",\"events\":" << s.events << ",\"snapshots\":" << s.snapshots
                      << ",\"invalidations\":" << s.invalidations << ",\"OSQMEC_ns\":[";
            for (std::size_t i = 0; i < s.markers.size(); ++i)
                std::cerr << (i ? "," : "") << s.markers[i];
            std::cerr << "]}\n";
        } else if ((command == "itch" || command == "itch-legacy") && argc == 4) {
            std::ifstream feed(argv[2], std::ios::binary);
            if (!feed) throw std::runtime_error("cannot open ITCH file");
            const auto n = itch_quotes(feed, argv[3], std::cout, command == "itch");
            std::cerr << n << " stock snapshots\n";
        } else if ((command == "replay" && (argc == 3 || argc == 9)) ||
                   (command == "study" && (argc == 4 || argc == 6 || argc == 12))) {
            std::ifstream input(argv[2]);
            if (!input) throw std::runtime_error("cannot open input tape");
            Strategy config;
            if (command == "study") {
                const std::string_view band = argv[3];
                if (argc == 12) config.option = contract(argv + 6, 100);
                if (argc >= 6) {
                    config.share_fee = integer(argv[4]);
                    config.latency = static_cast<Timestamp>(integer(argv[5])) * 1000000;
                }
                if (band == "adaptive")
                    config.adaptive = true;
                else if (band == "cost")
                    config.cost_aware = true;
                else if (band == "interval")
                    config.interval = 300000000000ULL;
                else if (band == "off") {
                    config.hedge_enabled = false;
                } else {
                    const auto end = band.data() + band.size();
                    const auto [ptr, ec] = std::from_chars(band.data(), end, config.hedge_band);
                    if (ec != std::errc{} || ptr != end)
                        throw std::invalid_argument("invalid band");
                }
            }
            if (argc == 9) config.option = contract(argv + 3, 100);
            const auto result = backtest(read_tape(input), config, std::cout);
            std::cerr << std::fixed << std::setprecision(4) << "Option fills "
                      << result.option_fills << " | Hedge fills " << result.hedge_fills
                      << " | Rejected " << result.rejected << " | Contracts "
                      << result.position.contracts << " | Shares " << result.position.shares
                      << " | Delta " << result.delta << " | Marked P&L $" << result.pnl
                      << " | Hedge fill rate " << result.hedge_stats.volume_rate()
                      << " | Option fill rate " << result.option_stats.volume_rate()
                      << " | Hedge full-order rate " << result.hedge_stats.order_rate()
                      << " | Option full-order rate " << result.option_stats.order_rate()
                      << " | Hedge slippage $" << result.hedge_slippage.dollars() << " | $/share "
                      << std::setprecision(6)
                      << result.hedge_slippage.per_share(result.hedge_stats.filled) << " | bps "
                      << result.hedge_slippage.bps() << " | Option vs fair $"
                      << result.option_slippage << '\n';
        } else if (command == "price" && (argc == 9 || argc == 10)) {
            price(contract(argv + 3, decimal(argv[2])), argc == 10 ? argv[9] : nullptr);
        } else {
            std::cerr << usage;
            return command == "--help" ? 0 : 2;
        }
    } catch (const std::exception& err) {
        std::cerr << "fulcrum: " << err.what() << '\n';
        return 1;
    }
    return 0;
}
