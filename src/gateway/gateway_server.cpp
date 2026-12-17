#include "microexchange/gateway/gateway_server.hpp"
#include "microexchange/gateway/json_lite.hpp"

#include <boost/asio/dispatch.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/signal_set.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/websocket.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <deque>
#include <iostream>
#include <sstream>
#include <unordered_set>

namespace microexchange::gateway {

namespace asio = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
namespace ws = beast::websocket;
using tcp = asio::ip::tcp;

namespace {

const char* reject_reason_name(core::RejectReason r) noexcept {
    switch (r) {
        case core::RejectReason::None: return "None";
        case core::RejectReason::InvalidQty: return "InvalidQty";
        case core::RejectReason::InvalidPrice: return "InvalidPrice";
        case core::RejectReason::InvalidTickSize: return "InvalidTickSize";
        case core::RejectReason::InvalidLotSize: return "InvalidLotSize";
        case core::RejectReason::UnknownSymbol: return "UnknownSymbol";
        case core::RejectReason::UnknownOrder: return "UnknownOrder";
        case core::RejectReason::DuplicateOrderId: return "DuplicateOrderId";
        case core::RejectReason::MarketHalted: return "MarketHalted";
        case core::RejectReason::MarketClosed: return "MarketClosed";
        case core::RejectReason::PriceBandBreach: return "PriceBandBreach";
        case core::RejectReason::InsufficientBalance: return "InsufficientBalance";
        case core::RejectReason::InsufficientPosition: return "InsufficientPosition";
        case core::RejectReason::RiskMaxOrderSize: return "RiskMaxOrderSize";
        case core::RejectReason::RiskMaxPosition: return "RiskMaxPosition";
        case core::RejectReason::FatFinger: return "FatFinger";
        case core::RejectReason::PostOnlyWouldCross: return "PostOnlyWouldCross";
        case core::RejectReason::FokInsufficientLiquidity: return "FokInsufficientLiquidity";
        case core::RejectReason::SelfTradePrevented: return "SelfTradePrevented";
        case core::RejectReason::QueueFull: return "QueueFull";
        case core::RejectReason::RateLimited: return "RateLimited";
        case core::RejectReason::IdempotentReplay: return "IdempotentReplay";
        case core::RejectReason::BookCapacityExceeded: return "BookCapacityExceeded";
    }
    return "Unknown";
}

const char* event_type_name(core::EventType t) noexcept {
    switch (t) {
        case core::EventType::OrderAccepted: return "OrderAccepted";
        case core::EventType::OrderRejected: return "OrderRejected";
        case core::EventType::Trade: return "Trade";
        case core::EventType::OrderCanceled: return "OrderCanceled";
        case core::EventType::OrderReplaced: return "OrderReplaced";
        case core::EventType::SymbolStateChanged: return "SymbolStateChanged";
    }
    return "Unknown";
}

const char* symbol_state_name(core::SymbolState s) noexcept {
    switch (s) {
        case core::SymbolState::PreOpen: return "PRE_OPEN";
        case core::SymbolState::Open: return "OPEN";
        case core::SymbolState::Halted: return "HALTED";
        case core::SymbolState::Closed: return "CLOSED";
    }
    return "UNKNOWN";
}

std::uint64_t steady_now_ns() noexcept {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

std::string query_param(const std::string& target, const std::string& key) {
    const auto qpos = target.find('?');
    if (qpos == std::string::npos) {
        return "";
    }
    std::string query = target.substr(qpos + 1);
    std::size_t start = 0;
    while (start < query.size()) {
        auto amp = query.find('&', start);
        if (amp == std::string::npos) {
            amp = query.size();
        }
        const auto eq = query.find('=', start);
        if (eq != std::string::npos && eq < amp) {
            if (query.compare(start, eq - start, key) == 0) {
                return query.substr(eq + 1, amp - eq - 1);
            }
        }
        start = amp + 1;
    }
    return "";
}

std::string path_only(const std::string& target) {
    const auto qpos = target.find('?');
    return (qpos == std::string::npos) ? target : target.substr(0, qpos);
}

}  // namespace

class WsSession;

struct GatewayServer::Impl {
    GatewayConfig cfg;
    engine::ExchangeEngine& engine;
    sim::MarketSimulator& sim;

