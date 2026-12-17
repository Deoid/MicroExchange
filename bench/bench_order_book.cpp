#include "microexchange/core/order_book.hpp"

#include <benchmark/benchmark.h>
#include <cstdint>

namespace {

using namespace microexchange::core;

void BM_OrderBook_InsertAndCancel(benchmark::State& state) {
    OrderBook book(OrderBookConfig{.symbol_id = 1, .max_orders = 65536, .max_levels = 16384});
    MatchEventBuffer events;
    OrderId next_id = 1;
    SeqId seq = 1;

    for (auto _ : state) {
        const OrderId oid = next_id++;
        OrderCommand ins{};
        ins.seq_id = seq++;
        ins.symbol_id = 1;
        ins.account_id = 1;
        ins.order_id = oid;
        ins.type = CommandType::NewOrder;
        ins.order_type = OrderType::Limit;
        ins.side = Side::Buy;
        ins.price_ticks = 10000 - static_cast<PriceTicks>(oid % 64);
        ins.qty = 10;
        book.process(ins, events);

        OrderCommand cxl{};
        cxl.seq_id = seq++;
        cxl.symbol_id = 1;
        cxl.account_id = 1;
        cxl.order_id = oid;
        cxl.type = CommandType::CancelOrder;
        book.process(cxl, events);
        benchmark::DoNotOptimize(events.size());
    }
    state.SetItemsProcessed(state.iterations() * 2);
}

void BM_OrderBook_CrossAndMatch(benchmark::State& state) {
    OrderBook book(OrderBookConfig{.symbol_id = 1, .max_orders = 65536, .max_levels = 16384});
    MatchEventBuffer events;
    OrderId next_id = 1;
    SeqId seq = 1;

    // Seed resting book
    for (int i = 0; i < 50; ++i) {
        OrderCommand ask{};
        ask.seq_id = seq++;
        ask.symbol_id = 1;
        ask.account_id = 1;
        ask.order_id = next_id++;
        ask.type = CommandType::NewOrder;
        ask.order_type = OrderType::Limit;
        ask.side = Side::Sell;
        ask.price_ticks = 20000 + i;
        ask.qty = 1000000;
        book.process(ask, events);
    }

    for (auto _ : state) {
        OrderCommand buy{};
        buy.seq_id = seq++;
        buy.symbol_id = 1;
        buy.account_id = 2;
        buy.order_id = next_id++;
        buy.type = CommandType::NewOrder;
        buy.order_type = OrderType::Limit;
        buy.side = Side::Buy;
        buy.price_ticks = 20000;
        buy.qty = 1;
        book.process(buy, events);

        // Replenish occasionally so resting level never empties
        if ((seq & 1023U) == 0U) {
            OrderCommand ask{};
            ask.seq_id = seq++;
            ask.symbol_id = 1;
            ask.account_id = 1;
            ask.order_id = next_id++;
            ask.type = CommandType::NewOrder;
            ask.order_type = OrderType::Limit;
            ask.side = Side::Sell;
            ask.price_ticks = 20000;
            ask.qty = 2048;
            book.process(ask, events);
        }
        benchmark::DoNotOptimize(events.size());
    }
    state.SetItemsProcessed(state.iterations());
}

BENCHMARK(BM_OrderBook_InsertAndCancel);
BENCHMARK(BM_OrderBook_CrossAndMatch);

}  // namespace

BENCHMARK_MAIN();
