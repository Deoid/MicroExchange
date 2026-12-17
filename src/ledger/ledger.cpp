#include "microexchange/ledger/ledger.hpp"

#include <algorithm>
#include <limits>

namespace microexchange::ledger {

namespace {

constexpr std::uint64_t fnv1a_step(std::uint64_t hash, std::uint64_t value) noexcept {
    constexpr std::uint64_t kPrime = 1099511628211ULL;
    for (int shift = 0; shift < 64; shift += 8) {
        hash ^= static_cast<std::uint8_t>((value >> shift) & 0xffULL);
        hash *= kPrime;
    }
    return hash;
}

}  // namespace

void Ledger::create_account(core::AccountId account_id, core::Paise initial_cash_paise) {
    auto [it, inserted] = accounts_.try_emplace(account_id);
    if (inserted) {
        it->second.account_id = account_id;
    }
    if (initial_cash_paise > 0) {
        it->second.cash_available += initial_cash_paise;
        total_deposited_cash_paise_ += initial_cash_paise;
    }
}

void Ledger::credit_shares(core::AccountId account_id, core::SymbolId symbol_id, core::Qty qty) {
    if (qty <= 0) {
        return;
    }
    auto [it, inserted] = accounts_.try_emplace(account_id);
    if (inserted) {
        it->second.account_id = account_id;
    }
    it->second.positions[symbol_id].shares_available += qty;
    total_deposited_shares_[symbol_id] += qty;
}

bool Ledger::reserve_for_order(const core::OrderCommand& cmd,
                               const SymbolSpec& spec,
                               core::RejectReason& out_reject) {
    out_reject = core::RejectReason::None;

    if (cmd.qty <= 0) {
        out_reject = core::RejectReason::InvalidQty;
        return false;
    }
    if (spec.lot_size > 1 && (cmd.qty % spec.lot_size) != 0) {
        out_reject = core::RejectReason::InvalidLotSize;
        return false;
    }
    if (cmd.order_id == 0 || reservations_.contains(cmd.order_id)) {
        out_reject = core::RejectReason::DuplicateOrderId;
        return false;
    }

    auto acc_it = accounts_.find(cmd.account_id);
    if (acc_it == accounts_.end()) {
        out_reject = (cmd.side == core::Side::Buy) ? core::RejectReason::InsufficientBalance
                                                   : core::RejectReason::InsufficientPosition;
        return false;
    }
    Account& acc = acc_it->second;

    if (cmd.side == core::Side::Buy) {
        const core::PriceTicks reserve_ticks =
            (cmd.order_type == core::OrderType::Market)
                ? (cmd.price_ticks > 0 ? cmd.price_ticks : spec.upper_band_ticks)
                : cmd.price_ticks;
        if (reserve_ticks <= 0) {
            out_reject = core::RejectReason::InvalidPrice;
            return false;
        }
        core::Paise unit_paise = 0;
        if (!core::checked_notional(reserve_ticks, spec.tick_size_paise, unit_paise)) {
            out_reject = core::RejectReason::FatFinger;
            return false;
        }
        core::Paise required_cash = 0;
        if (!core::checked_notional(unit_paise, cmd.qty, required_cash)) {
            out_reject = core::RejectReason::FatFinger;
            return false;
        }
        if (acc.cash_available < required_cash) {
            out_reject = core::RejectReason::InsufficientBalance;
            return false;
        }
        acc.cash_available -= required_cash;
        acc.cash_locked += required_cash;

        reservations_.emplace(cmd.order_id,
                              OrderReservation{cmd.account_id,
                                               cmd.symbol_id,
                                               core::Side::Buy,
                                               required_cash,
                                               unit_paise,
                                               0});
        return true;
    }

    auto pos_it = acc.positions.find(cmd.symbol_id);
    if (pos_it == acc.positions.end() || pos_it->second.shares_available < cmd.qty) {
        out_reject = core::RejectReason::InsufficientPosition;
        return false;
    }
    pos_it->second.shares_available -= cmd.qty;
    pos_it->second.shares_locked += cmd.qty;

    reservations_.emplace(cmd.order_id,
                          OrderReservation{cmd.account_id,
                                           cmd.symbol_id,
                                           core::Side::Sell,
                                           0,
                                           0,
                                           cmd.qty});
    return true;
}

bool Ledger::apply_events(const core::EngineEvent* events,
                          std::size_t count,
                          const SymbolSpec& spec) {
    for (std::size_t i = 0; i < count; ++i) {
        const core::EngineEvent& ev = events[i];
        switch (ev.type) {
            case core::EventType::OrderAccepted:
            case core::EventType::SymbolStateChanged:
                break;

            case core::EventType::OrderRejected:
                if (ev.order_id != 0) {
                    release_reservation(ev.order_id);
                }
                break;

            case core::EventType::OrderCanceled:
                release_reservation(ev.order_id);
                break;

            case core::EventType::Trade: {
                const core::OrderId buyer_order_id =
                    (ev.side == core::Side::Buy) ? ev.order_id : ev.maker_order_id;
                const core::OrderId seller_order_id =
                    (ev.side == core::Side::Sell) ? ev.order_id : ev.maker_order_id;

                auto b_res_it = reservations_.find(buyer_order_id);
                auto s_res_it = reservations_.find(seller_order_id);
                if (b_res_it == reservations_.end() || s_res_it == reservations_.end()) {
                    return false;
                }

                OrderReservation& b_res = b_res_it->second;
                OrderReservation& s_res = s_res_it->second;

                core::Paise exec_unit_paise = 0;
                core::Paise trade_value = 0;
                core::Paise buyer_reserved_slice = 0;
                if (!core::checked_notional(ev.price_ticks, spec.tick_size_paise, exec_unit_paise) ||
                    !core::checked_notional(exec_unit_paise, ev.qty, trade_value) ||
                    !core::checked_notional(b_res.reserved_unit_paise, ev.qty, buyer_reserved_slice)) {
                    return false;
                }
                if (buyer_reserved_slice < trade_value || b_res.reserved_cash < buyer_reserved_slice ||
                    s_res.reserved_shares < ev.qty) {
                    return false;
                }

                const core::Paise refund = buyer_reserved_slice - trade_value;
                Account& buyer = accounts_.at(b_res.account_id);
                Account& seller = accounts_.at(s_res.account_id);

                // Double-entry atomic cash & share postings (safe when buyer == seller).
                buyer.cash_locked -= buyer_reserved_slice;
                buyer.cash_available += refund;
                seller.cash_available += trade_value;

                Position& seller_pos = seller.positions[ev.symbol_id];
                seller_pos.shares_locked -= ev.qty;
                // Approximate realized PnL relative to seller average cost if tracked
                if (seller_pos.total_bought_qty > 0) {
                    const core::Paise avg_cost =
                        seller_pos.total_buy_cost_paise / seller_pos.total_bought_qty;
                    const core::Paise basis_sold = avg_cost * ev.qty;
                    seller_pos.realized_pnl_paise += (trade_value - basis_sold);
                }

                Position& buyer_pos = buyer.positions[ev.symbol_id];
                buyer_pos.shares_available += ev.qty;
                buyer_pos.total_buy_cost_paise += trade_value;
                buyer_pos.total_bought_qty += ev.qty;

                b_res.reserved_cash -= buyer_reserved_slice;
                s_res.reserved_shares -= ev.qty;

                if (b_res.reserved_cash == 0) {
                    reservations_.erase(b_res_it);
                }
                if (s_res.reserved_shares == 0) {
                    reservations_.erase(s_res_it);
                }
                break;
            }

            case core::EventType::OrderReplaced:
                break;
        }
    }
    return true;
}

void Ledger::release_reservation(core::OrderId order_id) {
    auto it = reservations_.find(order_id);
    if (it == reservations_.end()) {
        return;
    }
    const OrderReservation res = it->second;
    auto acc_it = accounts_.find(res.account_id);
    if (acc_it != accounts_.end()) {
        Account& acc = acc_it->second;
        if (res.side == core::Side::Buy) {
            acc.cash_locked -= res.reserved_cash;
            acc.cash_available += res.reserved_cash;
        } else {
            auto& pos = acc.positions[res.symbol_id];
            pos.shares_locked -= res.reserved_shares;
            pos.shares_available += res.reserved_shares;
        }
    }
    reservations_.erase(it);
}

const Account* Ledger::find_account(core::AccountId account_id) const noexcept {
    auto it = accounts_.find(account_id);
    if (it == accounts_.end()) {
        return nullptr;
    }
    return &it->second;
}

std::vector<core::AccountId> Ledger::account_ids() const {
    std::vector<core::AccountId> ids;
    ids.reserve(accounts_.size());
    for (const auto& [id, _] : accounts_) {
        ids.push_back(id);
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

bool Ledger::verify_invariants() const noexcept {
    core::Paise total_cash = 0;
    core::Paise total_locked_cash = 0;
    std::unordered_map<core::SymbolId, core::Qty> total_shares;
    std::unordered_map<core::SymbolId, core::Qty> total_locked_shares;

    for (const auto& [acc_id, acc] : accounts_) {
        (void)acc_id;
        if (acc.cash_available < 0 || acc.cash_locked < 0) {
            return false;
        }
        total_cash += acc.cash_available + acc.cash_locked;
        total_locked_cash += acc.cash_locked;

        for (const auto& [sym_id, pos] : acc.positions) {
            if (pos.shares_available < 0 || pos.shares_locked < 0) {
                return false;
            }
            total_shares[sym_id] += pos.shares_available + pos.shares_locked;
            total_locked_shares[sym_id] += pos.shares_locked;
        }
    }

    if (total_cash != total_deposited_cash_paise_) {
        return false;
    }

    for (const auto& [sym_id, deposited] : total_deposited_shares_) {
        const auto it = total_shares.find(sym_id);
        const core::Qty actual = (it == total_shares.end()) ? 0 : it->second;
        if (actual != deposited) {
            return false;
        }
    }
    for (const auto& [sym_id, actual] : total_shares) {
        if (!total_deposited_shares_.contains(sym_id) && actual != 0) {
            return false;
        }
    }

    core::Paise res_cash = 0;
    std::unordered_map<core::SymbolId, core::Qty> res_shares;
    for (const auto& [ord_id, res] : reservations_) {
        (void)ord_id;
        if (res.reserved_cash < 0 || res.reserved_shares < 0) {
            return false;
        }
        res_cash += res.reserved_cash;
        res_shares[res.symbol_id] += res.reserved_shares;
    }

    if (res_cash != total_locked_cash) {
        return false;
    }
    for (const auto& [sym_id, locked] : total_locked_shares) {
        const auto it = res_shares.find(sym_id);
        if (locked != (it == res_shares.end() ? 0 : it->second)) {
            return false;
        }
    }
    return true;
}

std::uint64_t Ledger::state_hash() const noexcept {
    std::uint64_t h = 14695981039346656037ULL;
    auto ids = account_ids();
    h = fnv1a_step(h, ids.size());
    for (core::AccountId id : ids) {
        const Account& acc = accounts_.at(id);
        h = fnv1a_step(h, id);
        h = fnv1a_step(h, static_cast<std::uint64_t>(acc.cash_available));
        h = fnv1a_step(h, static_cast<std::uint64_t>(acc.cash_locked));

        std::vector<core::SymbolId> syms;
        syms.reserve(acc.positions.size());
        for (const auto& [sym_id, _] : acc.positions) {
            syms.push_back(sym_id);
        }
        std::sort(syms.begin(), syms.end());
        h = fnv1a_step(h, syms.size());
        for (core::SymbolId sym_id : syms) {
            const Position& p = acc.positions.at(sym_id);
            h = fnv1a_step(h, sym_id);
            h = fnv1a_step(h, static_cast<std::uint64_t>(p.shares_available));
            h = fnv1a_step(h, static_cast<std::uint64_t>(p.shares_locked));
        }
    }
    return h;
}

}  // namespace microexchange::ledger
