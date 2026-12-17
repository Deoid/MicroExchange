# Phase 1 Learning Guide — Order Book, WAL Durability, Double-Entry Ledger & Ring Buffers

## 1. What We Built in Phase 1
Phase 1 implements the core deterministic trading engine:
- **Order Book (`OrderBook`, `SlabPool`, `FlatOrderMap`):** Preallocated price-time priority matching (`LIMIT`, `MARKET`, `CANCEL`) with intrusive FIFO queues and a naive `std::map` differential oracle verifying identical events across 25,000 random commands.
- **Write-Ahead Log (`WalWriter`, `crc32c`) & `microexchange_replay`:** Segmented binary journal with Castagnoli CRC32C checksums, `fdatasync`, torn-tail truncation on crash recovery, and deterministic replay producing exact `state_hash` and `trade_hash`.
- **Double-Entry Ledger (`Ledger`):** Pre-trade cash/share reservation (`available` -> `locked`), atomic trade settlement with price-improvement refunds, and continuous zero-sum conservation invariants.
- **Lock-Free `SpscRingBuffer` & Binary Wire Protocol:** Cache-line padded SPSC ring verified under ThreadSanitizer (`TSan`) and fixed-layout little-endian internal frames.

## 2. Why It Matters
- **Differential testing catches subtle edge cases:** Writing a simple `std::map` oracle and feeding both engines 25,000 random commands finds off-by-one priority bugs, cancel bugs, and BBO cache staleness immediately.
- **A matching engine without a WAL loses money on crash:** Acknowledging an order that sits only in RAM violates durability on `kill -9`. Journaling before ACK ensures every acknowledged order survives.
- **Conservation invariants catch accounting leaks early:** Checking `sum(cash_available + cash_locked) == constant` after every command makes it impossible for a partial-fill rounding or price-improvement bug to silently create or destroy rupees.

## 3. How It Works
- **Price-Time Priority with Zero Hot-Path `new`:** Orders live in a `SlabPool<OrderNode>` array. A `PriceLevel` stores `head_idx` and `tail_idx` indices into that pool. Bids are stored ascending so `best_bid` is `bids_.back()`, and asks are stored descending so `best_ask` is `asks_.back()`. When a buy matches the best ask level completely, `asks_.pop_back()` removes it in `O(1)`.
- **Pre-Trade Reservation & Price Improvement:** If a buyer places a limit buy for 10 shares at ₹105 (`₹1,050` locked) and matches a resting ask at ₹100 (`₹1,000` trade), the ledger deducts `₹1,050` from `buyer.cash_locked`, credits `₹1,000` to `seller.cash_available`, and refunds `₹50` to `buyer.cash_available`. Net cash change across the system: `-1050 + 1000 + 50 = 0`.
- **SPSC Cache-Line Isolation:** `head_` and `tail_` sit on separate 64-byte cache lines (`alignas(64)`) and cache the remote index (`cached_tail_`, `cached_head_`) so producer and consumer cores rarely invalidate each other's cache lines.

## 4. Common Pitfalls
1. **Tombstone buildup in open-addressed hash maps:** Simple deletion using a `TOMBSTONE` marker causes probe chains to lengthen over millions of insert/cancel cycles. Backward-shift deletion keeps probe distances short without ever needing a rehash.
2. **Self-trade pointer aliasing in ledger settlement:** Fetching `buyer = accounts[id]` and `seller = accounts[id]` and modifying local copies overwrites one update if `buyer_id == seller_id`. Mutating `Account&` references directly keeps self-trades zero-sum.
3. **Forgetting `fsync` on the parent directory:** Creating `wal-000002.seg` and calling `fdatasync(fd)` syncs the file's data, not the directory entry mapping the filename to its inode! Syncing the directory on segment creation ensures the file itself survives power loss.

## 5. Active-Recall Questions (Check Yourself)
1. **Why are `bids_` sorted ascending and `asks_` sorted descending in `OrderBook`?**
   <details><summary>Answer</summary>So that both the best bid and the best ask sit at `.back()` of their respective contiguous vectors. Reading BBO is `O(1)` and exhausting the top level during matching uses `pop_back()` with zero element shifting.</details>

2. **How does backward-shift deletion in `FlatOrderMap` avoid tombstones?**
   <details><summary>Answer</summary>When erasing a bucket at `hole`, it scans subsequent occupied buckets in the cluster and shifts back any entry whose natural home slot allows it to sit closer to `hole`, leaving an empty slot at the end of the cluster.</details>

3. **What happens if `SIGKILL` (`kill -9`) interrupts a write halfway through appending a WAL frame?**
   <details><summary>Answer</summary>On restart, `WalWriter::recover_and_truncate` detects the incomplete frame length or CRC32C mismatch at the tail of the final segment and calls `truncate()` back to the end of the last valid record. Because the client is only ACKed after `fdatasync`, no acknowledged order is lost.</details>

4. **How does the double-entry ledger maintain exact cash conservation when a Buy Limit at ₹105 fills against a Sell Limit at ₹100?**
   <details><summary>Answer</summary>At order entry, `₹105 × qty` moves from `cash_available` to `cash_locked`. At trade settlement, `₹100 × qty` goes to `seller.cash_available`, the `₹5 × qty` price improvement returns to `buyer.cash_available`, and `₹105 × qty` leaves `buyer.cash_locked`—summing to zero net change.</details>

5. **Why does `SpscRingBuffer` store `cached_tail_` in the producer and `cached_head_` in the consumer?**
   <details><summary>Answer</summary>So the producer only loads the atomic `tail_` (`memory_order_acquire`) when its local cached copy indicates the ring appears full, avoiding cross-core cache-coherency traffic on every push.</details>
