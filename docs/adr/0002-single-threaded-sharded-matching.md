# ADR-0002: Single-Threaded Symbol-Sharded Matching Loops with Lock-Free Ring Buffers

- **Status:** Accepted
- **Date:** 2026-12-10

## Context
A matching engine executes price-time priority matching against a mutable order book. Concurrent threads mutating a shared order book require mutexes or complex lock-free pointer manipulation, creating tail-latency jitter, cache-line bouncing, and non-deterministic interleavings.

## Options Considered
1. **Shared order book protected by `std::mutex`:** Simple to reason about, but lock contention and OS scheduler preemption degrade p99/p99.9 latency and make replay dependent on thread scheduling.
2. **Lock-free concurrent order book (CAS-based skiplist/lists):** Avoids coarse locks, but high implementation complexity, ABA hazards, memory reclamation overhead (hazard pointers/RCU), and non-deterministic cross-thread interleaving.
3. **Single-threaded deterministic loop per symbol shard, fed by bounded lock-free SPSC/MPSC ring buffers:** Each symbol belongs to exactly one shard thread. No locks exist inside matching; determinism comes from sequential command processing `(state, command) -> (state', events)`.

## Decision
Shard symbols onto single-threaded matching loops (`one deterministic thread per symbol shard`). Commands enter with an assigned monotonic sequence number and timestamp via bounded lock-free ring buffers; events emit to downstream ring buffers (WAL journal, ledger, market data, gateway).

## Consequences
- **Positive:** Zero mutexes on the hot path, L1/L2 cache locality for the symbol's book, trivial determinism and WAL replay equivalence, and linear horizontal scaling across independent symbols.
- **Negative:** A single ultra-hot symbol is bounded by one core's throughput (mitigated by zero-allocation intrusive data structures), and cross-symbol atomic portfolio risk checks must occur in a serialized pre-trade/sequencer stage before dispatch to shards.
