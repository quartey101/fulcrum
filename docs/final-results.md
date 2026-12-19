# Final engineering verification

[Raw measurements](measurements/final-build/) accompany this report.
The tested engine revision was [e69099f](https://github.com/quartey101/fulcrum/commit/e69099f).
The local machine was an Apple M1 running macOS with Apple Clang 21,
C++20, release optimization and native tuning. CPU affinity and frequency
were uncontrolled. No dedicated physical Linux machine was available.

## Order book cost

Eight alternating pairs compare the original fixed-capacity implementation
at ea6e6c6 with the optimized Book. The figures are medians across runs of
the median time for 128 operations divided by 128. Each case uses 128,000
measured calls after warm-up. See the [full tape design](order-latency.md),
[all runs](measurements/final-build/orders.csv) and
[summary](measurements/final-build/orders.txt).

| Passive operation | Baseline ns/op | Final ns/op |
|---|---:|---:|
| Insert at existing price | 101.89 | 17.91 |
| Create new price level | 115.88 | 83.66 |
| Cancel at a populated level | 17.91 | 12.37 |
| Reprice and increase | 115.39 | 19.20 |
| Reduce at same price | 7.48 | 8.14 |
| Increase at same price | 107.42 | 9.11 |

Existing-level inserts, cancels and reprices cost about 82%, 31% and
83% less per operation. Same-price reductions cost about 9% more. The
M1 clock step was roughly 42 ns. Many individual calls were below the
timer resolution. Batch times cannot establish individual p99 latency.

## How much does persistence cost?

Each loopback client sent one request at a time, warmed up for 500 cycles
and measured 10,000 calls per operation. The timer includes the Python
client, TCP, dispatch, matching and reading the complete reply. The
durable configuration commits one request at a time and takes an
application checkpoint every 1,000 batches.

| Operation | Memory p50 µs | Memory p99 µs | Durable p50 µs | Durable p99 µs |
|---|---:|---:|---:|---:|
| Insert | 22.38 | 34.13 | 252.58 | 1,378.17 |
| Modify | 22.38 | 35.42 | 252.79 | 1,342.42 |
| Cancel | 22.33 | 34.67 | 251.79 | 1,372.92 |

The [journal run](measurements/final-build/durable.csv) cost about 11×
the [memory-only median](measurements/final-build/loopback.csv). The
slowest recorded durable modification took 10.75 ms. Commit latency depends
on storage and filesystem behavior. See the [restart contract](recovery.md)
before selecting a mode.

## Multicore dispatch

| Workers | Median time per 8,192 requests | Million requests/s |
|---|---:|---:|
| 1 inline | 257.916 µs | 31.76 |
| 2 | 155.458 µs | 52.70 |
| 4 | 104.750 µs | 78.21 |

[Thirty-five timed batches](measurements/final-build/sharded.csv) per
configuration gave a 2.46× speedup from one to four workers. Eight balanced
symbols, no TCP, no journal and a mix including rejected cancels define this
workload. Every reply was compared against serial matching outside timing.
The [Google Benchmark rerun](measurements/final-build/benchmark.txt)
reported 27.5 and 28.6 ns median CPU time for match plus replenishment
at FIFO depths 1 and 1,024. The [one-sided latency](measurements/final-build/latency.csv),
[architecture](measurements/final-build/architecture.csv) and
[repricing](measurements/final-build/reprice.csv) runs are recorded separately.

## Correctness

- 79 release tests passed, with 78 in each sanitizer configuration.
  Allocation interception runs outside the sanitizers.
- [Zero measured C++ allocations](measurements/final-build/allocations.txt)
  across 200,000 successful warmed-up Book operations and 129,024 generated
  ITCH frames. Network, database and checkpoint operations are excluded.
- The [43,200-row replay digest](measurements/final-build/replay.txt) and
  [36-session synthetic walk-forward CSV](measurements/scale/heldout.csv)
  matched the earlier runs byte for byte.
- The [Cboe study](historical-options.md) uses historical option prints.
  The [Nasdaq full-day scan](scale-results.md) was recorded in the earlier
  release and is separate from these reruns.

## Reproduction

Run from the repository root after the release build. The paired benchmark
requires a git checkout containing ea6e6c6.

```sh
mkdir -p out/final
python3 bench/compare_orders.py > out/final/orders.csv 2> out/final/orders.txt
build/release/bench/fulcrum_sharded > out/final/sharded.csv
python3 bench/loopback.py build/release/fulcrum_exchange > out/final/loopback.csv
python3 bench/loopback.py build/release/fulcrum_exchange --durable > out/final/durable.csv
python3 tools/walk_forward.py --synthetic 36 --out out/final
python3 -B tests/reference_check.py build/release/fulcrum
build/release/tests/fulcrum_allocations
build/release/bench/fulcrum_latency
build/release/bench/fulcrum_bench --benchmark_min_time=0.15s --benchmark_repetitions=5 --benchmark_report_aggregates_only=true
build/release/bench/fulcrum_architecture
build/release/bench/fulcrum_reprice
```

## Physical Linux protocol

The [hardware runner](../bench/bare_metal.py) is for an operator-reserved
physical Linux host with systemd-detect-virt, lscpu, perf and user-mode PMU
access. Build the release preset on that machine. Choose an accessible
isolated CPU with no online SMT sibling. For example, if CPU 4 qualifies,
run the following with a new output directory.

```sh
python3 bench/bare_metal.py --cpu 4 --out out/metal-run-01
```

The runner checks virtualization signals, verifies affinity, records host
and binary metadata, and runs seven repetitions. Three counter pairs
cover cycles and instructions, cache references and misses, and branches
and branch misses. Each pair uses a separate process with the same checksum.
Perf measures the whole process. The script rejects unsupported counters
and running fractions below 99%. Only a complete run writes hardware.json.
An operator must still verify physical host ownership, workload isolation,
interrupt placement and power policy. The script makes no system changes.

On a hosted Linux runner use the [portable profile](scale.md#2-linux-profiling-and-latency).
Its VM timings and any simulated events remain separate from hardware counts.
