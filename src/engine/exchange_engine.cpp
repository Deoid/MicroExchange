#include "microexchange/engine/exchange_engine.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace microexchange::engine {

namespace {

constexpr std::uint64_t fnv1a_step(std::uint64_t hash, std::uint64_t value) noexcept {
    constexpr std::uint64_t kPrime = 1099511628211ULL;
    for (int shift = 0; shift < 64; shift += 8) {
        hash ^= static_cast<std::uint8_t>((value >> shift) & 0xffULL);
        hash *= kPrime;
    }
    return hash;
}

template <typename T>
void append_le(std::vector<std::uint8_t>& buf, T val) {
    const std::size_t off = buf.size();
    buf.resize(off + sizeof(T));
    const auto u = static_cast<std::make_unsigned_t<T>>(val);
    for (std::size_t i = 0; i < sizeof(T); ++i) {
        buf[off + i] = static_cast<std::uint8_t>((u >> (i * 8U)) & 0xffU);
    }
}

template <typename T>
bool read_le(const std::vector<std::uint8_t>& buf, std::size_t& pos, T& out) {
    if (pos + sizeof(T) > buf.size()) {
        return false;
    }
    std::make_unsigned_t<T> u = 0;
    for (std::size_t i = 0; i < sizeof(T); ++i) {
        u |= static_cast<std::make_unsigned_t<T>>(buf[pos + i]) << (i * 8U);
    }
    out = static_cast<T>(u);
    pos += sizeof(T);
    return true;
}

std::vector<std::uint8_t> encode_symbol_seed(const ledger::SymbolSpec& s) {
    std::vector<std::uint8_t> out;
    out.reserve(56);
    append_le<std::uint32_t>(out, s.symbol_id);
    append_le<std::int64_t>(out, s.tick_size_paise);
    append_le<std::int64_t>(out, s.lot_size);
    append_le<std::int64_t>(out, s.reference_ticks);
    append_le<std::int64_t>(out, s.lower_band_ticks);
    append_le<std::int64_t>(out, s.upper_band_ticks);
    out.insert(out.end(), std::begin(s.ticker), std::end(s.ticker));
    return out;
}

bool decode_symbol_seed(const std::vector<std::uint8_t>& buf, ledger::SymbolSpec& out) {
    std::size_t pos = 0;
    if (!read_le(buf, pos, out.symbol_id) || !read_le(buf, pos, out.tick_size_paise) ||
        !read_le(buf, pos, out.lot_size) || !read_le(buf, pos, out.reference_ticks) ||
        !read_le(buf, pos, out.lower_band_ticks) || !read_le(buf, pos, out.upper_band_ticks)) {
        return false;
    }
    if (pos + sizeof(out.ticker) > buf.size()) {
        return false;
    }
    std::memcpy(out.ticker, buf.data() + pos, sizeof(out.ticker));
    return true;
}

std::vector<std::uint8_t> encode_account_seed(core::AccountId acc_id,
                                              core::Paise cash_paise,
                                              core::SymbolId sym_id,
                                              core::Qty shares) {
    std::vector<std::uint8_t> out;
    out.reserve(28);
    append_le<std::uint64_t>(out, acc_id);
    append_le<std::int64_t>(out, cash_paise);
    append_le<std::uint32_t>(out, sym_id);
    append_le<std::int64_t>(out, shares);
    return out;
}

bool decode_account_seed(const std::vector<std::uint8_t>& buf,
                         core::AccountId& acc_id,
                         core::Paise& cash_paise,
                         core::SymbolId& sym_id,
                         core::Qty& shares) {
    std::size_t pos = 0;
    return read_le(buf, pos, acc_id) && read_le(buf, pos, cash_paise) &&
           read_le(buf, pos, sym_id) && read_le(buf, pos, shares);
}

std::vector<std::uint8_t> encode_order_command(const core::OrderCommand& cmd) {
    std::vector<std::uint8_t> out;
    out.reserve(61);
    append_le<std::uint64_t>(out, cmd.seq_id);
    append_le<std::uint64_t>(out, cmd.timestamp_ns);
    append_le<std::uint64_t>(out, cmd.account_id);
    append_le<std::uint64_t>(out, cmd.order_id);
    append_le<std::uint64_t>(out, cmd.client_order_id);
    append_le<std::uint32_t>(out, cmd.symbol_id);
    append_le<std::int64_t>(out, cmd.price_ticks);
    append_le<std::int64_t>(out, cmd.qty);
    out.push_back(static_cast<std::uint8_t>(cmd.type));
    out.push_back(static_cast<std::uint8_t>(cmd.side));
    out.push_back(static_cast<std::uint8_t>(cmd.order_type));
    out.push_back(static_cast<std::uint8_t>(cmd.tif));
    out.push_back(static_cast<std::uint8_t>(cmd.target_state));
    return out;
}

bool decode_order_command(const std::vector<std::uint8_t>& buf, core::OrderCommand& cmd) {
    std::size_t pos = 0;
    if (!read_le(buf, pos, cmd.seq_id) || !read_le(buf, pos, cmd.timestamp_ns) ||
        !read_le(buf, pos, cmd.account_id) || !read_le(buf, pos, cmd.order_id) ||
        !read_le(buf, pos, cmd.client_order_id) || !read_le(buf, pos, cmd.symbol_id) ||
        !read_le(buf, pos, cmd.price_ticks) || !read_le(buf, pos, cmd.qty)) {
        return false;
    }
    if (pos + 5 > buf.size()) {
        return false;
    }
    cmd.type = static_cast<core::CommandType>(buf[pos++]);
    cmd.side = static_cast<core::Side>(buf[pos++]);
    cmd.order_type = static_cast<core::OrderType>(buf[pos++]);
    cmd.tif = static_cast<core::TimeInForce>(buf[pos++]);
    cmd.target_state = static_cast<core::SymbolState>(buf[pos++]);
    return true;
}

}  // namespace

