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
    bool sim_no_parquet = false;
    auto* cmd_sim = app.add_subcommand("simulate", "Run a pre-open auction simulation");
    cmd_sim->add_option("-c,--config", sim_config_path, "Simulation YAML config")->required();
    cmd_sim->add_option("-o,--output", sim_output_dir, "Output directory")->required();
    cmd_sim->add_flag("--no-parquet", sim_no_parquet, "Skip Python Parquet export");

    // generate
    std::string gen_config_path = "configs/simulation/default.yaml";
    std::string gen_output_dir;
    auto* cmd_gen = app.add_subcommand("generate", "Generate synthetic event tape");
    cmd_gen->add_option("-c,--config", gen_config_path, "Simulation YAML config");
    cmd_gen->add_option("-o,--output", gen_output_dir, "Output directory")->required();

    // replay
    std::string replay_input;
    std::string replay_checkpoint;
    std::string replay_delta;
    std::string replay_config = "configs/simulation/default.yaml";
    bool replay_verify = false;
    auto* cmd_replay = app.add_subcommand("replay", "Replay event tape or checkpoint+delta and optionally verify determinism");
    cmd_replay->add_option("-i,--input", replay_input, "Input events.jsonl");
    cmd_replay->add_option("--checkpoint", replay_checkpoint, "Input checkpoint.json");
    cmd_replay->add_option("--delta", replay_delta, "Delta events.jsonl to replay from checkpoint");
    cmd_replay->add_option("-c,--config", replay_config, "Simulation YAML config");
    cmd_replay->add_flag("--verify", replay_verify, "Verify deterministic replay hash");

    // export-trades
    std::string export_sim_dir;
    std::string export_format = "parquet";
    std::string export_output;
    auto* cmd_export = app.add_subcommand("export-trades", "Export trades from a simulation directory");
    cmd_export->add_option("-s,--simulation", export_sim_dir, "Simulation artifact directory")->required();
    cmd_export->add_option("-f,--format", export_format, "Output format (parquet|json|csv)");
    cmd_export->add_option("-o,--output", export_output, "Output file path (optional)");

    // explain
    std::string explain_sim_dir;
    auto* cmd_explain = app.add_subcommand("explain", "Print step-by-step equilibrium & matching audit trail");
    cmd_explain->add_option("-s,--simulation", explain_sim_dir, "Simulation artifact directory")->required();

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

    // Python ML subcommands forwarded to auctionlab-py (PRD Section 19 unified CLI)
    auto* cmd_dataset = app.add_subcommand("dataset", "Build ML dataset (forwards to auctionlab-py)");
    cmd_dataset->allow_extras();
    auto* cmd_train = app.add_subcommand("train", "Train ML model (forwards to auctionlab-py)");
    cmd_train->allow_extras();
    auto* cmd_evaluate = app.add_subcommand("evaluate", "Evaluate ML model (forwards to auctionlab-py)");
    cmd_evaluate->allow_extras();
    auto* cmd_predict = app.add_subcommand("predict", "Run ML inference (forwards to auctionlab-py)");
    cmd_predict->allow_extras();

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
            if (res.failed) {
                std::cerr << "Simulation failed at sequence " << res.last_sequence << ": " << res.failure_message << "\n";
                return 1;
            }
            if (!sim_no_parquet) {
                std::string pq_cmd = "uv run python -m auctionlab.data.artifact_exporter --sim-dir \"" + sim_output_dir + "\"";
                int pq_rc = std::system(pq_cmd.c_str());
                if (pq_rc != 0) {
                    std::cerr << "Warning: Parquet export exited with code " << pq_rc << "\n";
                }
            }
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
            auto sim_cfg = load_simulation_config_yaml(replay_config);
            auto ruleset = load_ruleset_yaml(resolve_ruleset_path(sim_cfg.ruleset_id));
            if (!replay_checkpoint.empty()) {
                std::vector<EventEnvelope> delta_events;
                if (!replay_delta.empty()) {
                    delta_events = load_events_jsonl(replay_delta);
                }
                SimulationEngine eng1(sim_cfg, ruleset);
                auto r1 = eng1.replay_from_checkpoint(replay_checkpoint, delta_events);
                if (replay_verify) {
                    SimulationEngine eng2(sim_cfg, ruleset);
                    auto r2 = eng2.replay_from_checkpoint(replay_checkpoint, delta_events);
                    if (r1.state_hash != r2.state_hash) {
                        std::cerr << "Checkpoint replay hash mismatch!\n";
                        return 4;
                    }
                }
                std::cout << nlohmann::json{
                                 {"status", "ok"},
                                 {"mode", "checkpoint_delta"},
                                 {"delta_events", delta_events.size()},
                                 {"verified", replay_verify},
                                 {"state_hash", r1.state_hash}}
                                 .dump(2)
                          << "\n";
                return 0;
            }
            if (replay_input.empty()) {
                std::cerr << "Replay error: --input or --checkpoint is required\n";
                return 3;
            }
            auto events = load_events_jsonl(replay_input);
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

    if (cmd_export->parsed()) {
        try {
            namespace fs = std::filesystem;
            fs::path sim_dir(export_sim_dir);
            fs::path trades_json_path = sim_dir / "trades.json";
            if (!fs::exists(trades_json_path)) {
                std::cerr << "Export error: trades.json not found in " << export_sim_dir << "\n";
                return 3;
            }
            if (export_format == "json") {
                fs::path out_path = export_output.empty() ? (sim_dir / "trades_export.json") : fs::path(export_output);
                if (out_path != trades_json_path) {
                    fs::copy_file(trades_json_path, out_path, fs::copy_options::overwrite_existing);
                }
                std::cout << nlohmann::json{{"status", "ok"}, {"format", "json"}, {"output", out_path.string()}}.dump(2) << "\n";
                return 0;
            }
            if (export_format == "csv") {
                std::ifstream in(trades_json_path);
                nlohmann::json arr;
                in >> arr;
                fs::path out_path = export_output.empty() ? (sim_dir / "trades.csv") : fs::path(export_output);
                std::ofstream out(out_path);
                out << "trade_id,instrument_id,buy_order_id,sell_order_id,buyer_id,seller_id,execution_price_ticks,quantity,execution_timestamp_ns,stage\n";
                for (const auto& t : arr) {
                    out << t.value("trade_id", uint64_t{0}) << ","
                        << t.value("instrument_id", uint64_t{0}) << ","
                        << t.value("buy_order_id", uint64_t{0}) << ","
                        << t.value("sell_order_id", uint64_t{0}) << ","
                        << t.value("buyer_id", uint64_t{0}) << ","
                        << t.value("seller_id", uint64_t{0}) << ","
                        << t.value("execution_price_ticks", int64_t{0}) << ","
                        << t.value("quantity", int64_t{0}) << ","
                        << t.value("execution_timestamp_ns", int64_t{0}) << ","
                        << t.value("stage", 0) << "\n";
                }
                std::cout << nlohmann::json{{"status", "ok"}, {"format", "csv"}, {"rows", arr.size()}, {"output", out_path.string()}}.dump(2) << "\n";
                return 0;
            }
            if (export_format == "parquet") {
                std::string cmd = "uv run python -m auctionlab.data.artifact_exporter --sim-dir \"" + export_sim_dir + "\" --trades-only";
                int rc = std::system(cmd.c_str());
                if (rc != 0) {
                    std::cerr << "Parquet export failed via Python bridge (exit " << rc << ")\n";
                    return 1;
                }
                fs::path out_path = export_output.empty() ? (sim_dir / "trades.parquet") : fs::path(export_output);
                std::cout << nlohmann::json{{"status", "ok"}, {"format", "parquet"}, {"output", out_path.string()}}.dump(2) << "\n";
                return 0;
            }
            std::cerr << "Unsupported export format: " << export_format << "\n";
            return 2;
        } catch (const std::exception& e) {
            std::cerr << "Export error: " << e.what() << "\n";
            return 1;
        }
    }

    if (cmd_explain->parsed()) {
        try {
            namespace fs = std::filesystem;
            fs::path sim_dir(explain_sim_dir);
            auto read_json = [&](const std::string& name) {
                std::ifstream in(sim_dir / name);
                if (!in.is_open()) throw std::runtime_error("Missing artifact: " + name);
                nlohmann::json j;
                in >> j;
                return j;
            };
            auto eq = read_json("equilibrium.json");
            auto metrics = read_json("metrics.json");
            auto trades = read_json("trades.json");

            std::cout << "=== AuctionLab Simulation Audit Trail ===\n";
            std::cout << "Directory         : " << explain_sim_dir << "\n";
            std::cout << "Price Discovered  : " << (eq.value("price_discovered", false) ? "YES" : "NO") << "\n";
            std::cout << "Equilibrium Ticks : " << eq.value("price_ticks", int64_t{0}) << "\n";
            std::cout << "Executable Qty    : " << eq.value("executable_quantity", int64_t{0}) << "\n";
            std::cout << "Selection Reason  : " << eq.value("selection_reason", std::string{}) << "\n";
            std::cout << "Matching Stages   : Stage1=" << metrics.value("stage1_qty", int64_t{0})
                      << " | Stage2=" << metrics.value("stage2_qty", int64_t{0})
                      << " | Stage3=" << metrics.value("stage3_qty", int64_t{0})
                      << " (Total=" << metrics.value("total_traded_qty", int64_t{0})
                      << ", Trades=" << trades.size() << ")\n";
            std::cout << "Transferred       : " << metrics.value("transferred_count", size_t{0})
                      << " orders (" << metrics.value("market_conversion_count", size_t{0})
                      << " market->limit conversions)\n";
            return 0;
        } catch (const std::exception& e) {
            std::cerr << "Explain error: " << e.what() << "\n";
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

    auto forward_to_python = [](const std::string& subcmd, const std::vector<std::string>& extras) -> int {
        std::string cmd = "uv run auctionlab-py " + subcmd;
        for (const auto& arg : extras) {
            cmd += " \"" + arg + "\"";
        }
        int rc = std::system(cmd.c_str());
        return rc == 0 ? 0 : 1;
    };
    if (cmd_dataset->parsed()) return forward_to_python("dataset", cmd_dataset->remaining());
    if (cmd_train->parsed()) return forward_to_python("train", cmd_train->remaining());
    if (cmd_evaluate->parsed()) return forward_to_python("evaluate", cmd_evaluate->remaining());
    if (cmd_predict->parsed()) return forward_to_python("predict", cmd_predict->remaining());

    return 0;
}
