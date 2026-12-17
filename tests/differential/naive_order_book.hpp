#pragma once

#include "microexchange/core/events.hpp"
#include "microexchange/core/order_book.hpp"

#include <algorithm>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <unordered_map>
#include <vector>

namespace microexchange::test {

/// Simple, obviously-correct std::map + std::deque reference oracle for
/// differential property-based testing against the optimized OrderBook.
class NaiveOrderBook {
public:
    explicit NaiveOrderBook(core::OrderBookConfig config) : config_(config) {}

    void process(const core::OrderCommand& cmd, std::vector<core::EngineEvent>& out) {
        out.clear();
        if (cmd.symbol_id != config_.symbol_id) {
            emit_reject(cmd, core::RejectReason::UnknownSymbol, out);
            return;
        }
        if (cmd.type == core::CommandType::SetSymbolState) {
            state_ = cmd.target_state;
            core::EngineEvent ev{};
            ev.seq_id = cmd.seq_id;
            ev.timestamp_ns = cmd.timestamp_ns;
            ev.symbol_id = config_.symbol_id;
            ev.type = core::EventType::SymbolStateChanged;
            ev.symbol_state = state_;
            ev.account_id = cmd.account_id;
            out.push_back(ev);
            return;
        }
        if (cmd.type == core::CommandType::CancelOrder) {
            auto it = index_.find(cmd.order_id);
            if (it == index_.end() || it->second.account_id != cmd.account_id) {
                emit_reject(cmd, core::RejectReason::UnknownOrder, out);
                return;
            }
            const auto loc = it->second;
            core::Qty canceled_qty = 0;
            if (loc.side == core::Side::Buy) {
                auto& q = bids_[loc.price_ticks];
                for (auto qit = q.begin(); qit != q.end(); ++qit) {
                    if (qit->order_id == cmd.order_id) {
                        canceled_qty = qit->leaves_qty;
                        q.erase(qit);
                        break;
                    }
                }
                if (q.empty()) {
                    bids_.erase(loc.price_ticks);
                }
            } else {
                auto& q = asks_[loc.price_ticks];
                for (auto qit = q.begin(); qit != q.end(); ++qit) {
                    if (qit->order_id == cmd.order_id) {
                        canceled_qty = qit->leaves_qty;
                        q.erase(qit);
                        break;
                    }
                }
                if (q.empty()) {
                    asks_.erase(loc.price_ticks);
                }
            }
            index_.erase(it);

            core::EngineEvent ev{};
            ev.seq_id = cmd.seq_id;
            ev.timestamp_ns = cmd.timestamp_ns;
            ev.symbol_id = config_.symbol_id;
            ev.type = core::EventType::OrderCanceled;
            ev.order_id = cmd.order_id;
            ev.account_id = cmd.account_id;
            ev.side = loc.side;
            ev.price_ticks = loc.price_ticks;
            ev.qty = canceled_qty;
            ev.leaves_qty = 0;
            out.push_back(ev);
            return;
        }
        if (cmd.type != core::CommandType::NewOrder) {
            emit_reject(cmd, core::RejectReason::UnknownOrder, out);
            return;
        }

        if (state_ == core::SymbolState::Halted) {
            emit_reject(cmd, core::RejectReason::MarketHalted, out);
            return;
        }
        if (state_ == core::SymbolState::Closed || state_ == core::SymbolState::PreOpen) {
            emit_reject(cmd, core::RejectReason::MarketClosed, out);
            return;
        }
        if (cmd.qty <= 0) {
            emit_reject(cmd, core::RejectReason::InvalidQty, out);
            return;
        }
        if (config_.lot_size > 1 && (cmd.qty % config_.lot_size) != 0) {
            emit_reject(cmd, core::RejectReason::InvalidLotSize, out);
            return;
        }
        if (cmd.order_type != core::OrderType::Limit && cmd.order_type != core::OrderType::Market) {
            emit_reject(cmd, core::RejectReason::InvalidPrice, out);
            return;
        }
        if (cmd.order_type == core::OrderType::Limit && cmd.price_ticks <= 0) {
            emit_reject(cmd, core::RejectReason::InvalidPrice, out);
            return;
        }
        if (cmd.order_id == 0 || index_.contains(cmd.order_id)) {
            emit_reject(cmd, core::RejectReason::DuplicateOrderId, out);
            return;
        }

        core::EngineEvent acc{};
        acc.seq_id = cmd.seq_id;
        acc.timestamp_ns = cmd.timestamp_ns;
        acc.symbol_id = config_.symbol_id;
        acc.type = core::EventType::OrderAccepted;
        acc.order_id = cmd.order_id;
        acc.account_id = cmd.account_id;
        acc.side = cmd.side;
        acc.price_ticks = cmd.price_ticks;
        acc.qty = cmd.qty;
        acc.leaves_qty = cmd.qty;
        out.push_back(acc);

        core::Qty rem = cmd.qty;
        if (cmd.side == core::Side::Buy) {
            while (rem > 0 && !asks_.empty()) {
                auto best_it = asks_.begin();
                if (cmd.order_type == core::OrderType::Limit && best_it->first > cmd.price_ticks) {
                    break;
                }
                auto& q = best_it->second;
                while (rem > 0 && !q.empty()) {
                    auto& maker = q.front();
                    const core::Qty fill = std::min(rem, maker.leaves_qty);
                    rem -= fill;
                    maker.leaves_qty -= fill;

                    core::EngineEvent tr{};
                    tr.seq_id = cmd.seq_id;
                    tr.timestamp_ns = cmd.timestamp_ns;
                    tr.symbol_id = config_.symbol_id;
                    tr.type = core::EventType::Trade;
                    tr.order_id = cmd.order_id;
                    tr.maker_order_id = maker.order_id;
                    tr.account_id = cmd.account_id;
                    tr.counter_account_id = maker.account_id;
                    tr.side = core::Side::Buy;
                    tr.price_ticks = best_it->first;
                    tr.qty = fill;
                    tr.leaves_qty = rem;
                    out.push_back(tr);

                    if (maker.leaves_qty == 0) {
                        index_.erase(maker.order_id);
                        q.pop_front();
                    }
                }
                if (q.empty()) {
                    asks_.erase(best_it);
                }
            }
        } else {
            while (rem > 0 && !bids_.empty()) {
                auto best_it = bids_.begin();
                if (cmd.order_type == core::OrderType::Limit && best_it->first < cmd.price_ticks) {
                    break;
                }
                auto& q = best_it->second;
                while (rem > 0 && !q.empty()) {
                    auto& maker = q.front();
                    const core::Qty fill = std::min(rem, maker.leaves_qty);
                    rem -= fill;
                    maker.leaves_qty -= fill;

                    core::EngineEvent tr{};
                    tr.seq_id = cmd.seq_id;
                    tr.timestamp_ns = cmd.timestamp_ns;
                    tr.symbol_id = config_.symbol_id;
                    tr.type = core::EventType::Trade;
                    tr.order_id = cmd.order_id;
                    tr.maker_order_id = maker.order_id;
                    tr.account_id = cmd.account_id;
                    tr.counter_account_id = maker.account_id;
                    tr.side = core::Side::Sell;
                    tr.price_ticks = best_it->first;
                    tr.qty = fill;
                    tr.leaves_qty = rem;
                    out.push_back(tr);

                    if (maker.leaves_qty == 0) {
                        index_.erase(maker.order_id);
                        q.pop_front();
                    }
                }
                if (q.empty()) {
                    bids_.erase(best_it);
                }
            }
        }

        if (rem > 0) {
            if (cmd.order_type == core::OrderType::Limit) {
                RefOrder ro{cmd.order_id, cmd.account_id, rem};
                if (cmd.side == core::Side::Buy) {
                    bids_[cmd.price_ticks].push_back(ro);
                } else {
                    asks_[cmd.price_ticks].push_back(ro);
                }
                index_[cmd.order_id] = OrderLoc{cmd.side, cmd.price_ticks, cmd.account_id};
            } else {
                core::EngineEvent cancel{};
                cancel.seq_id = cmd.seq_id;
                cancel.timestamp_ns = cmd.timestamp_ns;
                cancel.symbol_id = config_.symbol_id;
                cancel.type = core::EventType::OrderCanceled;
                cancel.order_id = cmd.order_id;
                cancel.account_id = cmd.account_id;
                cancel.side = cmd.side;
                cancel.price_ticks = cmd.price_ticks;
                cancel.qty = rem;
                cancel.leaves_qty = 0;
                out.push_back(cancel);
            }
        }
    }

