#include "microexchange/core/order_book.hpp"

#include <algorithm>

namespace microexchange::core {

namespace {

constexpr std::uint64_t fnv1a_step(std::uint64_t hash, std::uint64_t value) noexcept {
    constexpr std::uint64_t kPrime = 1099511628211ULL;
    for (int shift = 0; shift < 64; shift += 8) {
        const auto byte = static_cast<std::uint8_t>((value >> shift) & 0xffULL);
        hash ^= byte;
        hash *= kPrime;
    }
    return hash;
}

}  // namespace

OrderBook::OrderBook(OrderBookConfig config)
    : config_(config),
      order_pool_(config.max_orders),
      level_pool_(config.max_levels),
      order_map_(config.max_orders) {
    bids_.reserve(config_.max_levels);
    asks_.reserve(config_.max_levels);
}

void OrderBook::process(const OrderCommand& cmd, MatchEventBuffer& out_events) noexcept {
    out_events.clear();
    if (cmd.symbol_id != config_.symbol_id) {
        emit_reject(cmd, RejectReason::UnknownSymbol, out_events);
        return;
    }

    switch (cmd.type) {
        case CommandType::NewOrder:
            handle_new_order(cmd, out_events);
            break;
        case CommandType::CancelOrder:
            handle_cancel_order(cmd, out_events);
            break;
        case CommandType::SetSymbolState:
            handle_set_state(cmd, out_events);
            break;
        case CommandType::ReplaceOrder:
            // Replace semantics are added in Phase 2.
            emit_reject(cmd, RejectReason::UnknownOrder, out_events);
            break;
    }
}

void OrderBook::handle_new_order(const OrderCommand& cmd, MatchEventBuffer& out_events) noexcept {
    if (state_ == SymbolState::Halted) {
        emit_reject(cmd, RejectReason::MarketHalted, out_events);
        return;
    }
    if (state_ == SymbolState::Closed || state_ == SymbolState::PreOpen) {
        emit_reject(cmd, RejectReason::MarketClosed, out_events);
        return;
    }
    if (cmd.qty <= 0) {
        emit_reject(cmd, RejectReason::InvalidQty, out_events);
        return;
    }
    if (config_.lot_size > 1 && (cmd.qty % config_.lot_size) != 0) {
        emit_reject(cmd, RejectReason::InvalidLotSize, out_events);
        return;
    }
    if (cmd.order_type != OrderType::Limit && cmd.order_type != OrderType::Market) {
        emit_reject(cmd, RejectReason::InvalidPrice, out_events);
        return;
    }
    if (cmd.order_type == OrderType::Limit && cmd.price_ticks <= 0) {
        emit_reject(cmd, RejectReason::InvalidPrice, out_events);
        return;
    }
    if (cmd.order_id == 0 || order_map_.find(cmd.order_id) != kNullIndex) {
        emit_reject(cmd, RejectReason::DuplicateOrderId, out_events);
        return;
    }
    if (cmd.order_type == OrderType::Limit &&
        (order_pool_.full() || level_pool_.full())) {
        emit_reject(cmd, RejectReason::BookCapacityExceeded, out_events);
        return;
    }

    EngineEvent accepted{};
    accepted.seq_id = cmd.seq_id;
    accepted.timestamp_ns = cmd.timestamp_ns;
    accepted.symbol_id = config_.symbol_id;
    accepted.type = EventType::OrderAccepted;
    accepted.order_id = cmd.order_id;
    accepted.account_id = cmd.account_id;
    accepted.side = cmd.side;
    accepted.price_ticks = cmd.price_ticks;
    accepted.qty = cmd.qty;
    accepted.leaves_qty = cmd.qty;
    out_events.push(accepted);

    Qty remaining = cmd.qty;
    if (cmd.side == Side::Buy) {
        match_buy(cmd, remaining, out_events);
    } else {
        match_sell(cmd, remaining, out_events);
    }

    if (remaining > 0) {
        if (cmd.order_type == OrderType::Limit) {
            (void)insert_resting_order(cmd, remaining);
        } else {
            EngineEvent canceled{};
            canceled.seq_id = cmd.seq_id;
            canceled.timestamp_ns = cmd.timestamp_ns;
            canceled.symbol_id = config_.symbol_id;
            canceled.type = EventType::OrderCanceled;
            canceled.order_id = cmd.order_id;
            canceled.account_id = cmd.account_id;
            canceled.side = cmd.side;
            canceled.price_ticks = cmd.price_ticks;
            canceled.qty = remaining;
            canceled.leaves_qty = 0;
            out_events.push(canceled);
        }
    }

    refresh_bbo();
}

void OrderBook::handle_cancel_order(const OrderCommand& cmd, MatchEventBuffer& out_events) noexcept {
    const std::uint32_t order_idx = order_map_.find(cmd.order_id);
    if (order_idx == kNullIndex) {
        emit_reject(cmd, RejectReason::UnknownOrder, out_events);
        return;
    }

    const OrderNode& node = order_pool_.get(order_idx);
    if (node.account_id != cmd.account_id) {
        emit_reject(cmd, RejectReason::UnknownOrder, out_events);
        return;
    }

    const Side side = node.side;
    const PriceTicks price_ticks = node.price_ticks;
    const Qty canceled_qty = node.leaves_qty;
    const std::uint32_t lvl_idx = node.level_idx;

    EngineEvent ev{};
    ev.seq_id = cmd.seq_id;
    ev.timestamp_ns = cmd.timestamp_ns;
    ev.symbol_id = config_.symbol_id;
    ev.type = EventType::OrderCanceled;
    ev.order_id = node.order_id;
    ev.account_id = node.account_id;
    ev.side = side;
    ev.price_ticks = price_ticks;
    ev.qty = canceled_qty;
    ev.leaves_qty = 0;
    out_events.push(ev);

    order_map_.erase(cmd.order_id);
    unlink_order(order_idx);
    order_pool_.deallocate(order_idx);

    if (level_pool_.get(lvl_idx).head_idx == kNullIndex) {
        remove_level_entry(side, price_ticks);
        level_pool_.deallocate(lvl_idx);
    }

    refresh_bbo();
}

void OrderBook::handle_set_state(const OrderCommand& cmd, MatchEventBuffer& out_events) noexcept {
    state_ = cmd.target_state;
    EngineEvent ev{};
    ev.seq_id = cmd.seq_id;
    ev.timestamp_ns = cmd.timestamp_ns;
    ev.symbol_id = config_.symbol_id;
    ev.type = EventType::SymbolStateChanged;
    ev.symbol_state = state_;
    ev.account_id = cmd.account_id;
    out_events.push(ev);
}

void OrderBook::match_buy(const OrderCommand& cmd, Qty& remaining, MatchEventBuffer& out_events) noexcept {
    while (remaining > 0 && !asks_.empty()) {
        const LevelEntry best = asks_.back();
        if (cmd.order_type == OrderType::Limit && best.price_ticks > cmd.price_ticks) {
            break;
        }
        if (cmd.order_type == OrderType::Market && cmd.price_ticks > 0 &&
            best.price_ticks > cmd.price_ticks) {
            break;
        }

        PriceLevel& level = level_pool_.get(best.level_idx);
        while (remaining > 0 && level.head_idx != kNullIndex) {
            const std::uint32_t maker_idx = level.head_idx;
            OrderNode& maker = order_pool_.get(maker_idx);
            const Qty fill_qty = std::min(remaining, maker.leaves_qty);

            remaining -= fill_qty;
            maker.leaves_qty -= fill_qty;
            level.total_qty -= fill_qty;

            EngineEvent trade{};
            trade.seq_id = cmd.seq_id;
            trade.timestamp_ns = cmd.timestamp_ns;
            trade.symbol_id = config_.symbol_id;
            trade.type = EventType::Trade;
            trade.order_id = cmd.order_id;
            trade.maker_order_id = maker.order_id;
            trade.account_id = cmd.account_id;
            trade.counter_account_id = maker.account_id;
            trade.side = Side::Buy;
            trade.price_ticks = maker.price_ticks;
            trade.qty = fill_qty;
            trade.leaves_qty = remaining;
            out_events.push(trade);

            if (maker.leaves_qty == 0) {
                const OrderId filled_id = maker.order_id;
                order_map_.erase(filled_id);
                unlink_order(maker_idx);
                order_pool_.deallocate(maker_idx);
            }
        }

        if (level.head_idx == kNullIndex) {
            asks_.pop_back();
            level_pool_.deallocate(best.level_idx);
        }
    }
}

void OrderBook::match_sell(const OrderCommand& cmd, Qty& remaining, MatchEventBuffer& out_events) noexcept {
    while (remaining > 0 && !bids_.empty()) {
        const LevelEntry best = bids_.back();
        if (cmd.order_type == OrderType::Limit && best.price_ticks < cmd.price_ticks) {
            break;
        }
        if (cmd.order_type == OrderType::Market && cmd.price_ticks > 0 &&
            best.price_ticks < cmd.price_ticks) {
            break;
        }

        PriceLevel& level = level_pool_.get(best.level_idx);
        while (remaining > 0 && level.head_idx != kNullIndex) {
            const std::uint32_t maker_idx = level.head_idx;
            OrderNode& maker = order_pool_.get(maker_idx);
            const Qty fill_qty = std::min(remaining, maker.leaves_qty);

            remaining -= fill_qty;
            maker.leaves_qty -= fill_qty;
            level.total_qty -= fill_qty;

            EngineEvent trade{};
            trade.seq_id = cmd.seq_id;
            trade.timestamp_ns = cmd.timestamp_ns;
            trade.symbol_id = config_.symbol_id;
            trade.type = EventType::Trade;
            trade.order_id = cmd.order_id;
            trade.maker_order_id = maker.order_id;
            trade.account_id = cmd.account_id;
            trade.counter_account_id = maker.account_id;
            trade.side = Side::Sell;
            trade.price_ticks = maker.price_ticks;
            trade.qty = fill_qty;
            trade.leaves_qty = remaining;
            out_events.push(trade);

            if (maker.leaves_qty == 0) {
                const OrderId filled_id = maker.order_id;
                order_map_.erase(filled_id);
                unlink_order(maker_idx);
                order_pool_.deallocate(maker_idx);
            }
        }

        if (level.head_idx == kNullIndex) {
            bids_.pop_back();
            level_pool_.deallocate(best.level_idx);
        }
    }
}

bool OrderBook::insert_resting_order(const OrderCommand& cmd, Qty remaining) noexcept {
    const std::uint32_t order_idx = order_pool_.allocate();
    if (order_idx == kNullIndex) {
        return false;
    }

    auto& vec = (cmd.side == Side::Buy) ? bids_ : asks_;
    auto cmp = (cmd.side == Side::Buy)
                   ? [](const LevelEntry& e, PriceTicks p) { return e.price_ticks < p; }
                   : [](const LevelEntry& e, PriceTicks p) { return e.price_ticks > p; };
    auto it = std::lower_bound(vec.begin(), vec.end(), cmd.price_ticks, cmp);

    std::uint32_t lvl_idx = kNullIndex;
    if (it != vec.end() && it->price_ticks == cmd.price_ticks) {
        lvl_idx = it->level_idx;
    } else {
        if (vec.size() >= config_.max_levels) {
            order_pool_.deallocate(order_idx);
            return false;
        }
        lvl_idx = level_pool_.allocate();
        if (lvl_idx == kNullIndex) {
            order_pool_.deallocate(order_idx);
            return false;
        }
        PriceLevel& new_lvl = level_pool_.get(lvl_idx);
        new_lvl.price_ticks = cmd.price_ticks;
        new_lvl.total_qty = 0;
        new_lvl.head_idx = kNullIndex;
        new_lvl.tail_idx = kNullIndex;
        new_lvl.order_count = 0;
        vec.insert(it, LevelEntry{cmd.price_ticks, lvl_idx});
    }

    OrderNode& node = order_pool_.get(order_idx);
    node.order_id = cmd.order_id;
    node.account_id = cmd.account_id;
    node.price_ticks = cmd.price_ticks;
    node.leaves_qty = remaining;
    node.side = cmd.side;
    node.level_idx = lvl_idx;
    node.prev_idx = kNullIndex;
    node.next_idx = kNullIndex;

    PriceLevel& level = level_pool_.get(lvl_idx);
    if (level.tail_idx == kNullIndex) {
        level.head_idx = order_idx;
        level.tail_idx = order_idx;
    } else {
        OrderNode& prev_tail = order_pool_.get(level.tail_idx);
        prev_tail.next_idx = order_idx;
        node.prev_idx = level.tail_idx;
        level.tail_idx = order_idx;
    }
    level.total_qty += remaining;
    ++level.order_count;

    (void)order_map_.insert(cmd.order_id, order_idx);
    return true;
}

void OrderBook::unlink_order(std::uint32_t order_idx) noexcept {
    const OrderNode& node = order_pool_.get(order_idx);
    PriceLevel& level = level_pool_.get(node.level_idx);

    if (node.prev_idx != kNullIndex) {
        order_pool_.get(node.prev_idx).next_idx = node.next_idx;
    } else {
        level.head_idx = node.next_idx;
    }

    if (node.next_idx != kNullIndex) {
        order_pool_.get(node.next_idx).prev_idx = node.prev_idx;
    } else {
        level.tail_idx = node.prev_idx;
    }

    // Note: during matching, level.total_qty was already decremented by fill_qty.
    // During cancel, node.leaves_qty is still non-zero and must be subtracted.
    if (node.leaves_qty > 0) {
        level.total_qty -= node.leaves_qty;
    }
    --level.order_count;
}

void OrderBook::remove_level_entry(Side side, PriceTicks price_ticks) noexcept {
    auto& vec = (side == Side::Buy) ? bids_ : asks_;
    auto cmp = (side == Side::Buy)
                   ? [](const LevelEntry& e, PriceTicks p) { return e.price_ticks < p; }
                   : [](const LevelEntry& e, PriceTicks p) { return e.price_ticks > p; };
    auto it = std::lower_bound(vec.begin(), vec.end(), price_ticks, cmp);
    if (it != vec.end() && it->price_ticks == price_ticks) {
        vec.erase(it);
    }
}

void OrderBook::refresh_bbo() noexcept {
    best_bid_ = bids_.empty() ? std::nullopt : std::optional<PriceTicks>{bids_.back().price_ticks};
    best_ask_ = asks_.empty() ? std::nullopt : std::optional<PriceTicks>{asks_.back().price_ticks};
}

void OrderBook::emit_reject(const OrderCommand& cmd,
                            RejectReason reason,
                            MatchEventBuffer& out_events) noexcept {
    EngineEvent ev{};
    ev.seq_id = cmd.seq_id;
    ev.timestamp_ns = cmd.timestamp_ns;
    ev.symbol_id = cmd.symbol_id;
    ev.type = EventType::OrderRejected;
    ev.reject_reason = reason;
    ev.order_id = cmd.order_id;
    ev.account_id = cmd.account_id;
    ev.side = cmd.side;
    ev.price_ticks = cmd.price_ticks;
    ev.qty = cmd.qty;
    ev.leaves_qty = 0;
    out_events.push(ev);
}

void OrderBook::snapshot_l2(std::size_t depth,
                            std::vector<BookLevelView>& out_bids,
                            std::vector<BookLevelView>& out_asks) const {
    out_bids.clear();
    out_asks.clear();

    const std::size_t bid_n = std::min(depth, bids_.size());
    out_bids.reserve(bid_n);
    for (std::size_t i = 0; i < bid_n; ++i) {
        const auto& entry = bids_[bids_.size() - 1 - i];
        const auto& lvl = level_pool_.get(entry.level_idx);
        out_bids.push_back(BookLevelView{lvl.price_ticks, lvl.total_qty, lvl.order_count});
    }

    const std::size_t ask_n = std::min(depth, asks_.size());
    out_asks.reserve(ask_n);
    for (std::size_t i = 0; i < ask_n; ++i) {
        const auto& entry = asks_[asks_.size() - 1 - i];
        const auto& lvl = level_pool_.get(entry.level_idx);
        out_asks.push_back(BookLevelView{lvl.price_ticks, lvl.total_qty, lvl.order_count});
    }
}

std::uint64_t OrderBook::state_hash() const noexcept {
    std::uint64_t h = 14695981039346656037ULL;
    h = fnv1a_step(h, static_cast<std::uint64_t>(config_.symbol_id));
    h = fnv1a_step(h, static_cast<std::uint64_t>(state_));
    h = fnv1a_step(h, bids_.size());
    for (auto it = bids_.rbegin(); it != bids_.rend(); ++it) {
        const auto& lvl = level_pool_.get(it->level_idx);
        h = fnv1a_step(h, static_cast<std::uint64_t>(lvl.price_ticks));
        h = fnv1a_step(h, static_cast<std::uint64_t>(lvl.total_qty));
        std::uint32_t cur = lvl.head_idx;
        while (cur != kNullIndex) {
            const auto& ord = order_pool_.get(cur);
            h = fnv1a_step(h, ord.order_id);
            h = fnv1a_step(h, ord.account_id);
            h = fnv1a_step(h, static_cast<std::uint64_t>(ord.leaves_qty));
            cur = ord.next_idx;
        }
    }
    h = fnv1a_step(h, asks_.size());
    for (auto it = asks_.rbegin(); it != asks_.rend(); ++it) {
        const auto& lvl = level_pool_.get(it->level_idx);
        h = fnv1a_step(h, static_cast<std::uint64_t>(lvl.price_ticks));
        h = fnv1a_step(h, static_cast<std::uint64_t>(lvl.total_qty));
        std::uint32_t cur = lvl.head_idx;
        while (cur != kNullIndex) {
            const auto& ord = order_pool_.get(cur);
            h = fnv1a_step(h, ord.order_id);
            h = fnv1a_step(h, ord.account_id);
            h = fnv1a_step(h, static_cast<std::uint64_t>(ord.leaves_qty));
            cur = ord.next_idx;
        }
    }
    return h;
}

bool OrderBook::verify_invariants() const noexcept {
    if (best_bid_.has_value() != !bids_.empty()) {
        return false;
    }
    if (best_ask_.has_value() != !asks_.empty()) {
        return false;
    }
    if (best_bid_.has_value() && *best_bid_ != bids_.back().price_ticks) {
        return false;
    }
    if (best_ask_.has_value() && *best_ask_ != asks_.back().price_ticks) {
        return false;
    }
    if (best_bid_.has_value() && best_ask_.has_value() && *best_bid_ >= *best_ask_) {
        return false;  // Crossed book invariant violated
    }

    std::size_t total_orders = 0;
    for (std::size_t i = 0; i < bids_.size(); ++i) {
        if (i > 0 && bids_[i - 1].price_ticks >= bids_[i].price_ticks) {
            return false;
        }
        const auto& lvl = level_pool_.get(bids_[i].level_idx);
        if (lvl.price_ticks != bids_[i].price_ticks || lvl.total_qty <= 0 || lvl.order_count == 0) {
            return false;
        }
        Qty sum = 0;
        std::uint32_t cnt = 0;
        std::uint32_t cur = lvl.head_idx;
        std::uint32_t prev = kNullIndex;
        while (cur != kNullIndex) {
            const auto& ord = order_pool_.get(cur);
            if (ord.prev_idx != prev || ord.leaves_qty <= 0 || ord.side != Side::Buy ||
                ord.price_ticks != lvl.price_ticks ||
                order_map_.find(ord.order_id) != cur) {
                return false;
            }
            sum += ord.leaves_qty;
            ++cnt;
            prev = cur;
            cur = ord.next_idx;
        }
        if (prev != lvl.tail_idx || sum != lvl.total_qty || cnt != lvl.order_count) {
            return false;
        }
        total_orders += cnt;
    }

    for (std::size_t i = 0; i < asks_.size(); ++i) {
        if (i > 0 && asks_[i - 1].price_ticks <= asks_[i].price_ticks) {
            return false;
        }
        const auto& lvl = level_pool_.get(asks_[i].level_idx);
        if (lvl.price_ticks != asks_[i].price_ticks || lvl.total_qty <= 0 || lvl.order_count == 0) {
            return false;
        }
        Qty sum = 0;
        std::uint32_t cnt = 0;
        std::uint32_t cur = lvl.head_idx;
        std::uint32_t prev = kNullIndex;
        while (cur != kNullIndex) {
            const auto& ord = order_pool_.get(cur);
            if (ord.prev_idx != prev || ord.leaves_qty <= 0 || ord.side != Side::Sell ||
                ord.price_ticks != lvl.price_ticks ||
                order_map_.find(ord.order_id) != cur) {
                return false;
            }
            sum += ord.leaves_qty;
            ++cnt;
            prev = cur;
            cur = ord.next_idx;
        }
        if (prev != lvl.tail_idx || sum != lvl.total_qty || cnt != lvl.order_count) {
            return false;
        }
        total_orders += cnt;
    }

    return total_orders == order_map_.size() && total_orders == order_pool_.size();
}

}  // namespace microexchange::core
