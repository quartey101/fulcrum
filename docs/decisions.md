# Design decisions

Each entry: the decision, why, and the trade-off an interviewer would probe.

## D1. Prices are int64 ticks, 1 tick = $0.0001

- **Why:** exact equality for price-level lookup; bit-identical arithmetic across
  compilers (required for deterministic replay); matches Nasdaq ITCH 5.0's
  4-implied-decimal price encoding, so the parser does no rescaling.
- **Trade-off:** every boundary to the outside world (reports, Python, pricing
  models that work in doubles) needs an explicit conversion. Pricing math runs in
  `double`; conversion to ticks happens once, at the point a quote becomes an order.

## D2. Qty uint32, OrderId uint64, Timestamp uint64 ns

- **Why:** quantity can't be negative; 2^64 ids and ns never wrap in practice.
- **Trade-off:** unsigned arithmetic wraps silently (`3u - 5u` is about 4.29e9), so
  quantity subtraction must be guarded. `-Wsign-conversion` is on to catch mixes.

## D3. Correctness first, optimize later with measurements

- Simple book first (sorted levels, FIFO per level, hash map for cancel), checked
  against a naive reference book. Optimizations come in Phase 6, one at a time,
  each re-measured.

## D4. Trades execute at the resting order's price

## D5. Modify that increases size or changes price loses queue priority; size-only reduction keeps it

## D6. Single-threaded, deterministic core; events ordered by (timestamp, seq)

- Concurrency only at pipeline edges (parser thread -> SPSC queue -> engine thread).
  Replay skips the queue and must produce byte-identical output.

## D7. Sanitizers applied globally, warnings per target

- **Why:** TSan needs every linked object instrumented, including GoogleTest, or it
  reports false positives. Warnings stay per-target so third-party code can't break
  our `-Werror` build.

## D8. Benchmark numbers only from a documented Linux machine

- macOS has no `perf`, no hard core pinning, and Apple Silicon mixes P- and E-cores.
  CI runners are shared VMs. Neither produces quotable latency numbers.

## D9. Third-party headers are SYSTEM headers

- `FetchContent_Declare(... SYSTEM)` puts GoogleTest/Benchmark headers on `-isystem`,
  so compiler upgrades that add new warnings (e.g. Clang 21's `-Wcharacter-conversion`
  firing inside GoogleTest) cannot break our `-Werror` build through an `#include`.

## D10. Sanitizer runtime must match the OS

- Apple Command Line Tools 16.4 on macOS 27 made every ASan binary hang at startup
  (test discovery timed out). The ASan runtime ships with the compiler and makes
  assumptions about the OS memory layout. Fix: update the Command Line Tools to the
  OS's generation (27.2). Diagnosis: an empty `int main(){}` built with
  `-fsanitize=address` hung too, which isolated it from project code.
- Test discovery timeout raised from 5 s to 60 s so a slow first launch (macOS
  scans new binaries) is not mistaken for a failure; a true hang still fails.

## D11. Original stable iterators, superseded by D15

The original live order index retained both the map-level and list-order iterators.
A cancel skips the second price lookup. The cost is a larger hash entry and
an invariant that a level can only disappear after its last order. The book
is noncopyable because copied iterators would refer to the source. The
independent arrival-order oracle checks this across randomized operations.

## D12. Separate historical reconstruction from simulated matching

The ITCH reader tracks exchange order references and displayed depth. It
never invents an execution. The replay simulator consumes its snapshots and
tracks its own fills. This separation permits partial simulated hedges while
preserving the historical event stream. Snapshot replacement deliberately
loses individual queue positions.

## D13. Isolate learned pricing from risk decisions

The surrogate is evaluated against separate analytical examples. The quoting
and stress paths continue to use full analytical revaluation. A prediction
error therefore cannot silently change the execution ledger. The trade-off
is that the experiment measures approximation error separately from P&L.

## D14. Normalize before reconstructing displayed orders

A decoder binds the selected symbol to its locate code on the first valid add.
Frame sequence counts skipped messages. The event carries no owning storage.
Only adds supply a side. Replacements inherit it from the referenced order.
C messages carry the execution price, but depth reductions use the resting price.
Historical messages never trigger simulated matching, even on a crossed feed.

The depth buffer defaults to 65,536 live references and 8,192 distinct prices
per side. Constructor arguments override both bounds. The linear-probe table
reserves a power of two at least twice the order capacity and shifts entries
back on deletion. Contiguous sorted levels keep the best price at an endpoint.
Finding a price is logarithmic and changing the set of prices may shift a
linear number of entries. Capacity violations throw before altering depth.
A caller-owned event and top snapshot separate the measured path from CSV I/O.

## D15. Bound the matching core at construction

Book defaults to 8,192 live orders and 4,096 prices per side. The two replay
books use two orders and one level per side because only an external stock
quote or the maker's option pair can rest. A free list reuses order indices.
Each price holds an intrusive doubly linked FIFO. A compressed binary trie
uses a flat array of at most twice the price limit minus one entries per side.
Flipping the sign bit preserves signed price order. Each traversal tests at
most 64 bits. Deletion splices a leaf and its parent out in constant time.
Removing the best leaf also requires finding its successor. The ID table
is expected constant time, with linear worst-case probing.

Execution owns up to 1,024 fills inline, including iceberg slices. Fills
supports iteration, indexing, at, data, front, back, empty, size, push_back
and equality with a vector. It is no longer a resizable vector. Copying
copies the active range. Orders that could exceed the bound are checked
before mutation. Insufficient FOK liquidity still expires the entire order.
Insufficient storage throws std::length_error and preserves existing orders.
The zero-allocation scope excludes construction, snapshot, restore, thrown
errors, venue reports, journals and CSV formatting.

## D16. Keep the trie authoritative and reuse price and order indices

Each side retains its best leaf. A direct-mapped array holds recently
used leaf indices. Its capacity is twice the price limit rounded up to
a power of two, adding 64 KiB across both sides at default capacity.
Insertion verifies the entire signed-price key before using a hint.
A collision falls back to the trie. Removal clears a matching hint
before recycling the leaf. A new split walks back from the neighboring
leaf using parent links.

Passive submissions check duplication and order capacity in one probe
sequence before creating a level. Cancellation extracts the node index
while deleting its ID. Passive repricing keeps that ID and node, moving
it to the destination FIFO tail. A singleton can release its level first.
A shared level requires reserving the destination before detaching.
Size increases lose priority and refresh the displayed slice. Reductions
retain priority. Marketable replacements still use the matching path,
including its capacity checks before mutation.
