# Fulcrum architecture

Fulcrum answers three different questions. What liquidity did the market
display? How would an order execute under price-time priority? How would a
simulated dealer's inventory and cash change? Keeping those questions
separate prevents replayed market updates from creating fictitious fills.

```mermaid
flowchart LR
  subgraph Observations
    A[Nasdaq ITCH] --> B[Decoder and displayed depth]
    B --> C[Stock tape]
    D[Cboe option prints] --> E[Filter contract and infer direction]
    E --> F[Stock and option tape]
  end
  subgraph Simulation
    C --> G[Ordered replay]
    F --> G
    G --> H[Quote and hedge policy]
    H --> I[Stock and option books]
    I --> J[Ledger and exposure]
    J --> H
    J --> K[CSV and research reports]
  end
  subgraph Exchange
    L[Loopback TCP] --> M[Batch dispatcher]
    M --> N[(Optional journal)]
    M --> O[Per-symbol matching books]
    O --> P[Ordered replies]
    N -. restore and replay .-> O
  end
```

The exchange and strategy simulator share the Book implementation. They
own different instances. The TCP endpoint has no connection to a broker
and does not run the portfolio risk gateway. Enabling the exchange journal
persists exchange books only.

## Trace an order

1. [The TCP server](../tools/exchange.cpp) reads a complete batch of 28-byte
   frames. A disconnect midway leaves the batch unapplied. See the
   [wire layout](scale.md#3-loopback-exchange).
2. With persistence enabled, the [journal](../tools/journal.cpp) commits the
   batch first. A local ordinal orders batches independently of client tags.
3. [The dispatcher](../src/sharded.cpp) sends every request for symbol
   `s` to worker `s % workers`. A worker sees requests in arrival order.
   Different symbols may execute concurrently. The single-worker path
   executes inline.
4. [Matching](../src/exchange.cpp) converts each request to a Book operation.
   Each worker writes to the reply slot at the original request position.
   The dispatcher waits for all workers before checkpointing or responding.
5. The server returns one 48-byte acknowledgement per request. For a sweep,
   it reports aggregate executed quantity and the last execution price.
   The C++ Book interface retains individual maker fills.

**Example.** Two bids at 100 ticks enter in order A for four units and B
for eight. A market sell of three leaves A with one and B with eight.
Increasing A to five moves it behind B. A subsequent market sell of two
therefore trades against B. A checkpoint must preserve this ordering,
including the displayed slice of any iceberg order.

## Matching invariants

| Concern | Implementation and consequence |
|---|---|
| Exact comparisons | Signed 64-bit ticks with 10,000 ticks per dollar. The minimum value is the market or absent-price sentinel. |
| Price order | A compressed binary trie per side orders sign-adjusted keys. Cached best leaves and verified price hints accelerate common lookups. |
| Time priority | Intrusive doubly linked queues. Size reductions retain priority. Price changes, size increases and refreshed iceberg slices lose it. |
| Cancellation | A preallocated linear-probe index maps live IDs to slab indices. Backward-shift deletion preserves lookup chains. Poor key distributions can lengthen probes. |
| Capacity | Default 8,192 live orders, 4,096 levels per side, 1,024 fills per execution. Capacity preflight protects existing orders on rejected replacements. |
| Allocation scope | Successful warmed-up matching operations were measured separately. TCP buffers, exceptions, snapshots and database work can allocate. |
| Concurrency | One dispatcher, one writer per book and a barrier between batches. Snapshot and restore run with workers idle. A single busy symbol cannot be split across workers. |

The [design decisions](decisions.md) explain storage and pricing choices.
The [oracle tests](../tests/book_test.cpp) and
[serial versus parallel comparisons](../tests/sharded_test.cpp) check the
matching contract.

## Reconstruct a position

[Market replay](../src/replay.cpp) orders events by timestamp and sequence,
rejecting duplicate keys. A customer order consumes the previous posted
quote. After each event, the simulator revalues the contract, evaluates
risk, schedules stock hedges and posts the next quotes. Cash settlement
uses integer ticks and contract multipliers. Marks, exposures and Greeks
use floating point. Marked P&L includes open inventory.

For a concrete cross-check, run the short tape and the independent ledger.

```sh
build/release/fulcrum replay examples/session.csv > build/ledger.csv
python3 -B tests/reference_check.py build/release/fulcrum
```

The short tape finishes flat at $15.38. The [reference calculation](reference-backtest.md)
checks 43,200 rows across 240 session and configuration pairs. The separate
[historical options study](historical-options.md) uses observed trades and
quotes with inferred direction and explicit liquidity assumptions.

## Operational boundaries

- [Crash recovery](recovery.md) covers local process failure with intact storage.
- [Measurement notes](final-results.md) distinguish matching time, TCP latency,
  persistence cost and hardware-counter availability.
- [Historical replay](scale-results.md) describes one Nasdaq day and one
  reconstructed symbol. Neither the ITCH reader nor the option trade sample
  reconstructs an exchange-wide queue for the strategy.
