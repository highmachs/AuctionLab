#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include "auctionlab/core/config.hpp"
#include "auctionlab/core/simulation_engine.hpp"

using namespace auctionlab;

TEST_CASE("End-to-end simulation determinism and replay", "[integration][replay]") {
    auto sim_cfg = load_simulation_config_yaml("configs/simulation/default.yaml");
    auto ruleset = load_ruleset_yaml("specifications/rules/nse_equity_preopen_v1.yaml");

    sim_cfg.data_generator.order_count = 500;

    SimulationEngine eng1(sim_cfg, ruleset);
    auto res1 = eng1.run_synthetic();

    SimulationEngine eng2(sim_cfg, ruleset);
    auto res2 = eng2.run_synthetic();

    REQUIRE(res1.state_hash == res2.state_hash);
    REQUIRE(res1.equilibrium.price_ticks == res2.equilibrium.price_ticks);
    REQUIRE(res1.equilibrium.executable_quantity == res2.equilibrium.executable_quantity);
    REQUIRE(res1.match_result.trades.size() == res2.match_result.trades.size());
    REQUIRE(res1.transfer_result.transferred_count == res2.transfer_result.transferred_count);
    REQUIRE(eng1.journal().size() == 500);

    // Export artifacts
    std::string out_dir = "outputs/simulations/test_run_001";
    eng1.export_artifacts(out_dir, res1);
    REQUIRE(std::filesystem::exists(out_dir + "/metadata.json"));
    REQUIRE(std::filesystem::exists(out_dir + "/configuration.yaml"));
    REQUIRE(std::filesystem::exists(out_dir + "/ruleset.json"));
    REQUIRE(std::filesystem::exists(out_dir + "/events.jsonl"));
    REQUIRE(std::filesystem::exists(out_dir + "/equilibrium.json"));
    REQUIRE(std::filesystem::exists(out_dir + "/trades.json"));
    REQUIRE(std::filesystem::exists(out_dir + "/state_hash.txt"));
    std::filesystem::remove_all(out_dir);
}

TEST_CASE("Multi-instrument dispatch and checkpoint delta replay", "[integration][replay][checkpoint]") {
    auto sim_cfg = load_simulation_config_yaml("configs/simulation/default.yaml");
    auto ruleset = load_ruleset_yaml("specifications/rules/nse_equity_preopen_v1.yaml");

    Instrument inst2 = sim_cfg.instruments.at(0);
    inst2.id = 1002;
    inst2.symbol = "INFY";
    sim_cfg.instruments.push_back(inst2);
    sim_cfg.data_generator.order_count = 400;

    SimulationEngine full_eng(sim_cfg, ruleset);
    auto full_res = full_eng.run_synthetic();
    REQUIRE(full_res.instrument_results.size() == 2);
    REQUIRE(full_res.instrument_results.count(1001) == 1);
    REQUIRE(full_res.instrument_results.count(1002) == 1);

    const auto& all_events = full_eng.journal().entries();
    REQUIRE(all_events.size() == 400);

    size_t split = all_events.size() / 2;
    std::vector<EventEnvelope> prefix(all_events.begin(), all_events.begin() + split);
    std::vector<EventEnvelope> delta(all_events.begin() + split, all_events.end());

    SimulationEngine cp_eng(sim_cfg, ruleset);
    auto cp = cp_eng.create_checkpoint(prefix);
    std::string cp_path = "outputs/simulations/test_checkpoint.json";
    std::filesystem::create_directories("outputs/simulations");
    cp.save_to_file(cp_path);

    SimulationEngine delta_eng(sim_cfg, ruleset);
    auto delta_res = delta_eng.replay_from_checkpoint(cp_path, delta);

    REQUIRE(delta_res.state_hash == full_res.state_hash);
    REQUIRE(delta_res.metrics.trade_count == full_res.metrics.trade_count);
    REQUIRE(delta_res.metrics.total_traded_qty == full_res.metrics.total_traded_qty);
    REQUIRE(delta_res.metrics.transferred_count == full_res.metrics.transferred_count);
    std::filesystem::remove(cp_path);
}
