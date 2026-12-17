#pragma once

#include "microexchange/core/events.hpp"
#include "microexchange/core/order_book.hpp"
#include "microexchange/ledger/ledger.hpp"
#include "microexchange/wal/wal.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace microexchange::engine {

struct EngineConfig {
    std::filesystem::path wal_dir;
    wal::DurabilityMode wal_durability{wal::DurabilityMode::GroupCommit};
    std::size_t wal_max_segment_bytes{64ULL * 1024ULL * 1024ULL};
    std::size_t max_orders_per_symbol{65536};
    std::size_t max_levels_per_symbol{16384};
    bool enable_wal{true};
    bool continuous_invariant_checks{true};
};

struct ReplaySummary {
    bool ok{false};
    std::uint64_t records_replayed{0};
    std::uint64_t commands_replayed{0};
    std::uint64_t total_trades{0};
    std::size_t open_orders{0};
    std::size_t truncated_tail_bytes{0};
    bool invariants_ok{false};
    std::uint64_t state_hash{0};
    std::uint64_t trade_hash{0};
    std::string error;
};

/// Deterministic, event-sourced exchange engine coordinating symbol-sharded order books,
/// double-entry ledger, and write-ahead log durability.
class ExchangeEngine {
public:
    explicit ExchangeEngine(EngineConfig config);

    bool init(std::string& out_error);
    bool recover_and_open(ReplaySummary& out_summary);

    bool register_symbol(const ledger::SymbolSpec& spec, std::string& out_error);
    bool create_account(core::AccountId account_id,
                        core::Paise initial_cash_paise,
                        std::string& out_error);
    bool credit_shares(core::AccountId account_id,
                       core::SymbolId symbol_id,
                       core::Qty qty,
                       std::string& out_error);

    /// Assign sequence, durably journal command to WAL, and execute deterministic transition.
    bool submit(core::OrderCommand cmd,
                core::MatchEventBuffer& out_events,
                std::string& out_error);

    [[nodiscard]] const core::OrderBook* find_book(core::SymbolId symbol_id) const noexcept;
    [[nodiscard]] const ledger::SymbolSpec* find_symbol(core::SymbolId symbol_id) const noexcept;
    [[nodiscard]] const ledger::SymbolSpec* find_symbol_by_ticker(const std::string& ticker) const noexcept;
    [[nodiscard]] std::vector<core::SymbolId> symbol_ids() const;
    [[nodiscard]] const ledger::Ledger& ledger() const noexcept { return ledger_; }
    [[nodiscard]] core::SeqId last_seq_id() const noexcept { return next_seq_id_ - 1; }
    [[nodiscard]] std::uint64_t total_trades() const noexcept { return total_trades_; }
    [[nodiscard]] std::uint64_t trade_hash() const noexcept { return trade_hash_; }
    [[nodiscard]] const std::vector<core::EngineEvent>& recent_trades() const noexcept {
        return recent_trades_;
    }

    [[nodiscard]] bool verify_all_invariants() const noexcept;
    [[nodiscard]] std::uint64_t state_hash() const noexcept;

    void shutdown() noexcept;

    /// Replay a WAL directory from genesis into a fresh engine without writing new WAL files.
    static ReplaySummary replay_wal_from_zero(const std::filesystem::path& wal_dir,
                                              bool verify_invariants = true);

private:
    void apply_symbol_seed(const ledger::SymbolSpec& spec);
    void apply_account_seed(core::AccountId account_id,
                            core::Paise cash_paise,
                            core::SymbolId symbol_id,
                            core::Qty shares);
    void apply_command_deterministic(const core::OrderCommand& cmd,
                                     core::MatchEventBuffer& out_events);

    EngineConfig config_;
    std::unordered_map<core::SymbolId, ledger::SymbolSpec> symbols_;
    std::unordered_map<core::SymbolId, std::unique_ptr<core::OrderBook>> books_;
    ledger::Ledger ledger_;
    std::unique_ptr<wal::WalWriter> wal_;

    core::SeqId next_seq_id_{1};
    std::uint64_t total_trades_{0};
    std::uint64_t trade_hash_{14695981039346656037ULL};
    std::vector<core::EngineEvent> recent_trades_;
};

}  // namespace microexchange::engine