    asio::io_context ioc{1};
    tcp::acceptor acceptor{ioc};
    asio::steady_timer bot_timer{ioc};
    asio::signal_set signals{ioc, SIGINT, SIGTERM};

    core::OrderId next_gateway_order_id{1};
    std::unordered_map<core::OrderId, OrderRecord> orders;
    std::vector<core::OrderId> recent_order_ids;
    std::unordered_set<std::shared_ptr<WsSession>> ws_clients;
    bool stopped{false};

    Impl(GatewayConfig c, engine::ExchangeEngine& e, sim::MarketSimulator& s)
        : cfg(std::move(c)), engine(e), sim(s) {
        next_gateway_order_id = std::max<core::OrderId>(1, engine.last_seq_id() + 500000ULL);
    }

    void start_accept();
    void schedule_bots();
    void broadcast_text(const std::string& msg);

    std::string build_health_json() const;
    std::string build_symbols_json() const;
    std::string build_book_json(const std::string& ticker, std::size_t depth) const;
    std::string build_trades_json(const std::string& ticker, std::size_t limit) const;
    std::string build_account_json(core::AccountId account_id) const;
    std::string build_snapshot_ws_json(const std::string& ticker) const;

    void track_events(const core::OrderCommand& cmd,
                      const std::string& ticker,
                      const core::EngineEvent* events,
                      std::size_t count);
    std::string events_to_json_array(const core::EngineEvent* events, std::size_t count) const;

    std::string handle_new_order_json(const JsonValue& body);
    std::string handle_cancel_order_json(const JsonValue& body);
    http::response<http::string_body> handle_http(http::request<http::string_body>&& req);
};

class WsSession : public std::enable_shared_from_this<WsSession> {
public:
    WsSession(tcp::socket socket, GatewayServer::Impl& srv)
        : ws_(std::move(socket)), srv_(srv) {}

    void start(http::request<http::string_body> req) {
        ws_.set_option(ws::stream_base::timeout::suggested(beast::role_type::server));
        ws_.async_accept(req, [self = shared_from_this()](beast::error_code ec) {
            if (ec) {
                return;
            }
            self->srv_.ws_clients.insert(self);
            self->send_text(self->srv_.build_snapshot_ws_json("KITE"));
            self->do_read();
        });
    }

    void send_text(const std::string& msg) {
        if (write_queue_.size() >= 128) {
            return;  // Bounded queue load shedding for slow WS consumer
        }
        const bool writing = !write_queue_.empty();
        write_queue_.push_back(msg);
        if (!writing) {
            do_write();
        }
    }

    void close() {
        beast::error_code ec;
        ws_.next_layer().socket().close(ec);
    }

private:
    void do_read() {
        ws_.async_read(buffer_, [self = shared_from_this()](beast::error_code ec, std::size_t) {
            if (ec) {
                self->srv_.ws_clients.erase(self);
                return;
            }
            const std::string payload = beast::buffers_to_string(self->buffer_.data());
            self->buffer_.consume(self->buffer_.size());

            JsonValue doc;
            std::string err;
            if (parse_json(payload, doc, err)) {
                std::string op;
                if (doc.get_string("op", op)) {
                    if (op == "new_order") {
                        self->send_text(self->srv_.handle_new_order_json(doc));
                    } else if (op == "cancel_order") {
                        self->send_text(self->srv_.handle_cancel_order_json(doc));
                    } else if (op == "snapshot") {
                        std::string sym = "KITE";
                        (void)doc.get_string("symbol", sym);
                        self->send_text(self->srv_.build_snapshot_ws_json(sym));
                    }
                }
            }
            self->do_read();
        });
    }

    void do_write() {
        ws_.text(true);
        ws_.async_write(asio::buffer(write_queue_.front()),
                        [self = shared_from_this()](beast::error_code ec, std::size_t) {
                            if (ec) {
                                self->srv_.ws_clients.erase(self);
                                return;
                            }
                            self->write_queue_.pop_front();
                            if (!self->write_queue_.empty()) {
                                self->do_write();
                            }
                        });
    }

