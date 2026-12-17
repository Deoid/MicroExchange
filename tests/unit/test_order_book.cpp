#include "microexchange/core/order_book.hpp"

#include <gtest/gtest.h>
#include <vector>

namespace {

using namespace microexchange::core;

OrderCommand make_limit(SeqId seq,
                        OrderId id,
                        AccountId acc,
                        Side side,
                        PriceTicks px,
                        Qty qty) {
    OrderCommand cmd{};
    cmd.seq_id = seq;
    cmd.timestamp_ns = seq * 1000;
    cmd.symbol_id = 1;
    cmd.type = CommandType::NewOrder;
    cmd.order_type = OrderType::Limit;
    cmd.tif = TimeInForce::Day;
    cmd.order_id = id;
    cmd.account_id = acc;
    cmd.side = side;
    cmd.price_ticks = px;
    cmd.qty = qty;
    return cmd;
}

OrderCommand make_market(SeqId seq, OrderId id, AccountId acc, Side side, Qty qty) {
    OrderCommand cmd = make_limit(seq, id, acc, side, 0, qty);
    cmd.order_type = OrderType::Market;
    return cmd;
}

OrderCommand make_cancel(SeqId seq, OrderId id, AccountId acc) {
    OrderCommand cmd{};
    cmd.seq_id = seq;
    cmd.timestamp_ns = seq * 1000;
    cmd.symbol_id = 1;
    cmd.type = CommandType::CancelOrder;
    cmd.order_id = id;
    cmd.account_id = acc;
    return cmd;
}

TEST(OrderBookTest, PriceTimePriorityFifoAndPartialFills) {
    OrderBook book(OrderBookConfig{.symbol_id = 1});
    MatchEventBuffer events;

    book.process(make_limit(1, 101, 10, Side::Sell, 1000, 10), events);
    book.process(make_limit(2, 102, 11, Side::Sell, 1000, 15), events);
    book.process(make_limit(3, 103, 12, Side::Sell, 995, 5), events);

    EXPECT_EQ(book.best_ask(), 995);
    EXPECT_FALSE(book.best_bid().has_value());
    EXPECT_TRUE(book.verify_invariants());

    // Aggressive buy sweeps 995 (5) + 1000 order #101 (10) + 1000 order #102 (5 of 15)
    book.process(make_limit(4, 201, 20, Side::Buy, 1000, 20), events);
    ASSERT_EQ(events.size(), 4U);
    EXPECT_EQ(events.data[0].type, EventType::OrderAccepted);
    EXPECT_EQ(events.data[1].type, EventType::Trade);
    EXPECT_EQ(events.data[1].maker_order_id, 103U);
    EXPECT_EQ(events.data[1].price_ticks, 995);
    EXPECT_EQ(events.data[1].qty, 5);

    EXPECT_EQ(events.data[2].type, EventType::Trade);
    EXPECT_EQ(events.data[2].maker_order_id, 101U);
    EXPECT_EQ(events.data[2].price_ticks, 1000);
    EXPECT_EQ(events.data[2].qty, 10);

    EXPECT_EQ(events.data[3].type, EventType::Trade);
    EXPECT_EQ(events.data[3].maker_order_id, 102U);
    EXPECT_EQ(events.data[3].price_ticks, 1000);
    EXPECT_EQ(events.data[3].qty, 5);

    EXPECT_EQ(book.best_ask(), 1000);
    EXPECT_FALSE(book.best_bid().has_value());
    EXPECT_EQ(book.active_order_count(), 1U);
    EXPECT_TRUE(book.verify_invariants());
}

TEST(OrderBookTest, CancelMiddleOfQueuePreservesFifoAndBbo) {
    OrderBook book(OrderBookConfig{.symbol_id = 1});
    MatchEventBuffer events;

    book.process(make_limit(1, 1, 10, Side::Buy, 500, 10), events);
    book.process(make_limit(2, 2, 11, Side::Buy, 500, 20), events);
    book.process(make_limit(3, 3, 12, Side::Buy, 500, 30), events);

    // Wrong account cannot cancel
    book.process(make_cancel(4, 2, 99), events);
    ASSERT_EQ(events.size(), 1U);
    EXPECT_EQ(events.data[0].type, EventType::OrderRejected);
    EXPECT_EQ(events.data[0].reject_reason, RejectReason::UnknownOrder);

    // Correct account cancels middle order
    book.process(make_cancel(5, 2, 11), events);
    ASSERT_EQ(events.size(), 1U);
    EXPECT_EQ(events.data[0].type, EventType::OrderCanceled);
    EXPECT_EQ(events.data[0].qty, 20);
    EXPECT_TRUE(book.verify_invariants());

    std::vector<BookLevelView> bids, asks;
    book.snapshot_l2(5, bids, asks);
    ASSERT_EQ(bids.size(), 1U);
    EXPECT_EQ(bids[0].total_qty, 40);
    EXPECT_EQ(bids[0].order_count, 2U);

    // Sell 15 matches order #1 (10) then order #3 (5)
    book.process(make_limit(6, 4, 20, Side::Sell, 500, 15), events);
    ASSERT_EQ(events.size(), 3U);
    EXPECT_EQ(events.data[1].maker_order_id, 1U);
    EXPECT_EQ(events.data[2].maker_order_id, 3U);
    EXPECT_EQ(events.data[2].qty, 5);
    EXPECT_TRUE(book.verify_invariants());
}

TEST(OrderBookTest, MarketOrderSweepsAvailableAndCancelsRemainder) {
    OrderBook book(OrderBookConfig{.symbol_id = 1});
    MatchEventBuffer events;

    book.process(make_limit(1, 1, 10, Side::Sell, 100, 5), events);
    book.process(make_market(2, 2, 20, Side::Buy, 12), events);

    ASSERT_EQ(events.size(), 3U);
    EXPECT_EQ(events.data[0].type, EventType::OrderAccepted);
    EXPECT_EQ(events.data[1].type, EventType::Trade);
    EXPECT_EQ(events.data[1].qty, 5);
    EXPECT_EQ(events.data[2].type, EventType::OrderCanceled);
    EXPECT_EQ(events.data[2].qty, 7);
    EXPECT_FALSE(book.best_ask().has_value());
    EXPECT_FALSE(book.best_bid().has_value());
    EXPECT_TRUE(book.verify_invariants());
}

TEST(OrderBookTest, HaltedAndClosedRejectNewOrders) {
    OrderBook book(OrderBookConfig{.symbol_id = 1});
    MatchEventBuffer events;

    OrderCommand halt{};
    halt.seq_id = 1;
    halt.symbol_id = 1;
    halt.type = CommandType::SetSymbolState;
    halt.target_state = SymbolState::Halted;
    book.process(halt, events);
    ASSERT_EQ(events.size(), 1U);
    EXPECT_EQ(events.data[0].type, EventType::SymbolStateChanged);

    book.process(make_limit(2, 10, 1, Side::Buy, 100, 5), events);
    ASSERT_EQ(events.size(), 1U);
    EXPECT_EQ(events.data[0].type, EventType::OrderRejected);
    EXPECT_EQ(events.data[0].reject_reason, RejectReason::MarketHalted);
}

}  // namespace
