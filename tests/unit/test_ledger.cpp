#include "microexchange/ledger/ledger.hpp"
#include "microexchange/core/order_book.hpp"

#include <gtest/gtest.h>

namespace {

using namespace microexchange::core;
using namespace microexchange::ledger;

TEST(LedgerTest, DoubleEntryConservationAcrossPartialFillAndCancel) {
    SymbolSpec spec{};
    spec.symbol_id = 1;
    spec.tick_size_paise = 5;  // Rs 0.05
    spec.lot_size = 1;
    spec.reference_ticks = 2000;   // Rs 100.00
    spec.lower_band_ticks = 1600;
    spec.upper_band_ticks = 2400;

    Ledger ledger;
    ledger.create_account(1, inr_to_paise(10000));
    ledger.create_account(2, inr_to_paise(5000));
    ledger.credit_shares(1, 1, 100);
    EXPECT_TRUE(ledger.verify_invariants());

    OrderBook book(OrderBookConfig{.symbol_id = 1, .tick_size_paise = 5});
    MatchEventBuffer events;

    // Account 1 sells 10 @ tick 2000 (Rs 100.00)
    OrderCommand sell{};
    sell.seq_id = 1;
    sell.symbol_id = 1;
    sell.account_id = 1;
    sell.order_id = 100;
    sell.type = CommandType::NewOrder;
    sell.order_type = OrderType::Limit;
    sell.side = Side::Sell;
    sell.price_ticks = 2000;
    sell.qty = 10;

    RejectReason rej = RejectReason::None;
    ASSERT_TRUE(ledger.reserve_for_order(sell, spec, rej));
    book.process(sell, events);
    ASSERT_TRUE(ledger.apply_events(events.data.data(), events.size(), spec));
    EXPECT_TRUE(ledger.verify_invariants());

    // Account 2 bids for 15 @ tick 2100 (Rs 105.00): fills 10 @ Rs 100.00 (price improvement!),
    // leaves 5 resting @ Rs 105.00
    OrderCommand buy{};
    buy.seq_id = 2;
    buy.symbol_id = 1;
    buy.account_id = 2;
    buy.order_id = 101;
    buy.type = CommandType::NewOrder;
    buy.order_type = OrderType::Limit;
    buy.side = Side::Buy;
    buy.price_ticks = 2100;
    buy.qty = 15;

    ASSERT_TRUE(ledger.reserve_for_order(buy, spec, rej));
    book.process(buy, events);
    ASSERT_TRUE(ledger.apply_events(events.data.data(), events.size(), spec));
    EXPECT_TRUE(ledger.verify_invariants());

    // Account 2 should have spent Rs 1000 (10 * 100), have Rs 525 locked (5 * 105),
    // and Rs 3475 available (5000 - 1000 - 525)
    const Account* acc2 = ledger.find_account(2);
    ASSERT_NE(acc2, nullptr);
    EXPECT_EQ(acc2->cash_available, inr_to_paise(3475));
    EXPECT_EQ(acc2->cash_locked, inr_to_paise(525));
    EXPECT_EQ(acc2->positions.at(1).shares_available, 10);

    // Cancel remaining 5 on buy order #101 -> releases Rs 525 back to available
    OrderCommand cancel{};
    cancel.seq_id = 3;
    cancel.symbol_id = 1;
    cancel.account_id = 2;
    cancel.order_id = 101;
    cancel.type = CommandType::CancelOrder;
    book.process(cancel, events);
    ASSERT_TRUE(ledger.apply_events(events.data.data(), events.size(), spec));
    EXPECT_TRUE(ledger.verify_invariants());

    acc2 = ledger.find_account(2);
    EXPECT_EQ(acc2->cash_available, inr_to_paise(4000));
    EXPECT_EQ(acc2->cash_locked, 0);
    EXPECT_EQ(ledger.active_reservation_count(), 0U);
}

TEST(LedgerTest, RejectsInsufficientCashAndSharesPreTrade) {
    SymbolSpec spec{.symbol_id = 1, .tick_size_paise = 100, .lot_size = 1};
    Ledger ledger;
    ledger.create_account(1, inr_to_paise(50));

    OrderCommand buy{};
    buy.symbol_id = 1;
    buy.account_id = 1;
    buy.order_id = 1;
    buy.type = CommandType::NewOrder;
    buy.order_type = OrderType::Limit;
    buy.side = Side::Buy;
    buy.price_ticks = 100;
    buy.qty = 1;

    RejectReason rej = RejectReason::None;
    EXPECT_FALSE(ledger.reserve_for_order(buy, spec, rej));
    EXPECT_EQ(rej, RejectReason::InsufficientBalance);

    OrderCommand sell = buy;
    sell.order_id = 2;
    sell.side = Side::Sell;
    EXPECT_FALSE(ledger.reserve_for_order(sell, spec, rej));
    EXPECT_EQ(rej, RejectReason::InsufficientPosition);
    EXPECT_TRUE(ledger.verify_invariants());
}

}  // namespace