    ws::stream<beast::tcp_stream> ws_;
    GatewayServer::Impl& srv_;
    beast::flat_buffer buffer_;
    std::deque<std::string> write_queue_;
};

class HttpSession : public std::enable_shared_from_this<HttpSession> {
public:
    HttpSession(tcp::socket socket, GatewayServer::Impl& srv)
        : stream_(std::move(socket)), srv_(srv) {}

    void start() { do_read(); }

private:
    void do_read() {
        req_ = {};
        stream_.expires_after(std::chrono::seconds(15));
        http::async_read(stream_, buffer_, req_,
                         [self = shared_from_this()](beast::error_code ec, std::size_t) {
                             if (ec) {
                                 return;
                             }
                             if (ws::is_upgrade(self->req_)) {
                                 std::make_shared<WsSession>(
                                     self->stream_.release_socket(), self->srv_)
                                     ->start(std::move(self->req_));
                                 return;
                             }
                             self->do_write(self->srv_.handle_http(std::move(self->req_)));
                         });
    }

    void do_write(http::response<http::string_body> res) {
        const bool keep_alive = res.keep_alive();
        auto sp = std::make_shared<http::response<http::string_body>>(std::move(res));
        http::async_write(stream_, *sp,
                          [self = shared_from_this(), sp, keep_alive](beast::error_code ec,
                                                                      std::size_t) {
                              if (ec || !keep_alive) {
                                  beast::error_code ign;
                                  self->stream_.socket().shutdown(tcp::socket::shutdown_send, ign);
                                  return;
                              }
                              self->do_read();
                          });
    }

