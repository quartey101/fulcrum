# Fulcrum verification record

This records the original fixed-capacity implementation at ea6e6c6.
See the [subsequent order benchmark](order-latency.md) for the optimized
Book, including the full rerun and the two-sided comparison.

Measured on an Apple M1, 8 GiB RAM, macOS 27.0 build 26A428, Darwin arm64,
Apple Clang 21.0.0.21000401, C++20, Ninja, Python 3.14.7. Timing runs used
the release preset with -O3 -DNDEBUG -march=native. The exact commands below
run from the repository root. [Raw output](measurements/) includes the
first depth run, the two full passes and both replay digests. The full passes
used the same matching code and the same machine. The final pass is reported
here regardless of which pass was faster.

## Commands

```sh
sysctl -n machdep.cpu.brand_string hw.memsize
sw_vers
clang++ --version
python3 --version
cmake --workflow --preset release
cmake --workflow --preset debug-asan
cmake --workflow --preset tsan
./build/release/tests/fulcrum_allocations
# Each negative control below must exit with status 1.
./build/release/tests/fulcrum_allocations --old-depth
./build/release/tests/fulcrum_allocations --old-book
python3 -B tests/reference_check.py build/release/fulcrum
./build/release/bench/fulcrum_latency
./build/release/bench/fulcrum_bench --benchmark_min_time=0.15s --benchmark_repetitions=5 --benchmark_report_aggregates_only=true
./build/release/bench/fulcrum_architecture
./build/release/bench/fulcrum_reprice
python3 tools/research.py --evidence examples/evidence
node tests/report_test.cjs out/research/Fulcrum.html
```

## Correctness

| Phase | Release | ASan + UBSan | TSan |
|---|---:|---:|---:|
| Fill rates | 57 | 57 | 57 |
| Slippage | 59 | 59 | 59 |
| ITCH events | 61 | 61 | 61 |
| Fixed depth | 63 | 62 | 62 |
| Python reference | 64 | 63 | 63 |
| Fixed Book | 66 | 65 | 65 |
| Final | 66 | 65 | 65 |

Every listed test passed. The allocation executable replaces process-wide
C++ allocation functions and runs separately from the sanitizer runtimes.
The old Book control is from accc9ef and the map depth control from bd01c03
with the same caller-owned snapshot interface as the new code. They are
compiled into the same binaries as the measured implementations.

- Book.DifferentialReplay checks the original 30,000 operations. A second
  30,000-operation oracle run uses four live slots and two levels per side.
  Book.CapacityFailureDoesNotMutate checks rejected replacements and the
  1,024-slice execution boundary. Other Book tests cover iceberg refresh,
  priority, sweep order, restoration and time in force.
- Itch.ExactNormalizedEvents checks A/F/E/C/X/D/U. Itch.OriginalFeedGoldens
  reproduces both existing valid feeds and the 359-snapshot demo. Golden
  outputs came from the pre-refactor CLI using itch for top and demo and
  itch-legacy for legacy, with XYZ for the two small fixtures and DEMO for
  the generated one. Run the following for the demo.

```sh
./build/release/fulcrum itch tests/golden/demo.bin DEMO > build/demo.csv
cmp build/demo.csv tests/golden/demo.csv
```

- Strategy.VolumeAndWholeOrderRates checks a partial 8/12 hedge, a partial
  option, full fills, absent orders and latency. Slippage.MultipleFillsAndHalfTickPrecision
  uses the accumulator directly for six shares at $100.02 and four at $100.03
  versus $100. The result is $0.24 or $0.024 per share. The replay carries
  one stock price per side, so it cannot produce a two-price sweep in one
  event. Slippage.ArrivalPreservesDecisionMid checks an actual delayed hedge.
- Research.IndependentReplay checked all fields of 43,200 ledger rows from
  24 seeded sessions × 10 configurations × 180 events. Integer and text
  differences were zero. Maximum absolute floating deviation was
  5.00000000014378e-7 against a 5.01e-7 tolerance. Both before and after the
  Book change the SHA-256 of the concatenated C++ CSV bytes was
  `0b29de4c4bc51a7b384afda5764144197c7719058b0763b2cdbd0611d5ca13ea`.
  The independent model reads only the tape and parameters.
  See [interpretations](reference-backtest.md).

## Allocations after warm-up

| Workload | Measured | Original | Preallocated |
|---|---:|---:|---:|
| ITCH decode, depth and top | 129,024 frames | 72,576 | 0 |
| Random Book operations | 200,000 operations | 408,570 | 0 |

The ITCH workload warms up on 2,048 generated frames. The Book warms up
on 10,000 operations and draws IDs from a bounded universe with seed 912.
Both checks compare the old and new checksums. The negative controls put
the original storage back under the same assertion. Both exited 1. Counts
cover C++ new, new[] and aligned forms in successful measured operations.
Construction, thrown errors, I/O, snapshots of the entire Book and other
engine components are outside this guarantee.

## Timings on this machine

The latency tool reports individual wall-clock samples including timer
overhead. Each workload warms up 10,000 operations and measures 100,000.
The book starts with 4,096 bids at different prices. Submit adds a bid at
2,048, cancel removes it and modify moves it to 2,049 while increasing
size. Setup and cleanup for individual operations are outside the timer.
The two paired workloads include both operations in each sample.

| Workload | Original p50 / p99 / p99.9 ns | New p50 / p99 / p99.9 ns |
|---|---:|---:|
| Submit | 42 / 84 / 125 | 83 / 125 / 166 |
| Cancel | 42 / 42 / 125 | 0 / 42 / 84 |
| Modify | 83 / 125 / 167 | 83 / 125 / 167 |
| Add and cancel | 83 / 84 / 166 | 83 / 125 / 167 |
| Match and refill | 125 / 208 / 250 | 125 / 208 / 250 |

The empty clock pair measured 0 / 42 / 42 ns. Zero is below timer resolution.
Submit was slower. Modify tied at the three reported percentiles. Cancel's
p99.9 improved in this run, but the median cannot resolve its duration.
macOS scheduling, background load and clock quantization limit comparisons.
Google Benchmark could neither set affinity nor read CPU frequency reliably.
No production speed or tail guarantee follows from these runs.

Google Benchmark measured median CPU time over five repetitions per case.
Match includes replenishment of a single price FIFO. Depth runs decode and
apply the same 131,072 synthetic add/delete frames, reading the top after
each frame. It excludes generation, storage construction and formatting.

| Workload | Original | New |
|---|---:|---:|
| Match and replenish, depth 1 | 108 ns | 29.9 ns |
| Match and replenish, depth 1,024 | 83.9 ns | 33.7 ns |
| ITCH frames per second | 22.9705 million | 32.9219 million |

For the earlier depth-only pass the command added
`--benchmark_filter=BM_Depth` to the Google Benchmark command. That run
gave 23.1684 and 31.2384 million frames/s. Phase 6 gave 23.0745 and 40.6756
million frames/s. These variations are why the evidence includes each run.
The architecture and repricing CSVs include checksums and consistency checks.
The smoke sum workload has no performance interpretation.
