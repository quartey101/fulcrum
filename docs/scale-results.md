# Full-day replay and execution measurements

See the [reproduction guide](scale.md) and [measurement files](measurements/scale/).
The Mac runs used Apple M1, Apple Clang 21 and native release tuning.
The Linux profiling run used its own x86-64 VM. The two machines were
measured independently. These tests do not predict production latency.

## Historical replay

Fulcrum scanned the entire [December 30, 2019 Nasdaq sample](https://emi.nasdaq.com/ITCH/Nasdaq%20ITCH/)
for AAPL. The 3,524,013,057-byte gzip archive expanded to 8,251,407,909
bytes. The [session record](measurements/scale/day.json) includes both SHA-256
digests, all six boundary timestamps and counts. The scan processed
268,744,780 frames in 178.15 seconds, or 1.51 million frames/s including
decompression and CSV output. It applied 1,512,179 AAPL book events and
produced 424,657 valid top changes plus one invalidation. Of those changes,
422,301 were between the start and end of regular market hours. A separate
CSV check verified increasing frame IDs, positive displayed quantities
and bid below ask on every valid row.

This measures a full-feed scan with one reconstructed symbol. It does
not measure matching throughput or maintain every listed book. The archive
and extracted quotes are excluded from the repository. To compare a new
run with this one, use the recorded input digest with `--sha256`, then
compare the output digest and counts independently of elapsed time.

## Individual latency on Linux

The [Linux run](https://github.com/quartey101/fulcrum/actions/runs/50389559169/job/155463547163)
used CPU 0 on a hosted Intel Xeon Platinum 8370C. Each row contains
128,000 individual calls. Empty clock pairs measured 18 ns at both
p50 and p99. All six workloads had zero unresolved readings. Values
include timer cost and VM scheduling effects. See the [full distribution
summary](measurements/scale/linux-latency.csv) for maxima and batch data.

| Operation | p50 ns | p99 ns | p99.9 ns |
|---|---:|---:|---:|
| Insert at existing level | 48 | 138 | 388 |
| Create price level | 133 | 191 | 258 |
| Cancel | 43 | 93 | 128 |
| Passive reprice | 69 | 118 | 148 |
| Reduce size | 29 | 67 | 89 |
| Increase size | 46 | 86 | 138 |

The [profiling log](measurements/scale/linux-profile.txt) shows that
the VM exposed no CPU performance monitoring unit in sysfs. The perf
request returned no hardware events. Five native runs of 250,000
insert, modify, lookup and cancel iterations had a median of 175.183
timestamp-counter ticks per iteration. This is a reference clock.
Hardware core cycles and actual cache and branch misses remain unmeasured.
Cachegrind simulated a 3.8% L1 data miss rate and 519,357 mispredictions
in 11,103,915 branches (4.7%). Its model and the physical CPU may differ.

## Apple M1 paired comparison

The [eight-pair rerun](measurements/scale/orders.csv) uses the original
ea6e6c6 baseline and the same updated timing harness on both versions.
These are medians of per-run median block times divided by 128. The
[summary](measurements/scale/orders.txt) also includes 16-call blocks,
clock calibration and individual calls. A background feed download was
active. CPU affinity and frequency were uncontrolled.

| Operation | Before ns/op | After ns/op |
|---|---:|---:|
| Insert at existing level | 102.22 | 18.55 |
| Create price level | 116.70 | 85.12 |
| Cancel | 18.72 | 12.70 |
| Passive reprice | 120.28 | 19.37 |
| Reduce size | 7.65 | 8.14 |
| Increase size | 110.02 | 9.12 |

The three main paths improved by approximately 82%, 32% and 84%
respectively. Reductions cost about 6% more. The M1's roughly 42 ns
clock step still obscures many individual calls. A recorded zero means
both readings fell within one tick. Existing-level inserts reached
500 ns at the median of the eight individual p99.9 measurements.

## Transport and parallel matching

[Loopback](measurements/scale/loopback.csv) used one worker, one request
in flight, 500 warm-up cycles and 10,000 timed requests per operation.
The client measured sending through receiving and decoding a reply.

| TCP operation | Median µs | p99 µs |
|---|---:|---:|
| Insert | 18.125 | 48.000 |
| Modify | 17.958 | 51.250 |
| Cancel | 17.959 | 48.667 |

The separate [eight-symbol benchmark](measurements/scale/sharded.csv)
replayed 8,192 requests per batch. Median wall times over 35 batches
were 249,458 ns inline, 146,875 ns with two workers and 108,334 ns
with four workers. That corresponds to 32.84, 55.78 and 75.62 million
requests per second. The four-worker speedup was 2.30× on this balanced
in-process workload. This includes rejections and excludes sockets and
the independent comparison of every response.

## Walk-forward evaluation

[Eight folds](measurements/scale/heldout.csv) used 36 synthetic sessions
with a rolling 12-session training window. The frozen policy was unhedged
for 18 held-out sessions and interval-based for six. It beat the fixed
band on 21 of 24 sessions. The [summary](measurements/scale/walk.json)
shows the cost of that exposure. Summed marked P&L was $6,346.45 versus
$3,546.49 for the fixed band. Worst within-session drawdown rose from
$29.88 to $221.36. These numbers describe the generated customer flow
and simulated hedge costs. The historical Nasdaq stock feed supplied
no customer option orders and was evaluated separately.

## Regression checks

The [reference replay](measurements/scale/replay.txt) retained the
original 43,200-row ledger digest. The [allocation counter](measurements/scale/allocations.txt)
recorded zero C++ allocations over 200,000 warmed-up Book operations
and 129,024 generated ITCH frames. That scope excludes the network
and worker setup. The [Google Benchmark results](measurements/scale/benchmark.txt),
[one-sided latency run](measurements/scale/latency.csv),
[architecture sweep](measurements/scale/architecture.csv) and
[repricing sweep](measurements/scale/reprice.csv) are included for comparison.

The final local workflows passed 76 release tests and 75 in each of
ASan plus UBSan and TSan. The release-only allocation test runs outside
the sanitizers.