    beast::tcp_stream stream_;
    GatewayServer::Impl& srv_;
    beast::flat_buffer buffer_;
    http::request<http::string_body> req_;
};

void GatewayServer::Impl::start_accept() {
    acceptor.async_accept([this](beast::error_code ec, tcp::socket socket) {
        if (!ec && !stopped) {
            std::make_shared<HttpSession>(std::move(socket), *this)->start();
        }
        if (!stopped && acceptor.is_open()) {
            start_accept();
        }
    });
}

void GatewayServer::Impl::schedule_bots() {
    if (!cfg.enable_bots || stopped) {
        return;
    }
    bot_timer.expires_after(std::chrono::milliseconds(cfg.bot_interval_ms));
    bot_timer.async_wait([this](beast::error_code ec) {
        if (ec || stopped) {
            return;
        }
        std::vector<core::EngineEvent> events;
        std::string err;
        if (sim.step(engine, cfg.bot_steps_per_tick, &events, err) && !events.empty()) {
            std::ostringstream oss;
            oss << "{\"type\":\"tick\",\"seq_id\":" << engine.last_seq_id()
                << ",\"events\":" << events_to_json_array(events.data(), events.size())
                << "}";
            broadcast_text(oss.str());
        }
        schedule_bots();
    });
}

void GatewayServer::Impl::broadcast_text(const std::string& msg) {
    for (auto it = ws_clients.begin(); it != ws_clients.end();) {
        auto current = it++;
        (*current)->send_text(msg);
    }
}

std::string GatewayServer::Impl::build_health_json() const {
    std::ostringstream oss;
    oss << "{\"status\":\"ok\",\"last_seq_id\":" << engine.last_seq_id()
        << ",\"total_trades\":" << engine.total_trades()
        << ",\"invariants_ok\":" << (engine.verify_all_invariants() ? "true" : "false")
        << "}";
    return oss.str();
}

std::string GatewayServer::Impl::build_symbols_json() const {
    std::ostringstream oss;
    oss << "{\"symbols\":[";
    const auto ids = engine.symbol_ids();
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const auto* spec = engine.find_symbol(ids[i]);
        const auto* book = engine.find_book(ids[i]);
        if (spec == nullptr || book == nullptr) {
            continue;
        }
        if (i > 0) oss << ",";
        oss << "{\"symbol_id\":" << spec->symbol_id
            << ",\"ticker\":\"" << json_escape(spec->ticker) << "\""
            << ",\"tick_size_paise\":" << spec->tick_size_paise
            << ",\"lot_size\":" << spec->lot_size
            << ",\"reference_ticks\":" << spec->reference_ticks
            << ",\"best_bid_ticks\":"
            << (book->best_bid().has_value() ? std::to_string(*book->best_bid()) : "null")
            << ",\"best_ask_ticks\":"
            << (book->best_ask().has_value() ? std::to_string(*book->best_ask()) : "null")
            << ",\"state\":\"" << symbol_state_name(book->state()) << "\"}";
    }
    oss << "]}";
    return oss.str();
}

std::string GatewayServer::Impl::build_book_json(const std::string& ticker, std::size_t depth) const {
    const auto* spec = engine.find_symbol_by_ticker(ticker);
    if (spec == nullptr) {
        return "{\"error\":\"UnknownSymbol\"}";
    }
    const auto* book = engine.find_book(spec->symbol_id);
    if (book == nullptr) {
        return "{\"error\":\"UnknownSymbol\"}";
    }

    std::vector<core::BookLevelView> bids, asks;
    book->snapshot_l2(depth, bids, asks);

    std::ostringstream oss;
    oss << "{\"symbol\":\"" << json_escape(spec->ticker)
        << "\",\"symbol_id\":" << spec->symbol_id
        << ",\"tick_size_paise\":" << spec->tick_size_paise
        << ",\"seq_id\":" << engine.last_seq_id()
        << ",\"bids\":[";
    for (std::size_t i = 0; i < bids.size(); ++i) {
        if (i > 0) oss << ",";
        oss << "{\"price_ticks\":" << bids[i].price_ticks
            << ",\"price_paise\":" << (bids[i].price_ticks * spec->tick_size_paise)
            << ",\"qty\":" << bids[i].total_qty
            << ",\"orders\":" << bids[i].order_count << "}";
    }
    oss << "],\"asks\":[";
    for (std::size_t i = 0; i < asks.size(); ++i) {
        if (i > 0) oss << ",";
        oss << "{\"price_ticks\":" << asks[i].price_ticks
            << ",\"price_paise\":" << (asks[i].price_ticks * spec->tick_size_paise)
            << ",\"qty\":" << asks[i].total_qty
            << ",\"orders\":" << asks[i].order_count << "}";
    }
    oss << "]}";
    return oss.str();
}

std::string GatewayServer::Impl::build_trades_json(const std::string& ticker, std::size_t limit) const {
    const auto* spec = ticker.empty() ? nullptr : engine.find_symbol_by_ticker(ticker);
    const auto& all = engine.recent_trades();
    std::ostringstream oss;
    oss << "{\"trades\":[";
    std::size_t emitted = 0;
    for (auto it = all.rbegin(); it != all.rend() && emitted < limit; ++it) {
        if (spec != nullptr && it->symbol_id != spec->symbol_id) {
            continue;
        }
        const auto* sym = engine.find_symbol(it->symbol_id);
        if (sym == nullptr) {
            continue;
        }
        if (emitted > 0) oss << ",";
        oss << "{\"seq_id\":" << it->seq_id
            << ",\"symbol\":\"" << json_escape(sym->ticker) << "\""
            << ",\"side\":\"" << (it->side == core::Side::Buy ? "BUY" : "SELL") << "\""
            << ",\"price_ticks\":" << it->price_ticks
            << ",\"price_paise\":" << (it->price_ticks * sym->tick_size_paise)
            << ",\"qty\":" << it->qty
            << ",\"timestamp_ns\":" << it->timestamp_ns << "}";
        ++emitted;
    }
    oss << "]}";
    return oss.str();
}

std::string GatewayServer::Impl::build_account_json(core::AccountId account_id) const {
    const auto* acc = engine.ledger().find_account(account_id);
    if (acc == nullptr) {
        return "{\"error\":\"UnknownAccount\"}";
    }
    std::ostringstream oss;
    oss << "{\"account_id\":" << acc->account_id
        << ",\"cash_available_paise\":" << acc->cash_available
        << ",\"cash_locked_paise\":" << acc->cash_locked
        << ",\"positions\":[";
    bool first_pos = true;
    for (const auto& [sym_id, pos] : acc->positions) {
        const auto* spec = engine.find_symbol(sym_id);
        if (spec == nullptr) continue;
        if (!first_pos) oss << ",";
        first_pos = false;
        oss << "{\"symbol_id\":" << sym_id
            << ",\"symbol\":\"" << json_escape(spec->ticker) << "\""
            << ",\"shares_available\":" << pos.shares_available
            << ",\"shares_locked\":" << pos.shares_locked
            << ",\"realized_pnl_paise\":" << pos.realized_pnl_paise << "}";
    }
    oss << "],\"orders\":[";
    std::size_t emitted = 0;
    for (auto it = recent_order_ids.rbegin(); it != recent_order_ids.rend() && emitted < 100; ++it) {
        const auto oit = orders.find(*it);
        if (oit == orders.end() || oit->second.account_id != account_id) {
            continue;
        }
        const auto& ord = oit->second;
        if (emitted > 0) oss << ",";
        oss << "{\"order_id\":" << ord.order_id
            << ",\"client_order_id\":" << ord.client_order_id
            << ",\"symbol\":\"" << json_escape(ord.ticker) << "\""
            << ",\"side\":\"" << (ord.side == core::Side::Buy ? "BUY" : "SELL") << "\""
            << ",\"order_type\":\"" << (ord.order_type == core::OrderType::Market ? "MARKET" : "LIMIT") << "\""
            << ",\"price_ticks\":" << ord.price_ticks
            << ",\"orig_qty\":" << ord.orig_qty
            << ",\"filled_qty\":" << ord.filled_qty
            << ",\"leaves_qty\":" << ord.leaves_qty
            << ",\"status\":\"" << ord.status << "\""
            << ",\"seq_id\":" << ord.seq_id << "}";
        ++emitted;
    }
    oss << "]}";
    return oss.str();
}

std::string GatewayServer::Impl::build_snapshot_ws_json(const std::string& ticker) const {
    std::ostringstream oss;
    oss << "{\"type\":\"snapshot\",\"seq_id\":" << engine.last_seq_id()
        << ",\"symbols\":" << build_symbols_json()
        << ",\"book\":" << build_book_json(ticker, 15)
        << ",\"trades\":" << build_trades_json(ticker, 40)
        << ",\"account\":" << build_account_json(1) << "}";
    return oss.str();
}

void GatewayServer::Impl::track_events(const core::OrderCommand& cmd,
                                       const std::string& ticker,
                                       const core::EngineEvent* events,
                                       std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) {
        const auto& ev = events[i];
        if (ev.type == core::EventType::OrderAccepted) {
            OrderRecord rec{};
            rec.order_id = ev.order_id;
            rec.client_order_id = cmd.client_order_id;
            rec.account_id = ev.account_id;
            rec.symbol_id = ev.symbol_id;
            rec.ticker = ticker;
            rec.side = ev.side;
            rec.order_type = cmd.order_type;
            rec.price_ticks = ev.price_ticks;
            rec.orig_qty = ev.qty;
            rec.leaves_qty = ev.leaves_qty;
            rec.status = "OPEN";
            rec.seq_id = ev.seq_id;
            orders[rec.order_id] = rec;
            recent_order_ids.push_back(rec.order_id);
        } else if (ev.type == core::EventType::OrderRejected && cmd.type == core::CommandType::NewOrder) {
            OrderRecord rec{};
            rec.order_id = ev.order_id;
            rec.client_order_id = cmd.client_order_id;
            rec.account_id = ev.account_id;
            rec.symbol_id = ev.symbol_id;
            rec.ticker = ticker;
            rec.side = ev.side;
            rec.order_type = cmd.order_type;
            rec.price_ticks = ev.price_ticks;
            rec.orig_qty = ev.qty;
            rec.status = "REJECTED";
            rec.reject_reason = ev.reject_reason;
            rec.seq_id = ev.seq_id;
            orders[rec.order_id] = rec;
            recent_order_ids.push_back(rec.order_id);
        } else if (ev.type == core::EventType::Trade) {
            if (auto it = orders.find(ev.order_id); it != orders.end()) {
                it->second.filled_qty += ev.qty;
                it->second.leaves_qty = ev.leaves_qty;
                it->second.status = (ev.leaves_qty == 0) ? "FILLED" : "PARTIAL";
            }
            if (auto it = orders.find(ev.maker_order_id); it != orders.end()) {
                it->second.filled_qty += ev.qty;
                it->second.leaves_qty -= ev.qty;
                it->second.status = (it->second.leaves_qty <= 0) ? "FILLED" : "PARTIAL";
            }
        } else if (ev.type == core::EventType::OrderCanceled) {
            if (auto it = orders.find(ev.order_id); it != orders.end()) {
                it->second.leaves_qty = 0;
                it->second.status = (it->second.filled_qty > 0) ? "PARTIAL_CANCELED" : "CANCELED";
            }
        }
    }
}

