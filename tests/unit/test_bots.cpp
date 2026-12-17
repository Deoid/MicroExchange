#include "microexchange/sim/bots.hpp"

#include <gtest/gtest.h>
#include <filesystem>

namespace {

using namespace microexchange::engine;
using namespace microexchange::sim;

TEST(MarketSimulatorTest, DeterministicSeedProducesIdenticalStateAndReplay) {
    const auto dir1 = std::filesystem::temp_directory_path() / "microexchange_sim_1";
    const auto dir2 = std::filesystem::temp_directory_path() / "microexchange_sim_2";
    std::filesystem::remove_all(dir1);
    std::filesystem::remove_all(dir2);

    std::uint64_t hash1 = 0;
    std::uint64_t hash2 = 0;
    {
        ExchangeEngine e1(EngineConfig{.wal_dir = dir1});
        std::string err;
        ASSERT_TRUE(e1.init(err)) << err;
        MarketSimulator sim1(BotConfig{.seed = 12345});
        ASSERT_TRUE(sim1.seed_default_market(e1, err)) << err;
        ASSERT_TRUE(sim1.step(e1, 400, nullptr, err)) << err;
        EXPECT_GT(e1.total_trades(), 0U);
        EXPECT_TRUE(e1.verify_all_invariants());
        hash1 = e1.state_hash();
        e1.shutdown();
    }
    {
        ExchangeEngine e2(EngineConfig{.wal_dir = dir2});
        std::string err;
        ASSERT_TRUE(e2.init(err)) << err;
        MarketSimulator sim2(BotConfig{.seed = 12345});
        ASSERT_TRUE(sim2.seed_default_market(e2, err)) << err;
        ASSERT_TRUE(sim2.step(e2, 400, nullptr, err)) << err;
        EXPECT_TRUE(e2.verify_all_invariants());
        hash2 = e2.state_hash();
        e2.shutdown();
    }

    EXPECT_EQ(hash1, hash2);

    const auto replay = ExchangeEngine::replay_wal_from_zero(dir1, true);
    ASSERT_TRUE(replay.ok) << replay.error;
    EXPECT_EQ(replay.state_hash, hash1);

    std::filesystem::remove_all(dir1);
    std::filesystem::remove_all(dir2);
}

}  // namespace
