#pragma once

#include "microexchange/core/events.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace microexchange::proto {

inline constexpr std::uint16_t kWireMagic = 0x4D58U;  // 'MX'
inline constexpr std::uint16_t kWireVersion = 1;

enum class WireMsgType : std::uint16_t {
    OrderCommand = 1,
    EngineEvent = 2,
};

inline constexpr std::size_t kWireHeaderBytes = 8;
inline constexpr std::size_t kCommandPayloadBytes = 65;
inline constexpr std::size_t kEventPayloadBytes = 81;

namespace detail {

template <typename T>
inline void put_le(std::uint8_t* dst, T v) noexcept {
    const auto u = static_cast<std::make_unsigned_t<T>>(v);
    for (std::size_t i = 0; i < sizeof(T); ++i) {
        dst[i] = static_cast<std::uint8_t>((u >> (i * 8U)) & 0xffU);
    }
}

template <typename T>
inline T get_le(const std::uint8_t* src) noexcept {
    std::make_unsigned_t<T> u = 0;
    for (std::size_t i = 0; i < sizeof(T); ++i) {
        u |= static_cast<std::make_unsigned_t<T>>(src[i]) << (i * 8U);
    }
    return static_cast<T>(u);
}

}  // namespace detail

using EncodedCommandFrame = std::array<std::uint8_t, kWireHeaderBytes + kCommandPayloadBytes>;
using EncodedEventFrame = std::array<std::uint8_t, kWireHeaderBytes + kEventPayloadBytes>;

inline EncodedCommandFrame encode_command_frame(const core::OrderCommand& cmd) noexcept {
    EncodedCommandFrame f{};
    detail::put_le<std::uint16_t>(f.data() + 0, kWireMagic);
    detail::put_le<std::uint16_t>(f.data() + 2, kWireVersion);
    detail::put_le<std::uint16_t>(f.data() + 4, static_cast<std::uint16_t>(WireMsgType::OrderCommand));
    detail::put_le<std::uint16_t>(f.data() + 6, static_cast<std::uint16_t>(kCommandPayloadBytes));

    std::uint8_t* p = f.data() + kWireHeaderBytes;
    detail::put_le<std::uint64_t>(p + 0, cmd.seq_id);
    detail::put_le<std::uint64_t>(p + 8, cmd.timestamp_ns);
    detail::put_le<std::uint64_t>(p + 16, cmd.account_id);
    detail::put_le<std::uint64_t>(p + 24, cmd.order_id);
    detail::put_le<std::uint64_t>(p + 32, cmd.client_order_id);
    detail::put_le<std::uint32_t>(p + 40, cmd.symbol_id);
    detail::put_le<std::int64_t>(p + 44, cmd.price_ticks);
    detail::put_le<std::int64_t>(p + 52, cmd.qty);
    p[60] = static_cast<std::uint8_t>(cmd.type);
    p[61] = static_cast<std::uint8_t>(cmd.side);
    p[62] = static_cast<std::uint8_t>(cmd.order_type);
    p[63] = static_cast<std::uint8_t>(cmd.tif);
    p[64] = static_cast<std::uint8_t>(cmd.target_state);
    return f;
}

inline bool decode_command_frame(const std::uint8_t* data,
                                 std::size_t len,
                                 core::OrderCommand& out_cmd) noexcept {
    if (data == nullptr || len != kWireHeaderBytes + kCommandPayloadBytes) {
        return false;
    }
    if (detail::get_le<std::uint16_t>(data + 0) != kWireMagic ||
        detail::get_le<std::uint16_t>(data + 2) != kWireVersion ||
        detail::get_le<std::uint16_t>(data + 4) != static_cast<std::uint16_t>(WireMsgType::OrderCommand) ||
        detail::get_le<std::uint16_t>(data + 6) != kCommandPayloadBytes) {
        return false;
    }
    const std::uint8_t* p = data + kWireHeaderBytes;
    if (p[60] > static_cast<std::uint8_t>(core::CommandType::SetSymbolState) ||
        p[61] > static_cast<std::uint8_t>(core::Side::Sell) ||
        p[62] > static_cast<std::uint8_t>(core::OrderType::PostOnly) ||
        p[63] > static_cast<std::uint8_t>(core::TimeInForce::Fok) ||
        p[64] > static_cast<std::uint8_t>(core::SymbolState::Closed)) {
        return false;
    }

    out_cmd = core::OrderCommand{};
    out_cmd.seq_id = detail::get_le<std::uint64_t>(p + 0);
    out_cmd.timestamp_ns = detail::get_le<std::uint64_t>(p + 8);
    out_cmd.account_id = detail::get_le<std::uint64_t>(p + 16);
    out_cmd.order_id = detail::get_le<std::uint64_t>(p + 24);
    out_cmd.client_order_id = detail::get_le<std::uint64_t>(p + 32);
    out_cmd.symbol_id = detail::get_le<std::uint32_t>(p + 40);
    out_cmd.price_ticks = detail::get_le<std::int64_t>(p + 44);
    out_cmd.qty = detail::get_le<std::int64_t>(p + 52);
    out_cmd.type = static_cast<core::CommandType>(p[60]);
    out_cmd.side = static_cast<core::Side>(p[61]);
    out_cmd.order_type = static_cast<core::OrderType>(p[62]);
    out_cmd.tif = static_cast<core::TimeInForce>(p[63]);
    out_cmd.target_state = static_cast<core::SymbolState>(p[64]);
    return true;
}

