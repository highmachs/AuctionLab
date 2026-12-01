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
    REQUIRE(std::filesystem::exists(out_dir + "/events.jsonl"));
    REQUIRE(std::filesystem::exists(out_dir + "/equilibrium.json"));
    REQUIRE(std::filesystem::exists(out_dir + "/trades.json"));
    REQUIRE(std::filesystem::exists(out_dir + "/state_hash.txt"));
    std::filesystem::remove_all(out_dir);
}
