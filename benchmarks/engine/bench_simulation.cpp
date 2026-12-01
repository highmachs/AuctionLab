#include <benchmark/benchmark.h>
#include "auctionlab/core/config.hpp"
#include "auctionlab/core/simulation_engine.hpp"

using namespace auctionlab;

static void BM_SyntheticSimulation10k(benchmark::State& state) {
    auto sim_cfg = load_simulation_config_yaml("configs/simulation/default.yaml");
    sim_cfg.data_generator.order_count = 10000;
    sim_cfg.engine.record_event_journal = false;
    sim_cfg.engine.record_book_snapshots = false;
    auto ruleset = load_ruleset_yaml("specifications/rules/nse_equity_preopen_v1.yaml");

    for (auto _ : state) {
        SimulationEngine engine(sim_cfg, ruleset);
        auto res = engine.run_synthetic();
        benchmark::DoNotOptimize(res.state_hash);
    }
}

BENCHMARK(BM_SyntheticSimulation10k)->Iterations(10);
