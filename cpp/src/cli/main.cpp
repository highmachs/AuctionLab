#include <CLI/CLI.hpp>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include "auctionlab/core/config.hpp"
#include "auctionlab/core/simulation_engine.hpp"
#include "auctionlab/events/synthetic_generator.hpp"
#include "auctionlab/state_machine/session_state_machine.hpp"

using namespace auctionlab;

namespace {

std::string resolve_ruleset_path(const std::string& ruleset_id) {
    return (ruleset_id == "nse_equity_derivatives_preopen")
               ? "specifications/rules/nse_equity_derivatives_preopen_v1.yaml"
               : "specifications/rules/nse_equity_preopen_v1.yaml";
}

std::vector<EventEnvelope> load_events_jsonl(const std::string& path) {
    std::ifstream in(path);
    if (!in.is_open()) {
        throw std::runtime_error("Cannot open events file: " + path);
    }
    std::vector<EventEnvelope> events;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        auto j = nlohmann::json::parse(line);
        EventEnvelope ev;
        ev.event_id = j.value("event_id", EventId{0});
        ev.timestamp_ns = j.value("timestamp_ns", TimestampNs{0});
        ev.sequence = j.value("sequence", SequenceNumber{0});
        ev.instrument_id = j.value("instrument_id", InstrumentId{0});
        ev.source = j.value("source", std::string("replay"));
        ev.payload = j.value("payload", nlohmann::json::object());
        std::string t = j.value("type", std::string("ORDER_SUBMIT"));
        if (t == "ORDER_SUBMIT") ev.type = EventType::ORDER_SUBMIT;
        else if (t == "ORDER_MODIFY") ev.type = EventType::ORDER_MODIFY;
        else if (t == "ORDER_CANCEL") ev.type = EventType::ORDER_CANCEL;
        else continue;
        events.push_back(std::move(ev));
    }
    return events;
}

}  // namespace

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

    // generate
    std::string gen_config_path = "configs/simulation/default.yaml";
    std::string gen_output_dir;
    auto* cmd_gen = app.add_subcommand("generate", "Generate synthetic event tape");
    cmd_gen->add_option("-c,--config", gen_config_path, "Simulation YAML config");
    cmd_gen->add_option("-o,--output", gen_output_dir, "Output directory")->required();

    // replay
    std::string replay_input;
    std::string replay_config = "configs/simulation/default.yaml";
    bool replay_verify = false;
    auto* cmd_replay = app.add_subcommand("replay", "Replay event tape and optionally verify determinism");
    cmd_replay->add_option("-i,--input", replay_input, "Input events.jsonl")->required();
    cmd_replay->add_option("-c,--config", replay_config, "Simulation YAML config");
    cmd_replay->add_flag("--verify", replay_verify, "Verify deterministic replay hash");

    // equilibrium
    std::string eq_input;
    std::string eq_config = "configs/simulation/default.yaml";
    auto* cmd_eq = app.add_subcommand("equilibrium", "Compute equilibrium from event tape");
    cmd_eq->add_option("-i,--input", eq_input, "Input events.jsonl")->required();
    cmd_eq->add_option("-c,--config", eq_config, "Simulation YAML config");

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
            auto ruleset = load_ruleset_yaml(resolve_ruleset_path(sim_cfg.ruleset_id));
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

    if (cmd_gen->parsed()) {
        try {
            auto sim_cfg = load_simulation_config_yaml(gen_config_path);
            auto ruleset = load_ruleset_yaml(resolve_ruleset_path(sim_cfg.ruleset_id));
            SessionStateMachine sm(ruleset, sim_cfg.random_closure, sim_cfg.seed);
            auto events = SyntheticGenerator::generate(
                sim_cfg, sim_cfg.instruments.at(0),
                sm.phase_1_start_ns(), sm.phase_2_start_ns(), sm.random_closure_ns());
            std::filesystem::create_directories(gen_output_dir);
            Journal j;
            for (auto& e : events) j.append(std::move(e));
            j.write_jsonl((std::filesystem::path(gen_output_dir) / "events.jsonl").string());
            std::cout << nlohmann::json{{"status", "ok"}, {"events", j.size()}, {"output_dir", gen_output_dir}}.dump(2) << "\n";
            return 0;
        } catch (const std::exception& e) {
            std::cerr << "Generate error: " << e.what() << "\n";
            return 1;
        }
    }

    if (cmd_replay->parsed()) {
        try {
            auto events = load_events_jsonl(replay_input);
            auto sim_cfg = load_simulation_config_yaml(replay_config);
            auto ruleset = load_ruleset_yaml(resolve_ruleset_path(sim_cfg.ruleset_id));
            SimulationEngine eng1(sim_cfg, ruleset);
            auto r1 = eng1.run(events);
            if (replay_verify) {
                SimulationEngine eng2(sim_cfg, ruleset);
                auto r2 = eng2.run(events);
                if (r1.state_hash != r2.state_hash) {
                    std::cerr << "Replay hash mismatch!\n";
                    return 4;
                }
            }
            std::cout << nlohmann::json{{"status", "ok"}, {"events", events.size()}, {"verified", replay_verify}, {"state_hash", r1.state_hash}}.dump(2) << "\n";
            return 0;
        } catch (const std::exception& e) {
            std::cerr << "Replay error: " << e.what() << "\n";
            return 3;
        }
    }

    if (cmd_eq->parsed()) {
        try {
            auto events = load_events_jsonl(eq_input);
            auto sim_cfg = load_simulation_config_yaml(eq_config);
            auto ruleset = load_ruleset_yaml(resolve_ruleset_path(sim_cfg.ruleset_id));
            SimulationEngine eng(sim_cfg, ruleset);
            auto r = eng.run(events);
            std::cout << r.equilibrium.to_json().dump(2) << "\n";
            return 0;
        } catch (const std::exception& e) {
            std::cerr << "Equilibrium error: " << e.what() << "\n";
            return 3;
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
