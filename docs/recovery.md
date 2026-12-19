# Exchange crash recovery

Use an explicit local database path for persistent sessions. Without this
argument the server holds all state in memory. The database requires SQLite
and zlib. Keep its directory private and writable by one server process.

```sh
mkdir -p out/state
# port, symbols, connections, workers, requests per batch, database, checkpoint interval
build/release/fulcrum_exchange 0 8 10 4 64 out/state/books.sqlite 1000
```

The first stdout line is the loopback port. The client must send 64 frames
before reading these replies. Use batch size 1 for request/response clients.
The interval defaults to 1,000 committed batches. After the configured
number of connections the server takes a final checkpoint and exits.

## Commit and recovery contract

```mermaid
sequenceDiagram
    participant C as Client
    participant S as Server
    participant D as SQLite
    participant W as Workers
    C->>S: Complete batch
    S->>D: Insert frames and advance tip
    D-->>S: Durable commit
    S->>W: Dispatch by symbol
    W-->>S: Ordered results
    opt Checkpoint due
        S->>D: Replace all books, advance saved, prune log
        D-->>S: Atomic commit
    end
    S-->>C: Replies in request order
```

The application journal stores exact network frames. SQLite uses WAL mode,
exclusive ownership and FULL synchronization. Full filesystem synchronization
is requested on platforms supporting it. The application checkpoint captures
book state, which is distinct from an internal SQLite WAL checkpoint.

| Failure point | Restart behavior |
|---|---|
| Interrupted frame or uncommitted batch | No effect from that batch |
| Commit completed before dispatch or before acknowledgement | Replay the complete batch, including deterministic rejections |
| Killed while saving books | Use the previous checkpoint and log, or the fully committed new checkpoint |
| Missing batch, invalid CRC, incompatible metadata or database integrity failure | Abort startup before listening |

On restart, use **the same path, symbol count and batch width**. Worker
count can change. The server restores every symbol in FIFO order, then
replays the contiguous interval `(saved, tip]` through the normal matcher.
Snapshot rows retain ID, side, price, remaining size, peak and visible
quantity. CRC32 catches accidental payload damage. It provides no protection
against intentional modification.

A commit can survive a lost reply. Client sequence numbers are correlation
tags. They do not deduplicate retries. Reconcile uncertain orders before
resubmission. The service has no replication, automatic failover, external
trade reconciliation or guaranteed delivery of client replies.

## Restart and diagnosis

1. Stop the old instance. Preserve the database and any adjacent WAL and
   shared-memory files together before troubleshooting. A missing database
   path creates a fresh exchange.
2. Start the same compatible build and configuration. Wait for the port
   announcement before reconnecting. A lock error may indicate another
   active instance.
3. If integrity validation fails, keep the damaged files for inspection.
   Restore a known-good consistent backup to a separate directory and
   reconcile later activity. Do not discard the WAL to force startup.

## Verify locally

```sh
ctest --test-dir build/release -R Exchange --output-on-failure
python3 bench/loopback.py build/release/fulcrum_exchange --rounds 10000
python3 bench/loopback.py build/release/fulcrum_exchange --rounds 10000 --durable
```

[Recovery tests](../tests/recovery_test.py) force-kill child processes and
reconnect against temporary databases. They cover log-only replay, a checkpoint
plus a partial fill, worker-count changes, a truncated batch, high unsigned
order IDs, signed prices, rejected concurrent ownership and corrupted state.
The tests exercise process death. They do not simulate a disk losing writes
after reporting success.
