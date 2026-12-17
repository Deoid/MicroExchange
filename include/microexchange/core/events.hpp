#pragma once

#include "microexchange/core/types.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace microexchange::core {

enum class CommandType : std::uint8_t {
    NewOrder = 0,
    CancelOrder = 1,
    ReplaceOrder = 2,
    SetSymbolState = 3,
};

enum class SymbolState : std::uint8_t {
    PreOpen = 0,
    Open = 1,
    Halted = 2,
    Closed = 3,
};

enum class RejectReason : std::uint16_t {
    None = 0,
    InvalidQty = 1,
    InvalidPrice = 2,
    InvalidTickSize = 3,
    InvalidLotSize = 4,
    UnknownSymbol = 5,
    UnknownOrder = 6,
    DuplicateOrderId = 7,
    MarketHalted = 8,
    MarketClosed = 9,
    PriceBandBreach = 10,
    InsufficientBalance = 11,
    InsufficientPosition = 12,
    RiskMaxOrderSize = 13,
    RiskMaxPosition = 14,
    FatFinger = 15,
    PostOnlyWouldCross = 16,
    FokInsufficientLiquidity = 17,
    SelfTradePrevented = 18,
    QueueFull = 19,
    RateLimited = 20,
    IdempotentReplay = 21,
    BookCapacityExceeded = 22,
};

enum class EventType : std::uint8_t {
    OrderAccepted = 0,
    OrderRejected = 1,
    Trade = 2,
    OrderCanceled = 3,
    OrderReplaced = 4,
    SymbolStateChanged = 5,
};

struct OrderCommand {
    SeqId seq_id{0};
    TimestampNs timestamp_ns{0};
    AccountId account_id{0};
    OrderId order_id{0};
    OrderId client_order_id{0};
    SymbolId symbol_id{0};
    PriceTicks price_ticks{0};
    Qty qty{0};
    CommandType type{CommandType::NewOrder};
    Side side{Side::Buy};
    OrderType order_type{OrderType::Limit};
    TimeInForce tif{TimeInForce::Day};
    SymbolState target_state{SymbolState::Open};
    std::array<std::uint8_t, 3> reserved{};
};

static_assert(std::is_trivially_copyable_v<OrderCommand>);

struct EngineEvent {
    SeqId seq_id{0};
    TimestampNs timestamp_ns{0};
    OrderId order_id{0};
    OrderId maker_order_id{0};
    AccountId account_id{0};
    AccountId counter_account_id{0};
    PriceTicks price_ticks{0};
    Qty qty{0};
    Qty leaves_qty{0};
    SymbolId symbol_id{0};
    RejectReason reject_reason{RejectReason::None};
    EventType type{EventType::OrderAccepted};
    Side side{Side::Buy};
    SymbolState symbol_state{SymbolState::Open};
    std::array<std::uint8_t, 7> reserved{};

    [[nodiscard]] constexpr bool operator==(const EngineEvent& other) const noexcept = default;
};

static_assert(std::is_trivially_copyable_v<EngineEvent>);

/// Fixed-capacity stack/arena buffer for events produced by a single command.
/// Avoids heap allocations on the matching hot path.
template <std::size_t Capacity>
struct FixedEventBuffer {
    std::array<EngineEvent, Capacity> data{};
    std::size_t count{0};
    bool overflowed{false};

    void clear() noexcept {
        count = 0;
        overflowed = false;
    }

    bool push(const EngineEvent& ev) noexcept {
        if (count >= Capacity) {
            overflowed = true;
            return false;
        }
        data[count++] = ev;
        return true;
    }

    [[nodiscard]] const EngineEvent* begin() const noexcept { return data.data(); }
    [[nodiscard]] const EngineEvent* end() const noexcept { return data.data() + count; }
    [[nodiscard]] std::size_t size() const noexcept { return count; }
    [[nodiscard]] bool empty() const noexcept { return count == 0; }
};

using MatchEventBuffer = FixedEventBuffer<2048>;

}  // namespace microexchange::core