    void snapshot_l2(std::size_t depth,
                     std::vector<core::BookLevelView>& out_bids,
                     std::vector<core::BookLevelView>& out_asks) const {
        out_bids.clear();
        out_asks.clear();
        for (const auto& [px, q] : bids_) {
            if (out_bids.size() >= depth) break;
            core::Qty sum = 0;
            for (const auto& o : q) sum += o.leaves_qty;
            out_bids.push_back(core::BookLevelView{px, sum, static_cast<std::uint32_t>(q.size())});
        }
        for (const auto& [px, q] : asks_) {
            if (out_asks.size() >= depth) break;
            core::Qty sum = 0;
            for (const auto& o : q) sum += o.leaves_qty;
            out_asks.push_back(core::BookLevelView{px, sum, static_cast<std::uint32_t>(q.size())});
        }
    }

    [[nodiscard]] std::optional<core::PriceTicks> best_bid() const {
        if (bids_.empty()) return std::nullopt;
        return bids_.begin()->first;
    }

    [[nodiscard]] std::optional<core::PriceTicks> best_ask() const {
        if (asks_.empty()) return std::nullopt;
        return asks_.begin()->first;
    }

private:
    struct RefOrder {
        core::OrderId order_id;
        core::AccountId account_id;
        core::Qty leaves_qty;
    };

    struct OrderLoc {
        core::Side side;
        core::PriceTicks price_ticks;
        core::AccountId account_id;
    };

    static void emit_reject(const core::OrderCommand& cmd,
                            core::RejectReason reason,
                            std::vector<core::EngineEvent>& out) {
        core::EngineEvent ev{};
        ev.seq_id = cmd.seq_id;
        ev.timestamp_ns = cmd.timestamp_ns;
        ev.symbol_id = cmd.symbol_id;
        ev.type = core::EventType::OrderRejected;
        ev.reject_reason = reason;
        ev.order_id = cmd.order_id;
        ev.account_id = cmd.account_id;
        ev.side = cmd.side;
        ev.price_ticks = cmd.price_ticks;
        ev.qty = cmd.qty;
        ev.leaves_qty = 0;
        out.push_back(ev);
    }

    core::OrderBookConfig config_;
    core::SymbolState state_{core::SymbolState::Open};
    std::map<core::PriceTicks, std::deque<RefOrder>, std::greater<>> bids_;
    std::map<core::PriceTicks, std::deque<RefOrder>> asks_;
    std::unordered_map<core::OrderId, OrderLoc> index_;
};

}  // namespace microexchange::test
