#include "microexchange/engine/exchange_engine.hpp"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <random>
#include <string>

using namespace microexchange::core;
using namespace microexchange::engine;
using namespace microexchange::ledger;
using namespace microexchange::wal;

int main(int argc, char** argv) {
    if (argc < 4) {
        std::cerr << "Usage: microexchange_kill9_driver <run|verify> <wal_dir> <ack_file> [count]\n";
        return 2;
    }

    const std::string mode = argv[1];
    const std::filesystem::path wal_dir = argv[2];
    const std::filesystem::path ack_file = argv[3];
    const std::size_t count = (argc > 4) ? std::stoull(argv[4]) : 50000ULL;

    if (mode == "run") {
        std::filesystem::create_directories(wal_dir);
        EngineConfig cfg{};
        cfg.wal_dir = wal_dir;
        cfg.wal_durability = DurabilityMode::SyncEveryBatch;
        cfg.continuous_invariant_checks = true;

        ExchangeEngine engine(cfg);
        std::string err;
        const bool has_existing = std::filesystem::exists(wal_dir / "wal-000001.seg");
        if (has_existing) {
            ReplaySummary sum{};
            if (!engine.recover_and_open(sum)) {
                std::cerr << "Recovery failed: " << sum.error << "\n";
                return 1;
            }
        } else {
            if (!engine.init(err)) {
                std::cerr << "Init failed: " << err << "\n";
                return 1;
            }
            SymbolSpec s{};
            s.symbol_id = 1;
            s.tick_size_paise = 5;
            s.lot_size = 1;
            s.reference_ticks = 2000;
            s.lower_band_ticks = 1600;
            s.upper_band_ticks = 2400;
            std::strncpy(s.ticker, "MICRO", sizeof(s.ticker) - 1);
            if (!engine.register_symbol(s, err)) {
                std::cerr << err << "\n";
                return 1;
            }
            for (AccountId acc = 1; acc <= 8; ++acc) {
                if (!engine.create_account(acc, inr_to_paise(10000000), err) ||
                    !engine.credit_shares(acc, 1, 100000, err)) {
                    std::cerr << err << "\n";
                    return 1;
                }
            }
        }

        std::cout << "READY\n" << std::flush;

        std::ofstream ack_out(ack_file, std::ios::app);
        std::mt19937_64 rng(9001 + engine.last_seq_id());
        MatchEventBuffer events;
        OrderId oid = engine.last_seq_id() + 1;

        for (std::size_t i = 0; i < count; ++i) {
            OrderCommand cmd{};
            cmd.timestamp_ns = (engine.last_seq_id() + 1) * 1000ULL;
            cmd.symbol_id = 1;
            cmd.account_id = 1 + (rng() % 8);
            cmd.order_id = oid++;
            cmd.type = CommandType::NewOrder;
            cmd.order_type = OrderType::Limit;
            cmd.side = (rng() % 2 == 0) ? Side::Buy : Side::Sell;
            cmd.price_ticks = static_cast<PriceTicks>(1985 + (rng() % 31));
            cmd.qty = static_cast<Qty>(1 + (rng() % 15));

            if (!engine.submit(cmd, events, err)) {
                std::cerr << "Submit failed: " << err << "\n";
                return 1;
            }
            // Only write ACK after engine.submit() has durably fsynced WAL
            ack_out << engine.last_seq_id() << "\n";
            ack_out.flush();
        }
        engine.shutdown();
        return 0;
    }

    if (mode == "verify") {
        EngineConfig cfg{};
        cfg.wal_dir = wal_dir;
        cfg.enable_wal = false;
        cfg.continuous_invariant_checks = true;
        ExchangeEngine engine(cfg);
        ReplaySummary sum{};
        if (!engine.recover_and_open(sum) || !sum.ok || !sum.invariants_ok) {
            std::cerr << "Verify recovery failed: " << sum.error << "\n";
            return 1;
        }

        std::ifstream ack_in(ack_file);
        SeqId max_ack_seq = 0;
        SeqId ack_count = 0;
        SeqId seq = 0;
        while (ack_in >> seq) {
            ++ack_count;
            if (seq > max_ack_seq) {
                max_ack_seq = seq;
            }
        }

        if (engine.last_seq_id() < max_ack_seq || sum.commands_replayed < ack_count) {
            std::cerr << "LOST ACKNOWLEDGED ORDER! max_ack_seq=" << max_ack_seq
                      << " recovered_last_seq=" << engine.last_seq_id()
                      << " ack_count=" << ack_count
                      << " replayed=" << sum.commands_replayed << "\n";
            return 1;
        }

        const auto replay = ExchangeEngine::replay_wal_from_zero(wal_dir, true);
        if (!replay.ok || replay.state_hash != sum.state_hash ||
            replay.trade_hash != sum.trade_hash) {
            std::cerr << "Replay hash mismatch!\n";
            return 1;
        }

        std::cout << "VERIFY_OK acked_orders=" << ack_count
                  << " max_ack_seq=" << max_ack_seq
                  << " recovered_seq=" << engine.last_seq_id()
                  << " truncated_bytes=" << sum.truncated_tail_bytes
                  << " trades=" << sum.total_trades
                  << " state_hash=0x" << std::hex << std::setw(16) << std::setfill('0')
                  << sum.state_hash << std::dec << "\n";
        return 0;
    }

    return 2;
}
