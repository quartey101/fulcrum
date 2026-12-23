# Fulcrum

A C++20 exchange simulator and options research engine. Replay customer orders
against a market maker, follow its stock hedges, and compare the resulting
inventory, trading costs and exposure. All activity stays local. There is no
broker connection or live order routing.

| Start here | What you can verify |
|---|---|
| [Vantage](docs/vantage.md) | Explore simulated or recorded depth in 3D, review fills and replay ITCH data |
| [Architecture](docs/architecture.md) | Trace one order from TCP through matching, journaling and acknowledgement |
| [Final measurements](docs/final-results.md) | Compare matching, parallel dispatch, TCP and durable commits |
| [Historical options](docs/historical-options.md) | Replay AAPL option prints and evaluate held-out hedge policies |
| [Recovery guide](docs/recovery.md) | Restart from a checkpoint and replay committed batches |
| [Market data and protocol](docs/scale.md) | Replay a full Nasdaq day and implement a binary client |

On an Apple M1, eight-symbol matching reached **78.21 million requests/s**
with four workers in a balanced in-process test. A single loopback insert
took **22.38 µs median** in memory and **252.58 µs** when committing each
request to disk. The [raw data](docs/measurements/final-build/) separates
these workloads. Dedicated bare-metal Linux measurements remain unverified.

## Run the experiment

Use CMake 3.25+, Ninja and a C++20 compiler. The POSIX exchange links SQLite 3
and zlib. On Debian or Ubuntu install libsqlite3-dev and zlib1g-dev.
macOS supplies both with the developer SDK.
The research report uses Python
3.9+ with only the standard library. On a fresh checkout the full test build
fetches pinned versions of GoogleTest and Google Benchmark. Node 18+ enables
the optional report logic test.

```sh
cmake --workflow --preset release
python3 tools/research.py --evidence examples/evidence
```

Open **out/research/Fulcrum.html** in a browser. The file is self-contained.
Select a hedge band, change the chart metric, inspect individual events and
export filtered ledger rows. The report compares four policies on the same
customer orders and stock updates. It also runs 24 additional paired sessions.

For an offline build without test or benchmark dependencies, use the following.

```sh
cmake -S . -B build/offline -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DFULCRUM_BUILD_TESTS=OFF -DFULCRUM_BUILD_BENCHMARKS=OFF
cmake --build build/offline
python3 tools/research.py --build build/offline
```

## Vantage market microstructure workspace

