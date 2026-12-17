#include "microexchange/engine/exchange_engine.hpp"

#include <gtest/gtest.h>
#include <cstring>
#include <filesystem>
#include <random>

namespace {

using namespace microexchange::core;
using namespace microexchange::engine;
using namespace microexchange::ledger;

TEST(ReplayTest, DeterministicReplayProducesExactStateAndTradeHashes) {
    const auto dir = std::filesystem::temp_directory_path() / "microexchange_replay_test";
    std::filesystem::remove_all(dir);

    std::uint64_t live_state_hash = 0;
    std::uint64_t live_trade_hash = 0;
    std::uint64_t live_trades = 0;

    {
        EngineConfig cfg{};
        cfg.wal_dir = dir;
        cfg.wal_durability = microexchange::wal::DurabilityMode::GroupCommit;
        ExchangeEngine engine(cfg);
        std::string err;
        ASSERT_TRUE(engine.init(err)) << err;

        SymbolSpec s1{};
        s1.symbol_id = 1;
        s1.tick_size_paise = 5;
        s1.lot_size = 1;
        s1.reference_ticks = 2000;
        s1.lower_band_ticks = 1600;
        s1.upper_band_ticks = 2400;
        std::strncpy(s1.ticker, "MICRO", sizeof(s1.ticker) - 1);
        ASSERT_TRUE(engine.register_symbol(s1, err)) << err;

        for (AccountId acc = 1; acc <= 10; ++acc) {
            ASSERT_TRUE(engine.create_account(acc, inr_to_paise(1000000), err)) << err;
            ASSERT_TRUE(engine.credit_shares(acc, 1, 10000, err)) << err;
        }

        std::mt19937_64 rng(777);
        MatchEventBuffer events;
        for (OrderId oid = 1; oid <= 500; ++oid) {
            OrderCommand cmd{};
            cmd.timestamp_ns = oid * 1000;
            cmd.symbol_id = 1;
            cmd.account_id = 1 + (rng() % 10);
            cmd.order_id = oid;
            cmd.type = CommandType::NewOrder;
            cmd.side = (rng() % 2 == 0) ? Side::Buy : Side::Sell;
            cmd.order_type = (rng() % 8 == 0) ? OrderType::Market : OrderType::Limit;
            cmd.price_ticks = (cmd.order_type == OrderType::Market)
                                  ? 0
                                  : static_cast<PriceTicks>(1980 + (rng() % 41));
            cmd.qty = static_cast<Qty>(1 + (rng() % 20));
            ASSERT_TRUE(engine.submit(cmd, events, err)) << err;
        }

        live_state_hash = engine.state_hash();
        live_trade_hash = engine.trade_hash();
        live_trades = engine.total_trades();
        EXPECT_GT(live_trades, 0U);
        EXPECT_TRUE(engine.verify_all_invariants());
        engine.shutdown();
    }

    const auto summary = ExchangeEngine::replay_wal_from_zero(dir, true);
    ASSERT_TRUE(summary.ok) << summary.error;
    EXPECT_TRUE(summary.invariants_ok);
    EXPECT_EQ(summary.commands_replayed, 500U);
    EXPECT_EQ(summary.total_trades, live_trades);
    EXPECT_EQ(summary.trade_hash, live_trade_hash);
    EXPECT_EQ(summary.state_hash, live_state_hash);

    std::filesystem::remove_all(dir);
}

}  // namespace
