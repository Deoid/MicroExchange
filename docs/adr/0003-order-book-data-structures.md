# ADR-0003: Order Book Data Structures (Slab Pools, Intrusive FIFO, Sorted Level Vectors)

- **Status:** Accepted
- **Date:** 2026-12-17

## Context
The matching engine must enforce strict price-time priority, support `O(1)` order cancellation, avoid heap allocations and locks on the hot path, and expose L2 depth snapshots cleanly.

## Options Considered
1. **`std::map<PriceTicks, std::list<Order>>` + `std::unordered_map<OrderId, iterator>`:** Clean to write, but allocates per node on the heap, scatters nodes across memory (pointer chasing), and triggers allocator locks/jitter.
2. **Direct-indexed flat price array around a fixed window:** `O(1)` price lookup, but wastes memory for wide spreads or requires an overflow structure when orders arrive outside the preallocated window.
3. **Preallocated `SlabPool<OrderNode>` + `SlabPool<PriceLevel>` + contiguous sorted `LevelEntry` vectors + open-addressed `FlatOrderMap`:**
   - Bids sorted ascending (`best_bid == bids_.back()`); Asks sorted descending (`best_ask == asks_.back()`).
   - Intrusive doubly-linked FIFO queue per `PriceLevel` using 32-bit pool indices (`kNullIndex = UINT32_MAX`).
   - Open-addressed `FlatOrderMap` with SplitMix64 hashing and backward-shift deletion (no tombstones).

## Decision
Adopt **Option 3**. All buffers (`order_pool_`, `level_pool_`, `order_map_`, `bids_`, `asks_`) allocate their full capacity once at startup.

## Consequences
- **Positive:** Zero heap allocations on the hot path, `O(1)` BBO access (`back()`), `O(1)` FIFO unlink on cancel, `O(1)` pop when matching exhausts the best level, compact 32-bit indices, and handles arbitrary `int64_t` price ticks without fixed window limits.
- **Negative:** Bounded by configured `max_orders` and `max_levels` (orders exceeding capacity fail closed with `BookCapacityExceeded`); inserting/removing a deep non-BBO price level shifts contiguous 16-byte `LevelEntry` structs in `bids_`/`asks_` (fast in L1 cache for typical depth, monitored in Phase 3 profiling).