ExchangeEngine::ExchangeEngine(EngineConfig config) : config_(std::move(config)) {}

bool ExchangeEngine::init(std::string& out_error) {
    if (!config_.enable_wal) {
        return true;
    }
    wal_ = std::make_unique<wal::WalWriter>(wal::WalConfig{
        .directory = config_.wal_dir,
        .max_segment_bytes = config_.wal_max_segment_bytes,
        .durability = config_.wal_durability,
    });
    return wal_->open(out_error);
}

bool ExchangeEngine::recover_and_open(ReplaySummary& out_summary) {
    out_summary = ReplaySummary{};
    auto rec = wal::WalWriter::recover_and_truncate(config_.wal_dir);
    if (!rec.ok) {
        out_summary.ok = false;
        out_summary.error = rec.error;
        return false;
    }
    out_summary.truncated_tail_bytes = rec.truncated_tail_bytes;

    core::MatchEventBuffer events;
    for (const auto& record : rec.records) {
        ++out_summary.records_replayed;
        switch (record.type) {
            case wal::RecordType::SymbolSeed: {
                ledger::SymbolSpec spec{};
                if (!decode_symbol_seed(record.payload, spec)) {
                    out_summary.error = "Corrupt SymbolSeed payload in WAL";
                    return false;
                }
                apply_symbol_seed(spec);
                break;
            }
            case wal::RecordType::AccountSeed: {
                core::AccountId acc_id = 0;
                core::Paise cash = 0;
                core::SymbolId sym_id = 0;
                core::Qty shares = 0;
                if (!decode_account_seed(record.payload, acc_id, cash, sym_id, shares)) {
                    out_summary.error = "Corrupt AccountSeed payload in WAL";
                    return false;
                }
                apply_account_seed(acc_id, cash, sym_id, shares);
                break;
            }
            case wal::RecordType::OrderCommand: {
                core::OrderCommand cmd{};
                if (!decode_order_command(record.payload, cmd)) {
                    out_summary.error = "Corrupt OrderCommand payload in WAL";
                    return false;
                }
                if (cmd.seq_id >= next_seq_id_) {
                    next_seq_id_ = cmd.seq_id + 1;
                }
                apply_command_deterministic(cmd, events);
                ++out_summary.commands_replayed;
                break;
            }
        }
        if (config_.continuous_invariant_checks && !verify_all_invariants()) {
            out_summary.error = "Invariant check failed during WAL recovery";
            return false;
        }
    }

    if (config_.enable_wal) {
        if (!init(out_summary.error)) {
            return false;
        }
    }

    out_summary.ok = true;
    out_summary.total_trades = total_trades_;
    for (const auto& [_, book] : books_) {
        out_summary.open_orders += book->active_order_count();
    }
    out_summary.invariants_ok = verify_all_invariants();
    out_summary.state_hash = state_hash();
    out_summary.trade_hash = trade_hash_;
    return out_summary.invariants_ok;
}

bool ExchangeEngine::register_symbol(const ledger::SymbolSpec& spec, std::string& out_error) {
    if (symbols_.contains(spec.symbol_id)) {
        out_error = "Duplicate symbol_id";
        return false;
    }
    if (wal_) {
        const auto payload = encode_symbol_seed(spec);
        if (!wal_->append(0, wal::RecordType::SymbolSeed, 0, payload.data(), payload.size(), out_error) ||
            !wal_->commit(out_error)) {
            return false;
        }
    }
    apply_symbol_seed(spec);
    return true;
}

