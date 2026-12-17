#include "microexchange/engine/exchange_engine.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <random>
#include <string>
#include <vector>

namespace {

using namespace microexchange::core;
using namespace microexchange::engine;
using namespace microexchange::ledger;
using namespace microexchange::wal;

void run_profile(const char* label, DurabilityMode mode, bool enable_wal, std::size_t count) {
    const auto dir = std::filesystem::temp_directory_path() / "microexchange_load_bench";
    std::filesystem::remove_all(dir);

    EngineConfig cfg{};
    cfg.wal_dir = dir;
    cfg.enable_wal = enable_wal;
    cfg.wal_durability = mode;
    cfg.continuous_invariant_checks = false;  // Hot-path benchmark; verified once at end

    ExchangeEngine engine(cfg);
    std::string err;
    if (!engine.init(err)) {
        std::cerr << "Init failed: " << err << "\n";
        return;
    }

    SymbolSpec spec{};
    spec.symbol_id = 1;
    spec.tick_size_paise = 5;
    spec.lot_size = 1;
    spec.reference_ticks = 20000;
    spec.lower_band_ticks = 16000;
    spec.upper_band_ticks = 24000;
    std::strncpy(spec.ticker, "MICRO", sizeof(spec.ticker) - 1);
    if (!engine.register_symbol(spec, err)) {
        std::cerr << err << "\n";
        return;
    }

    for (AccountId acc = 1; acc <= 16; ++acc) {
        (void)engine.create_account(acc, inr_to_paise(100000000), err);
        (void)engine.credit_shares(acc, 1, 1000000, err);
    }

    std::mt19937_64 rng(42);
    std::vector<std::uint64_t> latencies_ns;
    latencies_ns.reserve(count);
    MatchEventBuffer events;

    const auto t0 = std::chrono::steady_clock::now();
    for (std::size_t i = 0; i < count; ++i) {
        OrderCommand cmd{};
        cmd.timestamp_ns = static_cast<TimestampNs>(i + 1) * 1000ULL;
        cmd.symbol_id = 1;
        cmd.account_id = 1 + (rng() % 16);
        cmd.order_id = static_cast<OrderId>(i + 1);
        cmd.type = CommandType::NewOrder;
        cmd.order_type = OrderType::Limit;
        cmd.side = (rng() % 2 == 0) ? Side::Buy : Side::Sell;
        cmd.price_ticks = static_cast<PriceTicks>(19980 + (rng() % 41));
        cmd.qty = static_cast<Qty>(1 + (rng() % 10));

        const auto op_start = std::chrono::steady_clock::now();
        if (!engine.submit(cmd, events, err)) {
            std::cerr << "Submit failed: " << err << "\n";
            return;
        }
        const auto op_end = std::chrono::steady_clock::now();
        latencies_ns.push_back(static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(op_end - op_start).count()));
    }
    const auto t1 = std::chrono::steady_clock::now();

    const double elapsed_s =
        std::chrono::duration_cast<std::chrono::duration<double>>(t1 - t0).count();
    const double ops_per_sec = static_cast<double>(count) / elapsed_s;

    std::sort(latencies_ns.begin(), latencies_ns.end());
    auto pct = [&](double p) -> std::uint64_t {
        const auto idx = static_cast<std::size_t>(p * static_cast<double>(latencies_ns.size() - 1));
        return latencies_ns[idx];
    };

    const bool inv_ok = engine.verify_all_invariants();
    std::cout << label << " | orders=" << count
              << " | trades=" << engine.total_trades()
              << " | throughput=" << std::fixed << std::setprecision(0) << ops_per_sec << " orders/s"
              << " | p50=" << pct(0.50) << "ns"
              << " | p99=" << pct(0.99) << "ns"
              << " | p99.9=" << pct(0.999) << "ns"
              << " | invariants=" << (inv_ok ? "OK" : "FAIL") << "\n";

    engine.shutdown();
    std::filesystem::remove_all(dir);
}

}  // namespace

int main(int argc, char** argv) {
    const std::size_t in_mem_count = (argc > 1) ? std::stoull(argv[1]) : 100000ULL;
    const std::size_t wal_sync_count = (argc > 2) ? std::stoull(argv[2]) : 2000ULL;

    run_profile("InMemoryEngine (no WAL)", DurabilityMode::AsyncNoSync, false, in_mem_count);
    run_profile("WAL Buffered (AsyncNoSync)", DurabilityMode::AsyncNoSync, true, in_mem_count);
    run_profile("WAL Durable (SyncEveryOrder)", DurabilityMode::SyncEveryBatch, true, wal_sync_count);
    return 0;
}