std::string GatewayServer::Impl::events_to_json_array(const core::EngineEvent* events,
                                                      std::size_t count) const {
    std::ostringstream oss;
    oss << "[";
    for (std::size_t i = 0; i < count; ++i) {
        const auto& ev = events[i];
        const auto* spec = engine.find_symbol(ev.symbol_id);
        if (i > 0) oss << ",";
        oss << "{\"seq_id\":" << ev.seq_id
            << ",\"type\":\"" << event_type_name(ev.type) << "\""
            << ",\"symbol\":\"" << (spec ? json_escape(spec->ticker) : "") << "\""
            << ",\"order_id\":" << ev.order_id
            << ",\"maker_order_id\":" << ev.maker_order_id
            << ",\"account_id\":" << ev.account_id
            << ",\"side\":\"" << (ev.side == core::Side::Buy ? "BUY" : "SELL") << "\""
            << ",\"price_ticks\":" << ev.price_ticks
            << ",\"qty\":" << ev.qty
            << ",\"leaves_qty\":" << ev.leaves_qty
            << ",\"reject_reason\":\"" << reject_reason_name(ev.reject_reason) << "\"}";
    }
    oss << "]";
    return oss.str();
}

std::string GatewayServer::Impl::handle_new_order_json(const JsonValue& body) {
    std::uint64_t account_id = 0;
    std::uint64_t client_order_id = 0;
    std::string symbol;
    std::string side_str;
    std::string type_str = "LIMIT";
    std::int64_t price_ticks = 0;
    std::int64_t qty = 0;

    if (!body.get_u64("account_id", account_id) ||
        !body.get_string("symbol", symbol) ||
        !body.get_string("side", side_str) ||
        !body.get_int("qty", qty)) {
        return "{\"ok\":false,\"error\":\"Missing required fields (account_id, symbol, side, qty)\"}";
    }
    (void)body.get_string("order_type", type_str);
    (void)body.get_int("price_ticks", price_ticks);
    (void)body.get_u64("client_order_id", client_order_id);

    const auto* spec = engine.find_symbol_by_ticker(symbol);
    if (spec == nullptr) {
        return "{\"ok\":false,\"reject_reason\":\"UnknownSymbol\"}";
    }
    if (side_str != "BUY" && side_str != "SELL") {
        return "{\"ok\":false,\"error\":\"Invalid side\"}";
    }
    if (type_str != "LIMIT" && type_str != "MARKET") {
        return "{\"ok\":false,\"error\":\"Invalid order_type\"}";
    }

    core::OrderCommand cmd{};
    cmd.timestamp_ns = steady_now_ns();
    cmd.account_id = account_id;
    cmd.order_id = next_gateway_order_id++;
    cmd.client_order_id = (client_order_id != 0) ? client_order_id : cmd.order_id;
    cmd.symbol_id = spec->symbol_id;
    cmd.type = core::CommandType::NewOrder;
    cmd.side = (side_str == "BUY") ? core::Side::Buy : core::Side::Sell;
    cmd.order_type = (type_str == "MARKET") ? core::OrderType::Market : core::OrderType::Limit;
    cmd.price_ticks = price_ticks;
    cmd.qty = qty;

    core::MatchEventBuffer events;
    std::string err;
    if (!engine.submit(cmd, events, err)) {
        return "{\"ok\":false,\"error\":\"" + json_escape(err) + "\"}";
    }

    track_events(cmd, spec->ticker, events.data.data(), events.size());
    const std::string ev_json = events_to_json_array(events.data.data(), events.size());
    broadcast_text("{\"type\":\"events\",\"seq_id\":" + std::to_string(engine.last_seq_id()) +
                   ",\"events\":" + ev_json + "}");

    const bool rejected = (events.size() == 1 && events.data[0].type == core::EventType::OrderRejected);
    std::ostringstream oss;
    oss << "{\"ok\":" << (rejected ? "false" : "true")
        << ",\"order_id\":" << cmd.order_id
        << ",\"seq_id\":" << engine.last_seq_id()
        << ",\"reject_reason\":\""
        << (rejected ? reject_reason_name(events.data[0].reject_reason) : "None")
        << "\",\"events\":" << ev_json << "}";
    return oss.str();
}

