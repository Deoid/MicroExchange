#pragma once

#include "microexchange/engine/exchange_engine.hpp"

#include <cstdint>
#include <random>
#include <vector>

namespace microexchange::sim {

struct BotConfig {
    std::uint64_t seed{20260101ULL};
    core::AccountId market_maker_account{1001};
    core::AccountId noise_account_start{1002};
    std::size_t noise_account_count{4};
};

/// Deterministic seeded bot simulator generating Market Maker quotes (with inventory skew)
/// and Noise order flow across registered symbols.
class MarketSimulator {
public:
    explicit MarketSimulator(BotConfig cfg = {});

    /// Initialize default fictional NSE-style symbols and funded bot + retail accounts.
    bool seed_default_market(engine::ExchangeEngine& engine, std::string& out_error);

    /// Generate `steps` deterministic commands against `engine`.
    bool step(engine::ExchangeEngine& engine,
              std::size_t steps,
              std::vector<core::EngineEvent>* out_events,
              std::string& out_error);

    [[nodiscard]] core::OrderId next_order_id() const noexcept { return next_order_id_; }

private:
    BotConfig cfg_;
    std::mt19937_64 rng_;
    core::OrderId next_order_id_{100000};
    core::TimestampNs sim_time_ns_{1700000000000000000ULL};
    std::vector<core::OrderId> mm_live_orders_;
};

}  // namespace microexchange::sim
