# Order book performance

Eight paired runs compared the working tree with [ea6e6c6](https://github.com/quartey101/fulcrum/commit/ea6e6c6c6c93e01a2cc9ad0b99b1c3173cbbc645).
Both versions used the same [benchmark](../bench/order_latency.cpp), compiler
and flags on one Apple M1. The starting implementation already used a
preallocated order pool and a compressed price trie.

## Time per operation in 128-call batches

Each entry is the median across eight runs of the run's median block
duration divided by 128. These averages measure sustained work. Individual
latency percentiles are reported separately below.

| Passive operation | Before (ns/op) | After (ns/op) | Change |
|---|---:|---:|---:|
| Insert at an existing price | 102.54 | 18.23 | −82.2% |
| Insert at a new price | 118.81 | 87.24 | −26.6% |
| Cancel, leaving the price level populated | 18.23 | 12.86 | −29.5% |
| Reprice to another existing level and increase size | 117.51 | 19.53 | −83.4% |
| Increase size at the same price | 110.35 | 9.11 | −91.7% |
| Reduce size at the same price | 7.81 | 8.14 | +4.2% |

All five improving operations had lower median block times in every pair.
The reduction path already updated quantity in place and took 0.33 ns/op
longer in this comparison. Percent changes use the unrounded CSV medians.

## Individual calls

These are medians of per-run wall-clock percentiles, including timer
overhead. Clock readings advance in roughly 42 ns steps on this machine.
A zero means the two reads fell in one tick. Cancellation p99 was unchanged.
The timer cannot establish a sub-42 ns tail. Half ticks can appear when
averaging the middle two values of eight runs.

| Operation | Before p50 / p99 / p99.9 (ns) | After p50 / p99 / p99.9 (ns) |
|---|---:|---:|
| Insert at existing price | 125 / 167 / 209 | 0 / 42 / 84 |
| Insert at new price | 125 / 209 / 250 | 125 / 167 / 209 |
| Cancel | 0 / 42 / 84 | 0 / 42 / 83 |
| Reprice | 125 / 208 / 250 | 0 / 42 / 83.5 |
| Increase size | 125 / 187.5 / 229.5 | 0 / 42 / 83 |
| Reduce size | 0 / 42 / 62.5 | 0 / 42 / 83 |

[All 192 measurements](measurements/orders/orders.csv) include outliers.
For example, optimized insert p99.9 reached 917 ns in pair two.
[Compiler, input hashes and summaries](measurements/orders/orders.txt)
identify the compared sources. No runs were discarded.

## Reproduce

Use a git checkout containing the baseline commit. From the repository root run

```sh
python3 bench/compare_orders.py > orders.csv 2> orders.txt
cmake --workflow --preset release
cmake --workflow --preset debug-asan
cmake --workflow --preset tsan
./build/release/bench/fulcrum_order_latency
```

The [comparison script](../bench/compare_orders.py) extracts only the old Book
source and headers from git. It builds both versions in a temporary directory
using Apple Clang 21, C++20 and `-O3 -DNDEBUG -march=native` on this machine.
It alternates which executable runs first. The CMake target runs the current
version alone and works from a source archive.

Each case starts a fresh Book with 2,048 bid prices and 2,048 ask prices,
one resting order per level, with 200 ticks between neighbors. A fixed seed
of 627846 selects random sides, IDs and prices. New-level inserts use unique
gaps within each block. Reprices move five units to a different price and
raise quantity to six. Other changes adjust five units to four or six.
The book is reset to its initial working set between blocks. Generation,
initial placement for cancellation and modification, and cleanup are untimed.

Each mode warms up for 100 blocks of 128 operations. Each run then times
128,000 calls individually and 1,000 separate blocks of 128 calls per case.
The hot working set, price distribution, cache collisions, OS scheduling
and CPU frequency affect timings. This local single-thread test excludes
networking, risk checks, exchange gateways, matching sweeps and persistence.
It provides no production latency guarantee.

## Correctness and additional benchmarks

- All 68 release tests and 67 tests in each sanitizer configuration passed.
  New tests cover hint collisions, signed price extremes, capacity, FIFO and
  iceberg refresh. The two existing randomized oracle tests cover 60,000 operations.
- The [allocation test](measurements/orders/allocations.txt) counted zero
  C++ heap allocations across 200,000 successful warmed-up Book operations.
  The [independent replay](measurements/orders/replay.txt) reproduced the
  original digest across 43,200 ledger rows.
- The original one-sided harness was rerun [before](measurements/orders/latency-before.csv)
  and [after](measurements/orders/latency.csv). Unprefixed rows measure Book.
  Rows with the old_ prefix use the earlier map/list control.
- The [Google Benchmark rerun](measurements/orders/benchmark.txt) measured
  median CPU times of 28.0 and 27.9 ns for a match plus refill at FIFO depths
  one and 1,024. It reported CPU frequency detection and affinity warnings.
  The [architecture](measurements/orders/architecture.csv) and
  [repricing](measurements/orders/reprice.csv) sweeps were rerun as well.

See the [original commands and allocation scope](measurements.md) and
[implementation trade-offs](decisions.md#d16-keep-the-trie-authoritative-and-reuse-price-and-order-indices).
