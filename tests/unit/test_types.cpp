#include "microexchange/core/types.hpp"

#include <gtest/gtest.h>
#include <limits>

namespace {

using namespace microexchange::core;

TEST(CoreTypesTest, ConvertsInrToPaiseExact) {
    EXPECT_EQ(inr_to_paise(0), 0);
    EXPECT_EQ(inr_to_paise(1), 100);
    EXPECT_EQ(inr_to_paise(2450, 75), 245075);
    EXPECT_EQ(inr_to_paise(-10, -25), -1025);
}

TEST(CoreTypesTest, CheckedNotionalComputesAndDetectsOverflow) {
    Paise notional = -1;
    EXPECT_TRUE(checked_notional(inr_to_paise(1500, 50), 100, notional));
    EXPECT_EQ(notional, 15005000);

    EXPECT_TRUE(checked_notional(0, 1000, notional));
    EXPECT_EQ(notional, 0);

    EXPECT_FALSE(checked_notional(-100, 10, notional));
    EXPECT_FALSE(checked_notional(std::numeric_limits<Paise>::max(), 2, notional));
}

TEST(CoreTypesTest, VersionStringIsNonEmpty) {
    EXPECT_NE(version_string(), nullptr);
    EXPECT_STREQ(version_string(), "0.1.0-phase0");
}

}  // namespace
