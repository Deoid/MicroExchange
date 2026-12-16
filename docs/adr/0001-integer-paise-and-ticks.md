# ADR-0001: Integer Paise and Price Ticks Instead of Floating-Point

- **Status:** Accepted
- **Date:** 2026-12-10

## Context
A financial exchange settles cash and tracks discrete share prices. IEEE-754 binary floating-point (`float`, `double`) cannot represent base-10 fractions such as `0.10` INR or `0.05` INR tick increments exactly (`0.1 + 0.2 != 0.3`). Over millions of trades, rounding drift breaks double-entry conservation invariants and causes non-deterministic order matching across compilers or CPU flags.

## Options Considered
1. **`double` / `float` with epsilon comparisons:** Fast hardware math, but fails exact decimal representation, introduces platform-dependent rounding, and undermines conservation invariants.
2. **Arbitrary-precision decimal library (e.g., Boost.Multiprecision / `decimal128`):** Exact base-10 arithmetic, but introduces heap allocations or multi-word software arithmetic on the hot path.
3. **64-bit signed integers (`int64_t` paise and `int64_t` price ticks):** Exact integer arithmetic, single-cycle CPU operations, deterministic across platforms, and easily bounded via checked multiplication.

## Decision
Represent all monetary values in INR **paise** (`int64_t`, `1 INR = 100 paise`) and all order prices in discrete **price ticks** (`int64_t`, where `price_paise = ticks * tick_size_paise`). Enforce compile-time `static_assert(std::is_integral_v<...>)` checks and never allow `float` or `double` in the core matching, risk, or ledger code.

## Consequences
- **Positive:** Exact conservation of cash (`sum(available + locked) == constant`), deterministic matching, zero floating-point drift, and fast register-width integer operations.
- **Negative:** All price/notional math must guard explicitly against 64-bit signed integer overflow (`checked_notional`), and external JSON edge APIs must parse decimal strings or integer paise without passing through `double`.
