#include "microexchange/gateway/json_lite.hpp"

#include <gtest/gtest.h>

namespace {

using namespace microexchange::gateway;

TEST(JsonLiteTest, ParsesValidIntegerOrderPayload) {
    const std::string raw = R"({"account_id":1,"symbol":"KITE","side":"BUY","price_ticks":25000,"qty":10})";
    JsonValue doc;
    std::string err;
    ASSERT_TRUE(parse_json(raw, doc, err)) << err;

    std::uint64_t acc = 0;
    std::string sym;
    std::int64_t px = 0;
    std::int64_t qty = 0;
    EXPECT_TRUE(doc.get_u64("account_id", acc));
    EXPECT_EQ(acc, 1U);
    EXPECT_TRUE(doc.get_string("symbol", sym));
    EXPECT_EQ(sym, "KITE");
    EXPECT_TRUE(doc.get_int("price_ticks", px));
    EXPECT_EQ(px, 25000);
    EXPECT_TRUE(doc.get_int("qty", qty));
    EXPECT_EQ(qty, 10);
}

TEST(JsonLiteTest, RejectsFloatingPointNumbersFailClosed) {
    const std::string raw = R"({"account_id":1,"price_ticks":125.50})";
    JsonValue doc;
    std::string err;
    EXPECT_FALSE(parse_json(raw, doc, err));
}

}  // namespace
