# MicroExchange

A deterministic, event-sourced stock exchange built in **C++20** with a **React + TypeScript** retail-broker terminal.

> **Status:** Phase 0 (Repository Skeleton, CMake, CI, ADRs, and UI Scaffold). Full architecture diagrams, live screenshots, and reproducible benchmark tables will be added as each phase gate completes.

## Core Principles
- **Correctness > Durability > Security > Speed > Features**
- **Integer-only money & prices:** INR stored as `int64_t` paise (`1 INR = 100 paise`); prices stored as `int64_t` ticks.
- **Deterministic single-threaded symbol shards:** Pure `(state, command) -> (state', events)` matching with preallocated memory and lock-free ring buffers.
- **Event-sourced WAL + Double-Entry Ledger:** Every acknowledged order is durably journaled (`CRC32C` + group-commit `fsync`), with deterministic replay and conservation invariants.

## Repository Layout
```text
├── include/microexchange/   # Public C++ headers (core types, WAL, ledger, gateway)
├── src/                     # C++ implementation (core, app, gateway, wal, risk)
├── tests/                   # Unit, property-based, and chaos test suites
├── docs/
│   ├── adr/                 # Architecture Decision Records
│   └── learn/               # Phase-by-phase learning guides
├── ui/                      # React + TypeScript + Tailwind + Vite broker terminal
└── .github/workflows/       # CI pipelines (GCC/Clang, sanitizers, static analysis, UI)
```

## Quick Build (Phase 0)
```bash
# C++ Core (Linux / WSL2)
cmake --preset dev && cmake --build --preset dev && ctest --preset dev --output-on-failure

# UI
cd ui && npm install && npm run lint && npm run typecheck && npm run build
```