bool ExchangeEngine::create_account(core::AccountId account_id,
                                    core::Paise initial_cash_paise,
                                    std::string& out_error) {
    if (wal_) {
        const auto payload = encode_account_seed(account_id, initial_cash_paise, 0, 0);
        if (!wal_->append(0, wal::RecordType::AccountSeed, 0, payload.data(), payload.size(), out_error) ||
            !wal_->commit(out_error)) {
            return false;
        }
    }
    apply_account_seed(account_id, initial_cash_paise, 0, 0);
    return true;
}

bool ExchangeEngine::credit_shares(core::AccountId account_id,
                                   core::SymbolId symbol_id,
                                   core::Qty qty,
                                   std::string& out_error) {
    if (wal_) {
        const auto payload = encode_account_seed(account_id, 0, symbol_id, qty);
        if (!wal_->append(0, wal::RecordType::AccountSeed, 0, payload.data(), payload.size(), out_error) ||
            !wal_->commit(out_error)) {
            return false;
        }
    }
    apply_account_seed(account_id, 0, symbol_id, qty);
    return true;
}

bool ExchangeEngine::submit(core::OrderCommand cmd,
                            core::MatchEventBuffer& out_events,
                            std::string& out_error) {
    out_events.clear();
    if (cmd.seq_id == 0) {
        cmd.seq_id = next_seq_id_++;
    } else if (cmd.seq_id >= next_seq_id_) {
        next_seq_id_ = cmd.seq_id + 1;
    }

    // Apply Market Price Protection collar before journaling so replay is identical.
    if (cmd.type == core::CommandType::NewOrder && cmd.order_type == core::OrderType::Market &&
        cmd.price_ticks == 0) {
        const auto* spec = find_symbol(cmd.symbol_id);
        if (spec != nullptr) {
            cmd.price_ticks = (cmd.side == core::Side::Buy) ? spec->upper_band_ticks
                                                            : spec->lower_band_ticks;
        }
    }

    // Durability barrier: command MUST be fsynced to WAL before matching/acknowledging.
    if (wal_) {
        const auto payload = encode_order_command(cmd);
        if (!wal_->append(cmd.seq_id, wal::RecordType::OrderCommand, 0,
                          payload.data(), payload.size(), out_error) ||
            !wal_->commit(out_error)) {
            return false;
        }
    }

    apply_command_deterministic(cmd, out_events);
    if (config_.continuous_invariant_checks && !verify_all_invariants()) {
        out_error = "Engine invariant violation detected";
        return false;
    }
    return true;
}

void ExchangeEngine::apply_symbol_seed(const ledger::SymbolSpec& spec) {
    symbols_[spec.symbol_id] = spec;
    books_[spec.symbol_id] = std::make_unique<core::OrderBook>(core::OrderBookConfig{
        .symbol_id = spec.symbol_id,
        .tick_size_paise = spec.tick_size_paise,
        .lot_size = spec.lot_size,
        .max_orders = config_.max_orders_per_symbol,
        .max_levels = config_.max_levels_per_symbol,
    });
}

void ExchangeEngine::apply_account_seed(core::AccountId account_id,
                                        core::Paise cash_paise,
                                        core::SymbolId symbol_id,
                                        core::Qty shares) {
    ledger_.create_account(account_id, cash_paise);
    if (symbol_id != 0 && shares > 0) {
        ledger_.credit_shares(account_id, symbol_id, shares);
    }
}

