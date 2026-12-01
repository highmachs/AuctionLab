#include <CLI/CLI.hpp>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include "auctionlab/core/config.hpp"
#include "auctionlab/core/simulation_engine.hpp"
#include "auctionlab/events/synthetic_generator.hpp"

using namespace auctionlab;

int main(int argc, char** argv) {
    CLI::App app{"AuctionLab - Deterministic NSE Pre-Open Call-Auction Simulator"};
    app.set_version_flag("--version", kEngineVersion);
    app.require_subcommand(1);

    // simulate
    std::string sim_config_path;
    std::string sim_output_dir;
    auto* cmd_sim = app.add_subcommand("simulate", "Run a pre-open auction simulation");
    cmd_sim->add_option("-c,--config", sim_config_path, "Simulation YAML config")->required();
    cmd_sim->add_option("-o,--output", sim_output_dir, "Output directory")->required();

    // benchmark
    size_t bench_orders = 100000;
    uint64_t bench_seed = 42;
    auto* cmd_bench = app.add_subcommand("benchmark", "Run engine throughput benchmark");
    cmd_bench->add_option("--orders", bench_orders, "Number of orders");
    cmd_bench->add_option("--seed", bench_seed, "PRNG seed");

    try {
        app.parse(argc, argv);
    } catch (const CLI::ParseError& e) {
        return app.exit(e);
    }

    if (cmd_sim->parsed()) {
        try {
            auto sim_cfg = load_simulation_config_yaml(sim_config_path);
            std::string rules_file =
                (sim_cfg.ruleset_id == "nse_equity_derivatives_preopen")
                    ? "specifications/rules/nse_equity_derivatives_preopen_v1.yaml"
                    : "specifications/rules/nse_equity_preopen_v1.yaml";
            auto ruleset = load_ruleset_yaml(rules_file);

            SimulationEngine engine(sim_cfg, ruleset);
            auto res = engine.run_synthetic();
            engine.export_artifacts(sim_output_dir, res);

            std::cout << nlohmann::json{
                             {"status", "ok"},
                             {"output_dir", sim_output_dir},
                             {"equilibrium_price_ticks", res.equilibrium.price_ticks},
                             {"executable_quantity", res.equilibrium.executable_quantity},
                             {"trades", res.metrics.trade_count},
                             {"events_per_sec", res.metrics.events_per_sec},
                             {"state_hash", res.state_hash}}
                             .dump(2)
                      << "\n";
            return 0;
        } catch (const ConfigError& e) {
            std::cerr << e.what() << "\n";
            return 2;
        } catch (const std::exception& e) {
            std::cerr << "Simulation error: " << e.what() << "\n";
            return 1;
        }
    }

    if (cmd_bench->parsed()) {
        try {
            auto sim_cfg = load_simulation_config_yaml("configs/simulation/default.yaml");
            sim_cfg.seed = bench_seed;
            sim_cfg.data_generator.order_count = bench_orders;
            sim_cfg.engine.record_event_journal = false;
            sim_cfg.engine.record_book_snapshots = false;
            auto ruleset = load_ruleset_yaml("specifications/rules/nse_equity_preopen_v1.yaml");

            SimulationEngine engine(sim_cfg, ruleset);
            auto res = engine.run_synthetic();
            std::cout << nlohmann::json{
                             {"orders", bench_orders},
                             {"seed", bench_seed},
                             {"duration_ms", res.metrics.duration_ms},
                             {"events_per_sec", res.metrics.events_per_sec},
                             {"trades", res.metrics.trade_count},
                             {"state_hash", res.state_hash}}
                             .dump(2)
                      << "\n";
            return 0;
        } catch (const std::exception& e) {
            std::cerr << "Benchmark error: " << e.what() << "\n";
            return 7;
        }
    }

    return 0;
}