std::string GatewayServer::Impl::handle_cancel_order_json(const JsonValue& body) {
    std::uint64_t account_id = 0;
    std::uint64_t order_id = 0;
    std::string symbol;
    if (!body.get_u64("account_id", account_id) ||
        !body.get_u64("order_id", order_id) ||
        !body.get_string("symbol", symbol)) {
        return "{\"ok\":false,\"error\":\"Missing required fields (account_id, symbol, order_id)\"}";
    }
    const auto* spec = engine.find_symbol_by_ticker(symbol);
    if (spec == nullptr) {
        return "{\"ok\":false,\"reject_reason\":\"UnknownSymbol\"}";
    }

    core::OrderCommand cmd{};
    cmd.timestamp_ns = steady_now_ns();
    cmd.account_id = account_id;
    cmd.order_id = order_id;
    cmd.symbol_id = spec->symbol_id;
    cmd.type = core::CommandType::CancelOrder;

    core::MatchEventBuffer events;
    std::string err;
    if (!engine.submit(cmd, events, err)) {
        return "{\"ok\":false,\"error\":\"" + json_escape(err) + "\"}";
    }
    track_events(cmd, spec->ticker, events.data.data(), events.size());
    const std::string ev_json = events_to_json_array(events.data.data(), events.size());
    broadcast_text("{\"type\":\"events\",\"seq_id\":" + std::to_string(engine.last_seq_id()) +
                   ",\"events\":" + ev_json + "}");

    const bool rejected = (events.size() == 1 && events.data[0].type == core::EventType::OrderRejected);
    std::ostringstream oss;
    oss << "{\"ok\":" << (rejected ? "false" : "true")
        << ",\"seq_id\":" << engine.last_seq_id()
        << ",\"events\":" << ev_json << "}";
    return oss.str();
}