inline EncodedEventFrame encode_event_frame(const core::EngineEvent& ev) noexcept {
    EncodedEventFrame f{};
    detail::put_le<std::uint16_t>(f.data() + 0, kWireMagic);
    detail::put_le<std::uint16_t>(f.data() + 2, kWireVersion);
    detail::put_le<std::uint16_t>(f.data() + 4, static_cast<std::uint16_t>(WireMsgType::EngineEvent));
    detail::put_le<std::uint16_t>(f.data() + 6, static_cast<std::uint16_t>(kEventPayloadBytes));

    std::uint8_t* p = f.data() + kWireHeaderBytes;
    detail::put_le<std::uint64_t>(p + 0, ev.seq_id);
    detail::put_le<std::uint64_t>(p + 8, ev.timestamp_ns);
    detail::put_le<std::uint64_t>(p + 16, ev.order_id);
    detail::put_le<std::uint64_t>(p + 24, ev.maker_order_id);
    detail::put_le<std::uint64_t>(p + 32, ev.account_id);
    detail::put_le<std::uint64_t>(p + 40, ev.counter_account_id);
    detail::put_le<std::int64_t>(p + 48, ev.price_ticks);
    detail::put_le<std::int64_t>(p + 56, ev.qty);
    detail::put_le<std::int64_t>(p + 64, ev.leaves_qty);
    detail::put_le<std::uint32_t>(p + 72, ev.symbol_id);
    detail::put_le<std::uint16_t>(p + 76, static_cast<std::uint16_t>(ev.reject_reason));
    p[78] = static_cast<std::uint8_t>(ev.type);
    p[79] = static_cast<std::uint8_t>(ev.side);
    p[80] = static_cast<std::uint8_t>(ev.symbol_state);
    return f;
}

inline bool decode_event_frame(const std::uint8_t* data,
                               std::size_t len,
                               core::EngineEvent& out_ev) noexcept {
    if (data == nullptr || len != kWireHeaderBytes + kEventPayloadBytes) {
        return false;
    }
    if (detail::get_le<std::uint16_t>(data + 0) != kWireMagic ||
        detail::get_le<std::uint16_t>(data + 2) != kWireVersion ||
        detail::get_le<std::uint16_t>(data + 4) != static_cast<std::uint16_t>(WireMsgType::EngineEvent) ||
        detail::get_le<std::uint16_t>(data + 6) != kEventPayloadBytes) {
        return false;
    }
    const std::uint8_t* p = data + kWireHeaderBytes;
    const std::uint16_t rej = detail::get_le<std::uint16_t>(p + 76);
    if (rej > static_cast<std::uint16_t>(core::RejectReason::BookCapacityExceeded) ||
        p[78] > static_cast<std::uint8_t>(core::EventType::SymbolStateChanged) ||
        p[79] > static_cast<std::uint8_t>(core::Side::Sell) ||
        p[80] > static_cast<std::uint8_t>(core::SymbolState::Closed)) {
        return false;
    }

    out_ev = core::EngineEvent{};
    out_ev.seq_id = detail::get_le<std::uint64_t>(p + 0);
    out_ev.timestamp_ns = detail::get_le<std::uint64_t>(p + 8);
    out_ev.order_id = detail::get_le<std::uint64_t>(p + 16);
    out_ev.maker_order_id = detail::get_le<std::uint64_t>(p + 24);
    out_ev.account_id = detail::get_le<std::uint64_t>(p + 32);
    out_ev.counter_account_id = detail::get_le<std::uint64_t>(p + 40);
    out_ev.price_ticks = detail::get_le<std::int64_t>(p + 48);
    out_ev.qty = detail::get_le<std::int64_t>(p + 56);
    out_ev.leaves_qty = detail::get_le<std::int64_t>(p + 64);
    out_ev.symbol_id = detail::get_le<std::uint32_t>(p + 72);
    out_ev.reject_reason = static_cast<core::RejectReason>(rej);
    out_ev.type = static_cast<core::EventType>(p[78]);
    out_ev.side = static_cast<core::Side>(p[79]);
    out_ev.symbol_state = static_cast<core::SymbolState>(p[80]);
    return true;
}

}  // namespace microexchange::proto
