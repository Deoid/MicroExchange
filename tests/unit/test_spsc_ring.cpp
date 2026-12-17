#include "microexchange/core/spsc_ring.hpp"

#include <gtest/gtest.h>
#include <cstdint>
#include <thread>

namespace {

using namespace microexchange::core;

TEST(SpscRingBufferTest, BasicPushPopCapacity) {
    SpscRingBuffer<std::uint64_t, 8> ring;
    EXPECT_EQ(ring.capacity(), 7U);

    for (std::uint64_t i = 1; i <= 7; ++i) {
        EXPECT_TRUE(ring.try_push(i));
    }
    EXPECT_FALSE(ring.try_push(8));

    for (std::uint64_t i = 1; i <= 7; ++i) {
        std::uint64_t v = 0;
        ASSERT_TRUE(ring.try_pop(v));
        EXPECT_EQ(v, i);
    }
    std::uint64_t empty_v = 0;
    EXPECT_FALSE(ring.try_pop(empty_v));
}

TEST(SpscRingBufferTest, MultiThreadTransferCleanUnderTsan) {
    constexpr std::uint64_t kCount = 500000;
    SpscRingBuffer<std::uint64_t, 4096> ring;

    std::jthread producer([&]() {
        for (std::uint64_t i = 1; i <= kCount; ++i) {
            while (!ring.try_push(i)) {
                std::this_thread::yield();
            }
        }
    });

    std::uint64_t expected = 1;
    while (expected <= kCount) {
        std::uint64_t val = 0;
        if (ring.try_pop(val)) {
            ASSERT_EQ(val, expected);
            ++expected;
        } else {
            std::this_thread::yield();
        }
    }
}

}  // namespace
