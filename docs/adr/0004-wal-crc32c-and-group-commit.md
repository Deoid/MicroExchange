# ADR-0004: Segmented WAL Framing with CRC32C and Group-Commit `fdatasync`

- **Status:** Accepted
- **Date:** 2026-12-17

## Context
If the exchange crashes (`kill -9` or power loss), no order that was acknowledged to a client may be lost, and recovery must reconstruct the exact deterministic state of all order books and ledger accounts.

## Options Considered
1. **In-memory only / periodic async snapshots:** Fast, but loses acknowledged orders between snapshots.
2. **Journal post-match `EngineEvent`s vs inbound sequenced `OrderCommand`s:** Journaling commands (`SymbolSeed`, `AccountSeed`, `OrderCommand`) keeps WAL records compact (~61 bytes per command regardless of how many fills a sweep triggers) and guarantees deterministic replay re-runs the exact matching logic.
3. **Database-backed WAL (SQLite/Postgres):** Adds IPC/SQL overhead and external runtime dependency on the hot path.

## Decision
Implement an append-only segmented binary WAL (`wal-XXXXXX.seg`) with explicit little-endian framing (`[length][seq_id][type][flags][payload][crc32c]`), configurable durability (`SyncEveryBatch`, `GroupCommit`, `AsyncNoSync`), and `fdatasync` before returning acknowledgements to callers. On recovery, verify CRC32C on every frame and safely `truncate()` any torn/partial trailing record on the final segment.

## Consequences
- **Positive:** Compact frames, bit-exact deterministic replay verified by `microexchange_replay`, safe recovery from partial writes during `SIGKILL`, and zero external DB dependencies.
- **Negative:** Strict per-order `fdatasync` limits single-stream durable throughput to disk sync latency unless commands are batched via `GroupCommit`, and changing `OrderCommand` matching rules in future versions requires WAL schema versioning or migration.
