# Replaying, measuring and testing Fulcrum

Build with `cmake --workflow --preset release` from the repository root.
[Recorded results](scale-results.md) include local tests, Linux profiling and
a separate walk-forward study. None of the commands place live orders.

## 1. Full-day Nasdaq replay

Download a compressed day from the [Nasdaq sample archive](https://emi.nasdaq.com/ITCH/Nasdaq%20ITCH/).
Allow space for the compressed source and a one-symbol CSV. Only the
summary belongs in version control. For the December 30, 2019 run use

```sh
mkdir -p data out
curl --fail --location --continue-at - -o data/session.gz \
  'https://emi.nasdaq.com/ITCH/Nasdaq%20ITCH/12302019.NASDAQ_ITCH50.gz'
python3 tools/itch_day.py data/session.gz AAPL out/AAPL.csv > out/day.json
```

The wrapper also reads uncompressed binary files and accepts an expected
input digest via `--sha256`. A gzip error, malformed order frame, absent
symbol, missing boundary or invalid reference prevents publication of the
temporary CSV. The timer includes decompression, scanning, selected-symbol
depth and CSV writes. Both SHA-256 passes run outside it.

The C++ command `build/release/fulcrum itch-day AAPL` consumes binary stdin
and writes CSV to stdout and JSON to stderr. It checks the ordered O, S, Q,
M, E, C system events from the [ITCH 5.0 specification](https://www.nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/NQTVITCHSpecification_5.0.pdf).
It processes premarket and after-hours orders too. Counts distinguish all
framed messages, selected A/F/E/C/X/D/U events, usable top changes and
invalidations. Other types are skipped. Boundary validation cannot prove
that every intervening frame is present. The output contains displayed
stock liquidity. Customer option orders must be provided separately.

## 2. Linux profiling and latency

```sh
bash bench/profile_linux.sh build/release out/profile
python3 bench/compare_orders.py > out/orders.csv 2> out/orders.txt
```

Run the first command on Linux with taskset, perf, Python and Valgrind.
It pins both executables to the first CPU in the process affinity mask.
Five native runs also measure fenced x86 timestamp-counter ticks around
the loop on Linux x86-64. These ticks track reference time, and can differ
from core cycles as CPU frequency changes. The profiling loop uses 4,096 levels and 250,000 insert, modify, remaining
and cancel iterations. The expected quantity checksum is 750,000. The
whole-process perf measurement includes setup. It requests five repetitions
of user-space cycles, instructions, cache references, cache misses, branches
and branch misses. When unavailable, Cachegrind simulates the cache and
branch predictor. Simulated events cannot establish hardware cycles.
Use a generic release build with native tuning off for Valgrind. The Linux
CI job uploads raw output as the Linux-order-profile artifact.

The second command requires git history back to ea6e6c6 and runs eight
pairs in alternating order. To run only the current version use
`build/release/bench/fulcrum_order_latency`. The [workload](order-latency.md)
is unchanged. Each case now reports single calls and blocks of 16 and 128.
Each mode times 128,000 operations per run after 12,800 warm-ups. The
percentiles of block averages measure sustained cost. Single-call samples
include clock overhead. Compiler fences delimit the timed region. Empty
clock pairs, zero-counts, p95 and maxima make timing limits and outliers
visible. No overhead is subtracted.

## 3. Loopback exchange

```sh
build/release/fulcrum_exchange 0 8 1 4 64
# Or launch and test disposable servers from the Python client
python3 bench/loopback.py build/release/fulcrum_exchange --rounds 10000
```

The POSIX server prints its port and listens only on 127.0.0.1. Arguments
are port (zero selects a free port), symbols, connections, workers and
requests per batch. Defaults are 0, 4, 1, 1 and 1. Connections are served
sequentially and share the book until process exit. A client must send
a full batch before reading the ordered replies. The server drops an
incomplete batch or unknown protocol version and closes that connection.
The optional database path and checkpoint interval follow the batch
argument. See [durable operation](recovery.md) for restart semantics.
A disconnect after submission can lose acknowledgements. There is no
retry deduplication, authentication, broker connection or risk gateway.

Use big-endian integers with Python struct layouts below. Sequence numbers
are echoed correlation tags. Prices use signed ticks, with INT64_MIN for
market submissions or absent prices. Order IDs are scoped per symbol.

| Frame | Bytes | Fields in order |
|---|---:|---|
| Request `!BBHIQqI` | 28 | version 1, action, symbol index, sequence, order ID, price, quantity |
| Reply `!BBHIQIIqqq` | 48 | version 1, status, symbol index, sequence, order ID, filled quantity, remaining quantity, last trade price, best bid, best ask |

Actions 1–4 are buy, sell, cancel and modify. Cancel uses zero price and size.
Statuses 0–4 are accepted, invalid, missing, capacity and unknown symbol.
A reply aggregates all executions for the request and reports the final
execution price. The client checks split frames, consecutive requests,
invalid IDs, fills, version rejection and two-worker ordering. Round trips
include Python send, local TCP, C++ matching, receive and unpacking.

## 4. Parallel matching

`build/release/bench/fulcrum_sharded` compares one, two and four workers on
eight symbols. One dispatcher passes bounded spans to ShardedExchange.
Each symbol maps to a persistent owner by modulo. The dispatcher preserves
per-symbol order, waits for every worker and returns replies in input order.
A single worker executes inline. Routing arrays reserve space at startup
for a worst-case skewed batch. An overloaded symbol still runs serially.

Each pass submits 8,192 requests across inserts, reprices, market orders
and cancels, including cancels of filled orders. Every response is compared
against a separate serial replay outside timing. Five warm-up batches
precede 35 recorded batches per worker count. This measures in-process
dispatch, matching and response collection.

## 5. Walk-forward evaluation

```sh
python3 tools/walk_forward.py --synthetic 36 --train 12 --test 3 --out out/walk
python3 tools/walk_forward.py --manifest data/sessions.csv --train 12 --test 3 --out out/dated
```

A manifest has a `date,tape` header, strictly increasing ISO dates and
distinct tape paths relative to the manifest. Every session needs stock
quotes and option customer flow in the [replay format](research.md).
Generated sessions are ordered by seed. They test the method independently
of the historical stock-only feed.

At each step the previous 12 sessions rank seven policies by mean marked
P&L less 0.5 times each session's peak drawdown. Ties use the declared policy
order starting with the fixed band of 10. The winner is frozen for the next
three sessions. Only after the whole block ends can those sessions enter
training. Each session starts flat with fresh strategy state. The strategy
pays two ticks per hedge share and has one millisecond of simulated delay
by default. Use --fee, --delay and --penalty to change those assumptions.
Partial final windows are rejected. The CSV contains each training boundary,
winner, held-out outcome and fixed-band comparator. The summary sums marked
session P&L and reports the worst within-session drawdown. It assumes no
overnight inventory and makes no inference about future returns.
