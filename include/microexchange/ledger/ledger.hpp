#pragma once

#include "microexchange/core/events.hpp"
#include "microexchange/core/types.hpp"

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace microexchange::ledger {

struct SymbolSpec {
    core::SymbolId symbol_id{0};
    core::Paise tick_size_paise{5};
    core::Qty lot_size{1};
    core::PriceTicks reference_ticks{20000};
    core::PriceTicks lower_band_ticks{16000};
    core::PriceTicks upper_band_ticks{24000};
    char ticker[16]{};
};

struct Position {
    core::Qty shares_available{0};
    core::Qty shares_locked{0};
    core::Paise total_buy_cost_paise{0};
    core::Qty total_bought_qty{0};
    core::Paise realized_pnl_paise{0};
};

struct Account {
    core::AccountId account_id{0};
    core::Paise cash_available{0};
    core::Paise cash_locked{0};
    std::unordered_map<core::SymbolId, Position> positions;
};

struct OrderReservation {
    core::AccountId account_id{0};
    core::SymbolId symbol_id{0};
    core::Side side{core::Side::Buy};
    core::Paise reserved_cash{0};
    core::Paise reserved_unit_paise{0};
    core::Qty reserved_shares{0};
};

/// Double-entry cash & share ledger with pre-trade reservation and conservation invariants.
class Ledger {
public:
    void create_account(core::AccountId account_id, core::Paise initial_cash_paise);
    void credit_shares(core::AccountId account_id, core::SymbolId symbol_id, core::Qty qty);

    /// Pre-trade risk & balance/position lock BEFORE matching.
    bool reserve_for_order(const core::OrderCommand& cmd,
                           const SymbolSpec& spec,
                           core::RejectReason& out_reject);

    /// Apply immutable matching events atomically to accounts and reservations.
    bool apply_events(const core::EngineEvent* events,
                      std::size_t count,
                      const SymbolSpec& spec);

    /// Release reservation manually (e.g., if engine failed to process).
    void release_reservation(core::OrderId order_id);

    [[nodiscard]] const Account* find_account(core::AccountId account_id) const noexcept;
    [[nodiscard]] std::vector<core::AccountId> account_ids() const;
    [[nodiscard]] std::size_t active_reservation_count() const noexcept {
        return reservations_.size();
    }

    /// Strict zero-sum conservation and non-negativity invariant check.
    [[nodiscard]] bool verify_invariants() const noexcept;

    /// Deterministic FNV-1a 64-bit hash over all account balances, positions, and reservations.
    [[nodiscard]] std::uint64_t state_hash() const noexcept;

private:
    std::unordered_map<core::AccountId, Account> accounts_;
    std::unordered_map<core::OrderId, OrderReservation> reservations_;
    core::Paise total_deposited_cash_paise_{0};
    std::unordered_map<core::SymbolId, core::Qty> total_deposited_shares_;
};

}  // namespace microexchange::ledger