http::response<http::string_body> GatewayServer::Impl::handle_http(http::request<http::string_body>&& req) {
    auto make_res = [&](http::status status, const std::string& body) {
        http::response<http::string_body> res{status, req.version()};
        res.set(http::field::content_type, "application/json");
        res.set(http::field::access_control_allow_origin, "*");
        res.set(http::field::access_control_allow_methods, "GET, POST, OPTIONS");
        res.set(http::field::access_control_allow_headers, "Content-Type");
        res.keep_alive(req.keep_alive());
        res.body() = body;
        res.prepare_payload();
        return res;
    };

    if (req.method() == http::verb::options) {
        return make_res(http::status::no_content, "");
    }

    const std::string target(req.target());
    const std::string path = path_only(target);

    if (req.method() == http::verb::get && path == "/api/v1/health") {
        return make_res(http::status::ok, build_health_json());
    }
    if (req.method() == http::verb::get && path == "/api/v1/symbols") {
        return make_res(http::status::ok, build_symbols_json());
    }
    if (req.method() == http::verb::get && path == "/api/v1/book") {
        std::string sym = query_param(target, "symbol");
        if (sym.empty()) sym = "KITE";
        std::size_t depth = 15;
        if (const auto d = query_param(target, "depth"); !d.empty()) {
            try {
                depth = std::clamp<std::size_t>(std::stoull(d), 1, 50);
            } catch (...) {
                return make_res(http::status::bad_request, "{\"error\":\"Invalid depth\"}");
            }
        }
        return make_res(http::status::ok, build_book_json(sym, depth));
    }
    if (req.method() == http::verb::get && path == "/api/v1/trades") {
        const std::string sym = query_param(target, "symbol");
        return make_res(http::status::ok, build_trades_json(sym, 50));
    }
    if (req.method() == http::verb::get && path == "/api/v1/account") {
        core::AccountId acc_id = 1;
        if (const auto a = query_param(target, "account_id"); !a.empty()) {
            try {
                acc_id = std::stoull(a);
            } catch (...) {
                return make_res(http::status::bad_request, "{\"error\":\"Invalid account_id\"}");
            }
        }
        return make_res(http::status::ok, build_account_json(acc_id));
    }
    if (req.method() == http::verb::post && path == "/api/v1/orders") {
        JsonValue doc;
        std::string err;
        if (!parse_json(req.body(), doc, err)) {
            return make_res(http::status::bad_request,
                            "{\"ok\":false,\"error\":\"" + json_escape(err) + "\"}");
        }
        return make_res(http::status::ok, handle_new_order_json(doc));
    }
    if (req.method() == http::verb::post && path == "/api/v1/orders/cancel") {
        JsonValue doc;
        std::string err;
        if (!parse_json(req.body(), doc, err)) {
            return make_res(http::status::bad_request,
                            "{\"ok\":false,\"error\":\"" + json_escape(err) + "\"}");
        }
        return make_res(http::status::ok, handle_cancel_order_json(doc));
    }
    if (req.method() == http::verb::post && path == "/api/v1/sim/step") {
        std::vector<core::EngineEvent> events;
        std::string err;
        if (!sim.step(engine, 10, &events, err)) {
            return make_res(http::status::internal_server_error,
                            "{\"ok\":false,\"error\":\"" + json_escape(err) + "\"}");
        }
        return make_res(http::status::ok,
                        "{\"ok\":true,\"seq_id\":" + std::to_string(engine.last_seq_id()) + "}");
    }

    return make_res(http::status::not_found, "{\"error\":\"Not found\"}");
}

