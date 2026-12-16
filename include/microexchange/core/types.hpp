#pragma once

#include <cstdint>
#include <limits>
#include <type_traits>

namespace microexchange::core {

/// Monetary amount in integer paise (1 INR = 100 paise). Never use float/double.
using Paise = std::int64_t;

/// Discrete price in integer ticks. Actual value in paise = ticks * tick_size_paise.
using PriceTicks = std::int64_t;

/// Share quantity in integer units (lot multiples validated at order entry).
using Qty = std::int64_t;

using OrderId = std::uint64_t;
using SeqId = std::uint64_t;
using AccountId = std::uint64_t;
using SymbolId = std::uint32_t;
using TimestampNs = std::uint64_t;

inline constexpr Paise kPaisePerInr = 100;

static_assert(std::is_integral_v<Paise>, "Paise must be an integral type");
static_assert(std::is_integral_v<PriceTicks>, "PriceTicks must be an integral type");
static_assert(std::is_integral_v<Qty>, "Qty must be an integral type");
static_assert(sizeof(Paise) == 8 && sizeof(PriceTicks) == 8 && sizeof(Qty) == 8);

enum class Side : std::uint8_t {
    Buy = 0,
    Sell = 1,
};

enum class OrderType : std::uint8_t {
    Limit = 0,
    Market = 1,
    Ioc = 2,
    Fok = 3,
    PostOnly = 4,
};

enum class TimeInForce : std::uint8_t {
    Day = 0,
    Ioc = 1,
    Fok = 2,
};

/// Convert whole INR rupees and optional paise into total paise without floating point.
/// Precondition: paise in [0, 99] for positive rupees (or [-99, 0] for negative).
constexpr Paise inr_to_paise(std::int64_t rupees, std::int64_t paise = 0) noexcept {
    return (rupees * kPaisePerInr) + paise;
}

/// Safe signed 64-bit multiplication check for price_paise * qty notional computation.
constexpr bool checked_notional(Paise unit_price_paise, Qty qty, Paise& out_notional) noexcept {
    if (unit_price_paise == 0 || qty == 0) {
        out_notional = 0;
        return true;
    }
    if (unit_price_paise < 0 || qty < 0) {
        return false;
    }
    if (unit_price_paise > std::numeric_limits<Paise>::max() / qty) {
        return false;
    }
    out_notional = unit_price_paise * qty;
    return true;
}

const char* version_string() noexcept;

}  // namespace microexchange::core
