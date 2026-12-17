#include "microexchange/core/types.hpp"
#include "microexchange/engine/exchange_engine.hpp"
#include "microexchange/sim/bots.hpp"

#ifdef MICROEXCHANGE_HAS_BOOST
#include "microexchange/gateway/gateway_server.hpp"
#endif

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    std::string wal_dir = "./wal";
    if (const char* env_wal = std::getenv("MICROEXCHANGE_WAL_DIR")) {
        wal_dir = env_wal;
    }

    std::uint16_t port = 8080;
    if (const char* env_port = std::getenv("MICROEXCHANGE_PORT")) {
        port = static_cast<std::uint16_t>(std::stoul(env_port));
    }

    bool enable_bots = true;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--wal-dir" && i + 1 < argc) {
            wal_dir = argv[++i];
        } else if (arg == "--port" && i + 1 < argc) {
            port = static_cast<std::uint16_t>(std::stoul(argv[++i]));
        } else if (arg == "--no-bots") {
            enable_bots = false;
        }
    }

#ifdef MICROEXCHANGE_HAS_BOOST
    microexchange::engine::EngineConfig cfg{};
    cfg.wal_dir = wal_dir;
    cfg.wal_durability = microexchange::wal::DurabilityMode::GroupCommit;
    cfg.continuous_invariant_checks = true;

    microexchange::engine::ExchangeEngine engine(cfg);
    microexchange::sim::MarketSimulator sim;
    std::string err;

    const bool has_wal = std::filesystem::exists(std::filesystem::path(wal_dir) / "wal-000001.seg");
    if (has_wal) {
        microexchange::engine::ReplaySummary sum{};
        if (!engine.recover_and_open(sum)) {
            std::cerr << "WAL recovery failed: " << sum.error << "\n";
            return 1;
        }
        std::cout << "Recovered WAL: records=" << sum.records_replayed
                  << " trades=" << sum.total_trades
                  << " state_hash=0x" << std::hex << sum.state_hash << std::dec << "\n";
    } else {
        if (!engine.init(err) || !sim.seed_default_market(engine, err)) {
            std::cerr << "Failed to initialize engine: " << err << "\n";
            return 1;
        }
        if (!sim.step(engine, 60, nullptr, err)) {
            std::cerr << "Failed to seed initial market liquidity: " << err << "\n";
            return 1;
        }
    }

    microexchange::gateway::GatewayConfig gw_cfg{};
    gw_cfg.port = port;
    gw_cfg.enable_bots = enable_bots;
    microexchange::gateway::GatewayServer server(gw_cfg, engine, sim);
    server.run();
    return 0;
#else
    (void)port;
    (void)enable_bots;
    std::cout << "MicroExchange node v" << microexchange::core::version_string()
              << " (built without Boost gateway; install libboost-dev for network server)\n";
    return 0;
#endif
}