GatewayServer::GatewayServer(GatewayConfig cfg,
                             engine::ExchangeEngine& engine,
                             sim::MarketSimulator& sim)
    : impl_(std::make_unique<Impl>(std::move(cfg), engine, sim)) {}

GatewayServer::~GatewayServer() = default;

void GatewayServer::run() {
    const auto addr = asio::ip::make_address(impl_->cfg.bind_address);
    const tcp::endpoint endpoint{addr, impl_->cfg.port};

    impl_->acceptor.open(endpoint.protocol());
    impl_->acceptor.set_option(asio::socket_base::reuse_address(true));
    impl_->acceptor.bind(endpoint);
    impl_->acceptor.listen(asio::socket_base::max_listen_connections);

    impl_->signals.async_wait([this](beast::error_code, int sig) {
        std::cout << "Received signal " << sig << ", draining and shutting down...\n";
        stop();
    });

    impl_->start_accept();
    impl_->schedule_bots();

    std::cout << "MicroExchange gateway listening on " << impl_->cfg.bind_address << ":"
              << impl_->cfg.port << "\n";
    impl_->ioc.run();
    impl_->engine.shutdown();
}

void GatewayServer::stop() {
    asio::dispatch(impl_->ioc, [this]() {
        if (impl_->stopped) {
            return;
        }
        impl_->stopped = true;
        beast::error_code ec;
        impl_->acceptor.close(ec);
        impl_->bot_timer.cancel();
        impl_->signals.cancel(ec);
        for (const auto& client : impl_->ws_clients) {
            client->close();
        }
        impl_->ws_clients.clear();
    });
}

}  // namespace microexchange::gateway
