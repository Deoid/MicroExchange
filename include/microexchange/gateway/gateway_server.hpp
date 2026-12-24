#pragma once

#include "microexchange/engine/exchange_engine.hpp"
#include "microexchange/sim/bots.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace microexchange::gateway {

struct GatewayConfig {
    std::string bind_address{"0.0.0.0"};
    std::uint16_t port{8080};
    bool enable_bots{true};
    std::uint32_t bot_interval_ms{500};
    std::size_t bot_steps_per_tick{6};
};

struct OrderRecord {
    core::OrderId order_id{0};
    core::OrderId client_order_id{0};
    core::AccountId account_id{0};
    core::SymbolId symbol_id{0};
    std::string ticker;
    core::Side side{core::Side::Buy};
    core::OrderType order_type{core::OrderType::Limit};
    core::PriceTicks price_ticks{0};
    core::Qty orig_qty{0};
    core::Qty filled_qty{0};
    core::Qty leaves_qty{0};
    std::string status;  // OPEN, PARTIAL, FILLED, CANCELED, REJECTED
    core::RejectReason reject_reason{core::RejectReason::None};
    core::SeqId seq_id{0};
};

class GatewayServer {
public:
    GatewayServer(GatewayConfig cfg, engine::ExchangeEngine& engine, sim::MarketSimulator& sim);
    ~GatewayServer();

    /// Run blocking Asio event loop (returns cleanly on SIGINT/SIGTERM or stop()).
    void run();
    void stop();

private:
    friend class WsSession;
    friend class HttpSession;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace microexchange::gateway
