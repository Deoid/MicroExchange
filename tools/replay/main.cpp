#include "microexchange/engine/exchange_engine.hpp"

#include <iomanip>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "Usage: microexchange_replay <wal_dir>\n";
        return 2;
    }
    const std::string wal_dir = argv[1];
    const auto summary = microexchange::engine::ExchangeEngine::replay_wal_from_zero(wal_dir, true);
    if (!summary.ok) {
        std::cerr << "Replay failed: " << summary.error << "\n";
        return 1;
    }

    std::cout << "records_replayed=" << summary.records_replayed << "\n"
              << "commands_replayed=" << summary.commands_replayed << "\n"
              << "total_trades=" << summary.total_trades << "\n"
              << "open_orders=" << summary.open_orders << "\n"
              << "truncated_tail_bytes=" << summary.truncated_tail_bytes << "\n"
              << "invariants_ok=" << (summary.invariants_ok ? "true" : "false") << "\n"
              << "trade_hash=0x" << std::hex << std::setw(16) << std::setfill('0')
              << summary.trade_hash << std::dec << "\n"
              << "state_hash=0x" << std::hex << std::setw(16) << std::setfill('0')
              << summary.state_hash << std::dec << "\n";
    return 0;
}
