#include "microexchange/sim/bots.hpp"

#include <algorithm>
#include <cstring>
#include <vector>

namespace microexchange::sim {

namespace {

ledger::SymbolSpec make_spec(core::SymbolId id,
                             const char* ticker,
                             core::Paise tick_paise,
                             core::PriceTicks ref_ticks) {
    ledger::SymbolSpec s{};
    s.symbol_id = id;
    s.tick_size_paise = tick_paise;
    s.lot_size = 1;
    s.reference_ticks = ref_ticks;
    s.lower_band_ticks = (ref_ticks * 80) / 100;
    s.upper_band_ticks = (ref_ticks * 120) / 100;
    std::strncpy(s.ticker, ticker, sizeof(s.ticker) - 1);
    return s;
}

}  // namespace

MarketSimulator::MarketSimulator(BotConfig cfg) : cfg_(cfg), rng_(cfg.seed) {}

bool MarketSimulator::seed_default_market(engine::ExchangeEngine& engine, std::string& out_error) {
    const std::vector<ledger::SymbolSpec> specs = {
        make_spec(1, "KITE", 5, 25000),    // Rs 1,250.00
        make_spec(2, "MICRO", 5, 18000),   // Rs 900.00
        make_spec(3, "QUANT", 5, 42000),   // Rs 2,100.00
        make_spec(4, "INDIGO", 5, 64000),  // Rs 3,200.00
        make_spec(5, "VOLT", 5, 11500),    // Rs 575.00
    };

    for (const auto& s : specs) {
        if (!engine.register_symbol(s, out_error)) {
            return false;
        }
    }

    // Retail demo account #1 + Market Maker + Noise traders
    if (!engine.create_account(1, core::inr_to_paise(10000000), out_error)) {
        return false;
    }
    for (const auto& s : specs) {
        if (!engine.credit_shares(1, s.symbol_id, 10000, out_error)) {
            return false;
        }
    }

    if (!engine.create_account(cfg_.market_maker_account, core::inr_to_paise(100000000), out_error)) {
        return false;
    }
    for (const auto& s : specs) {
        if (!engine.credit_shares(cfg_.market_maker_account, s.symbol_id, 200000, out_error)) {
            return false;
        }
    }

    for (std::size_t i = 0; i < cfg_.noise_account_count; ++i) {
        const core::AccountId acc = cfg_.noise_account_start + i;
        if (!engine.create_account(acc, core::inr_to_paise(25000000), out_error)) {
            return false;
        }
        for (const auto& s : specs) {
            if (!engine.credit_shares(acc, s.symbol_id, 50000, out_error)) {
                return false;
            }
        }
    }

    return true;
}

bool MarketSimulator::step(engine::ExchangeEngine& engine,
                           std::size_t steps,
                           std::vector<core::EngineEvent>* out_events,
                           std::string& out_error) {
    const auto sym_ids = engine.symbol_ids();
    if (sym_ids.empty()) {
        return true;
    }

    core::MatchEventBuffer buf;
    for (std::size_t i = 0; i < steps; ++i) {
        sim_time_ns_ += 1000000ULL;
        const core::SymbolId sym_id = sym_ids[rng_() % sym_ids.size()];
        const auto* spec = engine.find_symbol(sym_id);
        const auto* book = engine.find_book(sym_id);
        if (spec == nullptr || book == nullptr) {
            continue;
        }

        const auto mid_ticks = [&]() -> core::PriceTicks {
            if (book->best_bid().has_value() && book->best_ask().has_value()) {
                return (*book->best_bid() + *book->best_ask()) / 2;
            }
            if (book->best_bid().has_value()) {
                return *book->best_bid() + 2;
            }
            if (book->best_ask().has_value()) {
                return std::max<core::PriceTicks>(10, *book->best_ask() - 2);
            }
            return spec->reference_ticks;
        }();

        // Market maker refreshes quotes every 3rd step, otherwise noise flow
        const bool is_mm = (i % 3 == 0);
        if (is_mm) {
            if (mm_live_orders_.size() > 40) {
                core::OrderCommand cancel{};
                cancel.timestamp_ns = sim_time_ns_;
                cancel.symbol_id = sym_id;
                cancel.account_id = cfg_.market_maker_account;
                cancel.order_id = mm_live_orders_.front();
                cancel.type = core::CommandType::CancelOrder;
                mm_live_orders_.erase(mm_live_orders_.begin());
                if (!engine.submit(cancel, buf, out_error)) {
                    return false;
                }
                if (out_events != nullptr) {
                    out_events->insert(out_events->end(), buf.begin(), buf.end());
                }
            }

            const core::Side side = (rng_() % 2 == 0) ? core::Side::Buy : core::Side::Sell;
            const core::PriceTicks spread = static_cast<core::PriceTicks>(1 + (rng_() % 6));
            const core::PriceTicks px =
                (side == core::Side::Buy) ? std::max<core::PriceTicks>(1, mid_ticks - spread)
                                          : (mid_ticks + spread);
            core::OrderCommand quote{};
            quote.timestamp_ns = sim_time_ns_;
            quote.symbol_id = sym_id;
            quote.account_id = cfg_.market_maker_account;
            quote.order_id = next_order_id_++;
            quote.client_order_id = quote.order_id;
            quote.type = core::CommandType::NewOrder;
            quote.order_type = core::OrderType::Limit;
            quote.side = side;
            quote.price_ticks = px;
            quote.qty = static_cast<core::Qty>(5 + (rng_() % 40));

            if (!engine.submit(quote, buf, out_error)) {
                return false;
            }
            mm_live_orders_.push_back(quote.order_id);
            if (out_events != nullptr) {
                out_events->insert(out_events->end(), buf.begin(), buf.end());
            }
        } else {
            const core::AccountId acc =
                cfg_.noise_account_start + (rng_() % cfg_.noise_account_count);
            const core::Side side = (rng_() % 2 == 0) ? core::Side::Buy : core::Side::Sell;
            const bool aggressive = (rng_() % 4 == 0);
            const core::PriceTicks delta = static_cast<core::PriceTicks>(rng_() % 5);

            core::OrderCommand ord{};
            ord.timestamp_ns = sim_time_ns_;
            ord.symbol_id = sym_id;
            ord.account_id = acc;
            ord.order_id = next_order_id_++;
            ord.client_order_id = ord.order_id;
            ord.type = core::CommandType::NewOrder;
            ord.order_type = (rng_() % 10 == 0) ? core::OrderType::Market : core::OrderType::Limit;
            ord.side = side;
            if (ord.order_type == core::OrderType::Limit) {
                if (aggressive) {
                    ord.price_ticks = (side == core::Side::Buy)
                                          ? (mid_ticks + delta + 2)
                                          : std::max<core::PriceTicks>(1, mid_ticks - delta - 2);
                } else {
                    ord.price_ticks = (side == core::Side::Buy)
                                          ? std::max<core::PriceTicks>(1, mid_ticks - delta - 1)
                                          : (mid_ticks + delta + 1);
                }
            }
            ord.qty = static_cast<core::Qty>(1 + (rng_() % 15));

            if (!engine.submit(ord, buf, out_error)) {
                return false;
            }
            if (out_events != nullptr) {
                out_events->insert(out_events->end(), buf.begin(), buf.end());
            }
        }
    }
    return true;
}

}  // namespace microexchange::sim