Select **Vantage** in the trading desk or open **out/research/Vantage.html**
directly in a WebGL 2 browser. The included three-instrument session uses
simulated orders matched by the C++ exchange. For a running local exchange,
use `python3 vantage/serve.py --open` and select **Connect live**.
The [guide](docs/vantage.md) covers original ITCH files, recording your own
sessions, Blender and [performance](docs/vantage.md#measurements).

![Vantage in Blender](vantage/renders/perspective.png)

## Full research workspace

The quick start above uses a checked-in snapshot of the extended study for
the six research views. Vantage has its own order recording. It contains summary statistics and model outputs, with no raw
historical feeds. The replay and four hedge policies are recomputed locally.
Omit `--evidence` to produce the basic report.

The basic report contains the dashboard, event ledger and methodology.
For portfolio risk, pricing models and six hedge regimes, build the release
preset and run the extended experiments. The reference environment uses Python
3.12. Run from the repository root.

```sh
python3.12 -m venv .venv
.venv/bin/python -m pip install -r experiments/requirements.txt
.venv/bin/python experiments/run.py
```

This uses synthetic factor shocks by default. To reproduce the historical
risk panel, pass the two unmodified June 21, 2012 level-one AAPL and MSFT
[LOBSTER sample archives](https://php.lobsterdata.com/info/DataSamples.php)
in that order. The other experiments remain synthetic.

```sh
.venv/bin/python experiments/run.py --archives /path/to/AAPL.zip /path/to/MSFT.zip
python3 tools/research.py --evidence out/evidence
node tests/report_test.cjs out/research/Fulcrum.html
```

The second command regenerates only the report and base replay after changes
to the interface. The single HTML file embeds its data and DM Sans under the
[Open Font License](tools/assets/OFL.txt). See the [results and module guide](docs/results.md)
for evidence, assumptions and limits.

## Explore the replay

- Pick a hedge band, then choose a second band from the blue menu on the
  performance chart. The gap is the selected policy minus the reference at
  the same event. Spot is identical across policies.
- Choose **Largest gap** to find the first event with the largest absolute
  difference for the current metric. The download icon beside it saves every
  matched event with both values, the difference and the original time and
  sequence keys. The orange summary compares against a fixed baseline.
- Below the policy table, jump straight to the selected policy's largest
  drawdown, stress loss or absolute delta.
- Use the top download button for the current view. Ledger exports include
  all filtered pages. **View CSV** lets you inspect or copy the file contents
  even when automatic downloads are disabled.

## What to look for

In the default synthetic session, moving from a zero-share band to a 10-share
band reduced hedge fills from 189 to 50. Event-weighted root-mean-square net
delta rose from 0.30 to 2.19 share equivalents. The ledger shows exactly when
the strategy accepted exposure to avoid a trade. The sample has open inventory
at the end, so its P&L includes unrealized changes. These simulations do not
establish expected returns.

| Component | Implementation |
|---|---|
| Matching | Price-time priority, partial fills, resting-price execution, cancel, replace, market and immediate-or-cancel orders |
| Replay | Single-threaded event ordering, separate books, finite liquidity, integer cash, fill rates and decision-price slippage |
| Pricing | European Black–Scholes–Merton with five Greeks, implied volatility, European and American trees, seeded Monte Carlo |
| Market making | Two-sided quotes rounded outward, full-contract multipliers, whole-share delta hedges |
| Market data | Framed ITCH decoder, normalized events and preallocated displayed depth for one symbol |
| Performance | Fixed order pool, intrusive FIFO queues, compressed price trie and inline fills |
| Risk | Order, price, position and notional limits, six stress scenarios, drawdown stop |
| Research | Paired hedge experiments, learned price and delta surrogate, offline interactive report |

## Command line

Run these from the repository root after the release build.

```sh
# Spot, right, strike, calendar days, rate, yield, volatility, optional premium
./build/release/fulcrum price 100 call 100 365 0.05 0 0.20 10.45
./build/release/fulcrum_validate

# The short example finishes flat with $15.38 simulated cash P&L.
./build/release/fulcrum replay examples/session.csv > build/ledger.csv
./build/release/fulcrum replay examples/session.csv put 100 30 0.04 0 0.2
./build/release/fulcrum study examples/session.csv 10

# Multi-instrument portfolio, per-asset marks and fills
./build/release/fulcrum portfolio examples/portfolio.txt
./build/release/fulcrum positions examples/portfolio.txt
./build/release/fulcrum trades examples/portfolio.txt
./build/release/fulcrum portfolio examples/hedge.txt

# Decode the demo binary generated by research.py or supply a session and symbol.
./build/release/fulcrum itch out/research/sample.bin DEMO > build/quotes.csv
python3 tools/research.py --tape examples/session.csv --out out/short
```

The report uses the default contract and accepts a custom tape. The CLI
`replay` command also accepts a custom contract. Use `study` with an integer
band or `off` for the default contract. To override the contract supply
fee ticks and delay in milliseconds, followed by the contract parameters
as shown in the [AAPL example](docs/historical-options.md). CSV goes to stdout and a short summary
goes to stderr. Invalid input returns a nonzero exit status.

## Verification

```sh
cmake --workflow --preset debug-asan
cmake --workflow --preset tsan
cmake --workflow --preset release
./build/release/tests/fulcrum_allocations
python3 -B tests/reference_check.py build/release/fulcrum
./build/release/bench/fulcrum_bench --benchmark_min_time=0.15s --benchmark_repetitions=5 --benchmark_report_aggregates_only=true
./build/release/bench/fulcrum_architecture
./build/release/bench/fulcrum_reprice
./build/release/bench/fulcrum_latency
./build/release/bench/fulcrum_order_latency
# From a git checkout with the pre-optimization revision available
python3 bench/compare_orders.py > orders.csv
```

For the six-view report and dashboard checks run the following after building.

```sh
python3 tools/research.py --evidence examples/evidence
node tests/report_test.cjs out/research/Fulcrum.html
```

The [first order benchmark](docs/order-latency.md) compares the same two-sided
workload before and after the Book optimization. On an Apple M1, median
time per order in 128-call batches fell 82% for passive inserts at existing
prices, 29% for cancellations and 83% for passive reprices. Same-price
reductions took 4% longer. The report separates individual latency from
batch averages and includes all eight pairs of runs.

The [independent Python model](docs/reference-backtest.md) reconstructs the
entire replay ledger directly from the tape. The [measurement record](docs/measurements.md)
gives machine details, commands, old and new timings and the allocation scope.
See [D14 and D15](docs/decisions.md) for capacities and behavior on exhaustion.

Tests include a 30,000-operation comparison with an independent matching
oracle, byte-identical replay of reordered input, finite-difference Greeks,
cross-model checks, corrupt ITCH messages, inventory reconciliation, risk
limits, held-out prediction errors and report logic.

See [experiment and data guide](docs/research.md) for units, assumptions,
file formats and benchmark methodology. See [design decisions](docs/decisions.md)
for engineering trade-offs.

### Browser download tests

After the quick start, run these optional tests in a Python virtual environment.
Each engine opens the standalone report offline, saves each export to a
temporary directory and checks headers, order, filenames and individual fields
against the source CSVs. For an extended study generated locally, replace
`examples/evidence` with the same directory passed to `tools/research.py`.

```sh
python3 -m pip install playwright==1.56.0
python3 -m playwright install --only-shell chromium webkit
python3 tests/download_test.py --evidence examples/evidence
python3 tests/download_test.py --browser webkit --evidence examples/evidence
```
