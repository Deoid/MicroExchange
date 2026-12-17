#include "microexchange/core/order_book.hpp"
#include "naive_order_book.hpp"

#include <gtest/gtest.h>
#include <random>
#include <vector>

namespace {

using namespace microexchange::core;
using microexchange::test::NaiveOrderBook;

TEST(DifferentialMatchingTest, RandomCommandStreamsMatchNaiveOracleBitForBit) {
    const OrderBookConfig cfg{.symbol_id = 1, .tick_size_paise = 5, .lot_size = 1};
    OrderBook fast(cfg);
    NaiveOrderBook naive(cfg);

    MatchEventBuffer fast_events;
    std::vector<EngineEvent> naive_events;
    std::vector<BookLevelView> fast_bids, fast_asks, naive_bids, naive_asks;

    struct ActiveInfo {
        OrderId id;
        AccountId acc;
    };
    std::vector<ActiveInfo> live_orders;

    std::mt19937_64 rng(0xDEADBEEF12345678ULL);
    OrderId next_id = 1;

    for (SeqId seq = 1; seq <= 25000; ++seq) {
        OrderCommand cmd{};
        cmd.seq_id = seq;
        cmd.timestamp_ns = seq * 500;
        cmd.symbol_id = 1;

        const auto roll = rng() % 100;
        if (roll < 70 || live_orders.empty()) {
            cmd.type = CommandType::NewOrder;
            cmd.order_id = next_id++;
            cmd.account_id = 1 + (rng() % 12);
            cmd.side = (rng() % 2 == 0) ? Side::Buy : Side::Sell;
            cmd.order_type = (rng() % 10 == 0) ? OrderType::Market : OrderType::Limit;
            cmd.price_ticks = (cmd.order_type == OrderType::Market)
                                  ? 0
                                  : static_cast<PriceTicks>(980 + (rng() % 45));
            cmd.qty = static_cast<Qty>(1 + (rng() % 25));
            // Inject occasional invalid qty/price/duplicate ID edge cases
            if (rng() % 200 == 0) cmd.qty = 0;
            if (rng() % 200 == 1 && !live_orders.empty()) {
                cmd.order_id = live_orders[rng() % live_orders.size()].id;
            }
        } else {
            cmd.type = CommandType::CancelOrder;
            const auto& pick = live_orders[rng() % live_orders.size()];
            cmd.order_id = pick.id;
            // Occasionally send wrong account to test ownership check
            cmd.account_id = (rng() % 10 == 0) ? (pick.acc + 1) : pick.acc;
        }

        fast.process(cmd, fast_events);
        naive.process(cmd, naive_events);

        ASSERT_EQ(fast_events.size(), naive_events.size()) << "at seq=" << seq;
        for (std::size_t i = 0; i < naive_events.size(); ++i) {
            ASSERT_EQ(fast_events.data[i], naive_events[i])
                << "event mismatch at seq=" << seq << " idx=" << i;
        }

        // Update tracked orders for random cancel selection
        for (std::size_t i = 0; i < naive_events.size(); ++i) {
            const auto& ev = naive_events[i];
            if (ev.type == EventType::OrderAccepted && cmd.order_type == OrderType::Limit) {
                live_orders.push_back(ActiveInfo{ev.order_id, ev.account_id});
            } else if (ev.type == EventType::Trade) {
                // Keep live_orders roughly pruned when maker fills, stale IDs test unknown cancel too
            } else if (ev.type == EventType::OrderCanceled) {
                std::erase_if(live_orders, [&](const ActiveInfo& info) {
                    return info.id == ev.order_id;
                });
            }
        }

        if (seq % 100 == 0) {
            ASSERT_TRUE(fast.verify_invariants()) << "invariant failure at seq=" << seq;
            ASSERT_EQ(fast.best_bid(), naive.best_bid()) << "at seq=" << seq;
            ASSERT_EQ(fast.best_ask(), naive.best_ask()) << "at seq=" << seq;

            fast.snapshot_l2(50, fast_bids, fast_asks);
            naive.snapshot_l2(50, naive_bids, naive_asks);
            ASSERT_EQ(fast_bids.size(), naive_bids.size()) << "at seq=" << seq;
            ASSERT_EQ(fast_asks.size(), naive_asks.size()) << "at seq=" << seq;
            for (std::size_t j = 0; j < fast_bids.size(); ++j) {
                EXPECT_EQ(fast_bids[j].price_ticks, naive_bids[j].price_ticks);
                EXPECT_EQ(fast_bids[j].total_qty, naive_bids[j].total_qty);
                EXPECT_EQ(fast_bids[j].order_count, naive_bids[j].order_count);
            }
            for (std::size_t j = 0; j < fast_asks.size(); ++j) {
                EXPECT_EQ(fast_asks[j].price_ticks, naive_asks[j].price_ticks);
                EXPECT_EQ(fast_asks[j].total_qty, naive_asks[j].total_qty);
                EXPECT_EQ(fast_asks[j].order_count, naive_asks[j].order_count);
            }
        }
    }
    EXPECT_TRUE(fast.verify_invariants());
}

}  // namespace
