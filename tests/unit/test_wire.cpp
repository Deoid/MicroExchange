#include "microexchange/proto/wire.hpp"

#include <gtest/gtest.h>

namespace {

using namespace microexchange::core;
using namespace microexchange::proto;

TEST(WireProtocolTest, CommandRoundTripAndBoundsValidation) {
    OrderCommand cmd{};
    cmd.seq_id = 42;
    cmd.timestamp_ns = 999888777666ULL;
    cmd.account_id = 7;
    cmd.order_id = 10001;
    cmd.client_order_id = 555;
    cmd.symbol_id = 3;
    cmd.price_ticks = 20500;
    cmd.qty = 25;
    cmd.type = CommandType::NewOrder;
    cmd.side = Side::Sell;
    cmd.order_type = OrderType::Limit;
    cmd.tif = TimeInForce::Day;
    cmd.target_state = SymbolState::Open;

    const auto frame = encode_command_frame(cmd);
    OrderCommand decoded{};
    ASSERT_TRUE(decode_command_frame(frame.data(), frame.size(), decoded));
    EXPECT_EQ(decoded.seq_id, cmd.seq_id);
    EXPECT_EQ(decoded.timestamp_ns, cmd.timestamp_ns);
    EXPECT_EQ(decoded.account_id, cmd.account_id);
    EXPECT_EQ(decoded.order_id, cmd.order_id);
    EXPECT_EQ(decoded.client_order_id, cmd.client_order_id);
    EXPECT_EQ(decoded.symbol_id, cmd.symbol_id);
    EXPECT_EQ(decoded.price_ticks, cmd.price_ticks);
    EXPECT_EQ(decoded.qty, cmd.qty);
    EXPECT_EQ(decoded.type, cmd.type);
    EXPECT_EQ(decoded.side, cmd.side);
    EXPECT_EQ(decoded.order_type, cmd.order_type);
    EXPECT_EQ(decoded.tif, cmd.tif);

    // Corrupt magic and invalid enum fail closed
    auto bad_magic = frame;
    bad_magic[0] = 0x00;
    EXPECT_FALSE(decode_command_frame(bad_magic.data(), bad_magic.size(), decoded));

    auto bad_enum = frame;
    bad_enum[kWireHeaderBytes + 60] = 99;
    EXPECT_FALSE(decode_command_frame(bad_enum.data(), bad_enum.size(), decoded));
}

TEST(WireProtocolTest, EventRoundTripAndBoundsValidation) {
    EngineEvent ev{};
    ev.seq_id = 99;
    ev.timestamp_ns = 123456789ULL;
    ev.order_id = 11;
    ev.maker_order_id = 10;
    ev.account_id = 2;
    ev.counter_account_id = 1;
    ev.price_ticks = 19950;
    ev.qty = 15;
    ev.leaves_qty = 5;
    ev.symbol_id = 1;
    ev.reject_reason = RejectReason::None;
    ev.type = EventType::Trade;
    ev.side = Side::Buy;
    ev.symbol_state = SymbolState::Open;

    const auto frame = encode_event_frame(ev);
    EngineEvent decoded{};
    ASSERT_TRUE(decode_event_frame(frame.data(), frame.size(), decoded));
    EXPECT_EQ(decoded, ev);

    auto bad_len = frame;
    EXPECT_FALSE(decode_event_frame(bad_len.data(), bad_len.size() - 1, decoded));
}

}  // namespace