void ExchangeEngine::apply_command_deterministic(const core::OrderCommand& cmd,
                                                 core::MatchEventBuffer& out_events) {
    out_events.clear();
    auto sym_it = symbols_.find(cmd.symbol_id);
    auto book_it = books_.find(cmd.symbol_id);
    if (sym_it == symbols_.end() || book_it == books_.end()) {
        core::EngineEvent rej{};
        rej.seq_id = cmd.seq_id;
        rej.timestamp_ns = cmd.timestamp_ns;
        rej.symbol_id = cmd.symbol_id;
        rej.type = core::EventType::OrderRejected;
        rej.reject_reason = core::RejectReason::UnknownSymbol;
        rej.order_id = cmd.order_id;
        rej.account_id = cmd.account_id;
        rej.side = cmd.side;
        rej.price_ticks = cmd.price_ticks;
        rej.qty = cmd.qty;
        out_events.push(rej);
        return;
    }

    const ledger::SymbolSpec& spec = sym_it->second;
    core::OrderBook& book = *book_it->second;

    if (cmd.type == core::CommandType::NewOrder) {
        if (book.state() == core::SymbolState::Halted) {
            core::EngineEvent rej{};
            rej.seq_id = cmd.seq_id;
            rej.timestamp_ns = cmd.timestamp_ns;
            rej.symbol_id = cmd.symbol_id;
            rej.type = core::EventType::OrderRejected;
            rej.reject_reason = core::RejectReason::MarketHalted;
            rej.order_id = cmd.order_id;
            rej.account_id = cmd.account_id;
            out_events.push(rej);
            return;
        }
        core::RejectReason risk_reject = core::RejectReason::None;
        if (!ledger_.reserve_for_order(cmd, spec, risk_reject)) {
            core::EngineEvent rej{};
            rej.seq_id = cmd.seq_id;
            rej.timestamp_ns = cmd.timestamp_ns;
            rej.symbol_id = cmd.symbol_id;
            rej.type = core::EventType::OrderRejected;
            rej.reject_reason = risk_reject;
            rej.order_id = cmd.order_id;
            rej.account_id = cmd.account_id;
            rej.side = cmd.side;
            rej.price_ticks = cmd.price_ticks;
            rej.qty = cmd.qty;
            out_events.push(rej);
            return;
        }
    }

    book.process(cmd, out_events);
    (void)ledger_.apply_events(out_events.data.data(), out_events.size(), spec);

    for (std::size_t i = 0; i < out_events.size(); ++i) {
        const auto& ev = out_events.data[i];
        if (ev.type == core::EventType::Trade) {
            ++total_trades_;
            trade_hash_ = fnv1a_step(trade_hash_, ev.seq_id);
            trade_hash_ = fnv1a_step(trade_hash_, ev.order_id);
            trade_hash_ = fnv1a_step(trade_hash_, ev.maker_order_id);
            trade_hash_ = fnv1a_step(trade_hash_, static_cast<std::uint64_t>(ev.price_ticks));
            trade_hash_ = fnv1a_step(trade_hash_, static_cast<std::uint64_t>(ev.qty));
            if (recent_trades_.size() >= 256) {
                recent_trades_.erase(recent_trades_.begin());
            }
            recent_trades_.push_back(ev);
        }
    }
}

const core::OrderBook* ExchangeEngine::find_book(core::SymbolId symbol_id) const noexcept {
    auto it = books_.find(symbol_id);
    return (it == books_.end()) ? nullptr : it->second.get();
}

const ledger::SymbolSpec* ExchangeEngine::find_symbol(core::SymbolId symbol_id) const noexcept {
    auto it = symbols_.find(symbol_id);
    return (it == symbols_.end()) ? nullptr : &it->second;
}

const ledger::SymbolSpec* ExchangeEngine::find_symbol_by_ticker(const std::string& ticker) const noexcept {
    for (const auto& [_, spec] : symbols_) {
        if (ticker == spec.ticker) {
            return &spec;
        }
    }
    return nullptr;
}

std::vector<core::SymbolId> ExchangeEngine::symbol_ids() const {
    std::vector<core::SymbolId> ids;
    ids.reserve(symbols_.size());
    for (const auto& [id, _] : symbols_) {
        ids.push_back(id);
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

bool ExchangeEngine::verify_all_invariants() const noexcept {
    if (!ledger_.verify_invariants()) {
        return false;
    }
    for (const auto& [_, book] : books_) {
        if (!book->verify_invariants()) {
            return false;
        }
    }
    return true;
}

std::uint64_t ExchangeEngine::state_hash() const noexcept {
    std::uint64_t h = 14695981039346656037ULL;
    h = fnv1a_step(h, next_seq_id_);
    h = fnv1a_step(h, total_trades_);
    h = fnv1a_step(h, trade_hash_);
    h = fnv1a_step(h, ledger_.state_hash());
    for (core::SymbolId id : symbol_ids()) {
        h = fnv1a_step(h, books_.at(id)->state_hash());
    }
    return h;
}

void ExchangeEngine::shutdown() noexcept {
    if (wal_) {
        wal_->close();
    }
}

ReplaySummary ExchangeEngine::replay_wal_from_zero(const std::filesystem::path& wal_dir,
                                                   bool verify_invariants) {
    EngineConfig cfg{};
    cfg.wal_dir = wal_dir;
    cfg.enable_wal = false;
    cfg.continuous_invariant_checks = verify_invariants;

    ExchangeEngine engine(cfg);
    ReplaySummary summary{};
    (void)engine.recover_and_open(summary);
    return summary;
}

}  // namespace microexchange::engine
