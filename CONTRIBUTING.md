# Contributing to MicroExchange

## Engineering Principles
1. **Priority order:** `CORRECTNESS > DURABILITY > SECURITY > SPEED > FEATURES`.
2. **No floating point in the core:** Represent all INR amounts in integer paise (`int64_t`) and prices in integer ticks (`int64_t`).
3. **Hot-path discipline:** No heap allocations, no locks, no exceptions, no virtual dispatch, no `iostream`, and no wall-clock/RNG calls inside the matching loop.
4. **Evidence over claims:** Every performance number in docs must come from a benchmark run with a reproducible command.

## Commit Convention
Use [Conventional Commits](https://www.conventionalcommits.org/):
- `feat:` — new capability
- `fix:` — bug fix
- `test:` — unit, property, fuzz, or chaos tests
- `perf:` — measured performance optimization
- `docs:` — documentation, ADRs, or phase learning guides
- `chore:` — build, CI, or repository maintenance

## Architecture Decision Records (ADRs)
When a design choice involves non-trivial trade-offs, add a numbered ADR under `docs/adr/` using `docs/adr/0000-template.md`.

## Local Build & Test (WSL2 / Linux)
```bash
cmake --preset dev
cmake --build --preset dev
ctest --preset dev --output-on-failure
```

## UI Checks
```bash
cd ui
npm ci
npm run lint
npm run typecheck
npm run build
```
