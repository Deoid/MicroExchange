#pragma once

#include "microexchange/core/events.hpp"
#include "microexchange/core/flat_order_map.hpp"
#include "microexchange/core/slab_pool.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace microexchange::core {

struct BookLevelView {
    PriceTicks price_ticks{0};
    Qty total_qty{0};
    std::uint32_t order_count{0};
};

struct OrderBookConfig {
    SymbolId symbol_id{1};
    Paise tick_size_paise{5};   // 0.05 INR default tick
    Qty lot_size{1};
    std::size_t max_orders{65536};
    std::size_t max_levels{16384};
};

/// Single-threaded deterministic price-time priority order book.
/// - Zero heap allocations after construction.
/// - Preallocated slab pools for orders and price levels.
/// - Intrusive doubly-linked FIFO queue per price level.
/// - O(1) order cancel via preallocated open-addressed OrderId map.
/// - Contiguous sorted level arrays with best bid/ask at the tail (.back())
///   for O(1) BBO reads and cache-friendly top-of-book matching.
class OrderBook {
public:
    explicit OrderBook(OrderBookConfig config);

    /// Deterministic pure state transition for one sequenced command.
    void process(const OrderCommand& cmd, MatchEventBuffer& out_events) noexcept;

    [[nodiscard]] std::optional<PriceTicks> best_bid() const noexcept { return best_bid_; }
    [[nodiscard]] std::optional<PriceTicks> best_ask() const noexcept { return best_ask_; }
    [[nodiscard]] SymbolState state() const noexcept { return state_; }
    [[nodiscard]] SymbolId symbol_id() const noexcept { return config_.symbol_id; }
    [[nodiscard]] Paise tick_size_paise() const noexcept { return config_.tick_size_paise; }
    [[nodiscard]] std::size_t active_order_count() const noexcept { return order_map_.size(); }
    [[nodiscard]] std::size_t bid_level_count() const noexcept { return bids_.size(); }
    [[nodiscard]] std::size_t ask_level_count() const noexcept { return asks_.size(); }

    /// Populate top-N L2 depth (best-to-worst) into caller-owned vectors.
    void snapshot_l2(std::size_t depth,
                     std::vector<BookLevelView>& out_bids,
                     std::vector<BookLevelView>& out_asks) const;

    /// Compute FNV-1a 64-bit deterministic hash over all active resting orders in price-time order.
    [[nodiscard]] std::uint64_t state_hash() const noexcept;

    /// Verify internal structural invariants (sorted levels, non-crossed BBO, FIFO totals).
    [[nodiscard]] bool verify_invariants() const noexcept;

private:
    struct OrderNode {
        OrderId order_id{0};
        AccountId account_id{0};
        PriceTicks price_ticks{0};
        Qty leaves_qty{0};
        Side side{Side::Buy};
        std::uint32_t level_idx{kNullIndex};
        std::uint32_t prev_idx{kNullIndex};
        std::uint32_t next_idx{kNullIndex};
    };

    struct PriceLevel {
        PriceTicks price_ticks{0};
        Qty total_qty{0};
        std::uint32_t head_idx{kNullIndex};
        std::uint32_t tail_idx{kNullIndex};
        std::uint32_t order_count{0};
    };

    struct LevelEntry {
        PriceTicks price_ticks{0};
        std::uint32_t level_idx{kNullIndex};
    };

    void handle_new_order(const OrderCommand& cmd, MatchEventBuffer& out_events) noexcept;
    void handle_cancel_order(const OrderCommand& cmd, MatchEventBuffer& out_events) noexcept;
    void handle_set_state(const OrderCommand& cmd, MatchEventBuffer& out_events) noexcept;

    void match_buy(const OrderCommand& cmd, Qty& remaining, MatchEventBuffer& out_events) noexcept;
    void match_sell(const OrderCommand& cmd, Qty& remaining, MatchEventBuffer& out_events) noexcept;

    bool insert_resting_order(const OrderCommand& cmd, Qty remaining) noexcept;
    void unlink_order(std::uint32_t order_idx) noexcept;
    void remove_level_entry(Side side, PriceTicks price_ticks) noexcept;
    void refresh_bbo() noexcept;

    static void emit_reject(const OrderCommand& cmd,
                            RejectReason reason,
                            MatchEventBuffer& out_events) noexcept;

    OrderBookConfig config_;
    SymbolState state_{SymbolState::Open};
    std::optional<PriceTicks> best_bid_{std::nullopt};
    std::optional<PriceTicks> best_ask_{std::nullopt};

    SlabPool<OrderNode> order_pool_;
    SlabPool<PriceLevel> level_pool_;
    FlatOrderMap order_map_;

    // Bids stored ascending (best bid = bids_.back()).
    // Asks stored descending (best ask = asks_.back()).
    std::vector<LevelEntry> bids_;
    std::vector<LevelEntry> asks_;
};

}  // namespace microexchange::core
