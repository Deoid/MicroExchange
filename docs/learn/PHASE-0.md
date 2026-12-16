# Phase 0 Learning Guide — Repository Foundation, Fixed-Point Money & Tooling

## 1. What We Built in Phase 0
Phase 0 lays down the engineering guardrails before writing a single line of matching logic:
- A C++20 CMake project (`CMakeLists.txt`, `CMakePresets.json`) compiled with strict warnings treated as errors (`-Wall -Wextra -Wpedantic -Werror -Wconversion`).
- Core domain types in `include/microexchange/core/types.hpp` representing INR in integer **paise** (`int64_t`) and prices in integer **ticks** (`int64_t`).
- Sanitizer presets (`asan-ubsan`, `tsan`), a GitHub Actions CI pipeline, Architecture Decision Records (`docs/adr/`), and the React + TypeScript broker terminal scaffold (`ui/`).

## 2. Why It Matters
In production trading systems, subtle bugs often come from **silent type conversions**, **floating-point rounding**, or **missing reproducibility** rather than obvious crashes:
- **Why integer paise?** In IEEE-754 binary floating point, `0.1 + 0.2` equals `0.30000000000000004`. In a ledger processing millions of trades, losing or creating even 1 paisa breaks the conservation invariant and fails regulatory audits.
- **Why `-Werror` and `-Wconversion`?** Implicitly narrowing a `uint64_t` order ID or an `int64_t` quantity to `int32_t` can silently wrap huge quantities into negative numbers. Turning warnings into errors catches these at compile time.
- **Why presets for ASan, UBSan, and TSan?** Memory corruption, signed integer overflow (undefined behavior in C++), and data races frequently pass normal debug runs and only blow up under load. Baking sanitizers into presets makes running them effortless from Day 1.

## 3. How It Works
- **Fixed-Point Representation:** `1 INR = 100 paise`. So `₹2,450.75` is stored strictly as `245075` (`Paise`). Every symbol also defines a discrete `tick_size_paise` (e.g., `5` paise = `₹0.05`), so prices are stored as integer `PriceTicks`.
- **Overflow-Checked Notional Math:** `checked_notional(unit_price_paise, qty, out)` checks `unit_price_paise > INT64_MAX / qty` *before* multiplying, because signed integer overflow in C++ is **Undefined Behavior (UB)**—the compiler is allowed to assume UB never happens and optimize away post-overflow checks!
- **Symbol-Sharded Architecture (ADR-0002):** Each matching thread owns its symbol's order book exclusively, eliminating locks from the hot path and guaranteeing deterministic replay.

## 4. Common Pitfalls
1. **Checking overflow *after* multiplying signed integers:** `int64_t x = a * b; if (x < 0)` is broken because signed overflow is UB and optimizers can delete the `if`. Always check *before* multiplying.
2. **Parsing JSON floats into paise with `double`:** Even if the engine uses `int64_t`, converting `"19.99"` via `std::stod("19.99") * 100` can yield `1998` if truncated instead of rounded, or fail for large numbers. Always parse decimal strings using integer arithmetic directly.
3. **Ignoring `-Wsign-conversion`:** Mixing `size_t` (unsigned) and `int64_t` (signed) in comparisons or index arithmetic causes wraparound bugs when negative values turn into huge unsigned numbers.

## 5. Active-Recall Questions (Check Yourself)
1. **Why is signed integer overflow (`int64_t * int64_t`) dangerous to check *after* the multiplication in C++?**
   <details><summary>Answer</summary>Signed integer overflow is Undefined Behavior in C++. The compiler may assume it never occurs and eliminate post-multiplication sanity checks during optimization. Always verify `a <= INT64_MAX / b` before multiplying.</details>

2. **How much monetary range does `int64_t` paise cover, and why is it plenty for an INR exchange?**
   <details><summary>Answer</summary>`INT64_MAX` is roughly `9.22 × 10^18` paise, which is `~9.22 × 10^16` INR (over 92 quadrillion rupees), far larger than global GDP, while still fitting in a single 64-bit CPU register.</details>

3. **Why does MicroExchange store prices in `PriceTicks` alongside `Paise`?**
   <details><summary>Answer</summary>Tick-size validation becomes trivial and price levels can map cleanly to integer array offsets or dense price ladders without division or rounding.</details>

4. **Why can't AddressSanitizer (ASan) and ThreadSanitizer (TSan) be enabled in the same binary?**
   <details><summary>Answer</summary>Both sanitizers replace memory allocators and intercept runtime shadow memory using incompatible mechanisms, so GCC/Clang disallow combining `-fsanitize=address` and `-fsanitize=thread`.</details>

5. **What is the core trade-off of single-threaded symbol-sharded matching (ADR-0002)?**
   <details><summary>Answer</summary>You give up multi-core parallelism *within a single symbol's book* in exchange for zero lock contention, cache locality, predictable tail latency, and completely deterministic replay.</details>
