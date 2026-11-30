# Fulcrum

**High-performance quantitative trading & risk engine, written in C++20.**

> Status: **Building.** Phase 0 (foundation) in progress. Nothing below the
> roadmap's current phase is implemented yet.

Fulcrum is a research and simulation platform, not a system for trading real money.

## Roadmap

| Phase | Scope | Status |
|---|---|---|
| 0 | Foundation: CMake presets, sanitizers, CI, core types | In progress |
| 1 | Limit order book + matching engine, differential-tested against a reference book | Not started |
| 2 | Deterministic event-driven backtester + simulated exchange | Not started |
| 3 | Options pricing engine (BSM, Greeks, implied vol, binomial, Monte Carlo) | Not started |
| 4 | Options market maker with delta hedging through pre-trade risk | Not started |

Later phases (ITCH market data, performance engineering, risk depth, hedging
research, ML surrogates, dashboard) begin after Phase 4.

## Build

Requires CMake >= 3.25, Ninja, and a C++20 compiler (Clang >= 15, GCC >= 12, or Apple Clang >= 15).

```sh
cmake --workflow --preset debug-asan   # Debug + ASan + UBSan: configure, build, test
cmake --workflow --preset tsan         # ThreadSanitizer
cmake --workflow --preset release      # -O3 + native CPU tuning
./build/release/bench/fulcrum_bench    # benchmarks
```

Design decisions and their trade-offs: [`docs/decisions.md`](docs/decisions.md).
