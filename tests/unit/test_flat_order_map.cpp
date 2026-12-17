#include "microexchange/core/flat_order_map.hpp"

#include <gtest/gtest.h>
#include <random>
#include <unordered_map>

namespace {

using namespace microexchange::core;

TEST(FlatOrderMapTest, InsertFindEraseRoundTrip) {
    FlatOrderMap map(64);
    EXPECT_TRUE(map.insert(1001, 7));
    EXPECT_TRUE(map.insert(1002, 8));
    EXPECT_FALSE(map.insert(1001, 9));  // duplicate rejected

    EXPECT_EQ(map.find(1001), 7U);
    EXPECT_EQ(map.find(1002), 8U);
    EXPECT_EQ(map.find(9999), kNullIndex);

    EXPECT_TRUE(map.erase(1001));
    EXPECT_FALSE(map.erase(1001));
    EXPECT_EQ(map.find(1001), kNullIndex);
    EXPECT_EQ(map.find(1002), 8U);
    EXPECT_EQ(map.size(), 1U);
}

TEST(FlatOrderMapTest, RandomizedMatchesStdUnorderedMapUnderChurn) {
    constexpr std::size_t kCap = 512;
    FlatOrderMap fast(kCap);
    std::unordered_map<std::uint64_t, std::uint32_t> ref;

    std::mt19937_64 rng(42);
    for (std::uint64_t step = 1; step <= 20000; ++step) {
        const std::uint64_t key = 1 + (rng() % 700);
        if ((rng() % 100) < 55 && ref.size() < kCap) {
            const auto val = static_cast<std::uint32_t>(step);
            const bool r1 = fast.insert(key, val);
            const bool r2 = ref.emplace(key, val).second;
            EXPECT_EQ(r1, r2);
        } else {
            const bool r1 = fast.erase(key);
            const bool r2 = (ref.erase(key) > 0);
            EXPECT_EQ(r1, r2);
        }
        EXPECT_EQ(fast.size(), ref.size());

        const std::uint64_t probe = 1 + (rng() % 700);
        const auto it = ref.find(probe);
        if (it == ref.end()) {
            EXPECT_EQ(fast.find(probe), kNullIndex);
        } else {
            EXPECT_EQ(fast.find(probe), it->second);
        }
    }
}

}  // namespace
