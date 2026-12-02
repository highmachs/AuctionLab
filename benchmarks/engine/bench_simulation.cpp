#include <benchmark/benchmark.h>
#include "auctionlab/core/config.hpp"
#include "auctionlab/core/simulation_engine.hpp"
#include "auctionlab/events/synthetic_generator.hpp"
#include "auctionlab/state_machine/session_state_machine.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#endif

namespace {

double get_peak_rss_mb() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pmc{};
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        return static_cast<double>(pmc.PeakWorkingSetSize) / (1024.0 * 1024.0);
    }
#endif
    return 0.0;
}

}  // namespace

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

static void BM_Replay1MEvents(benchmark::State& state) {
    auto sim_cfg = load_simulation_config_yaml("configs/simulation/default.yaml");
    sim_cfg.data_generator.order_count = 1000000;
    sim_cfg.engine.record_event_journal = false;
    sim_cfg.engine.record_book_snapshots = false;
    auto ruleset = load_ruleset_yaml("specifications/rules/nse_equity_preopen_v1.yaml");
    SessionStateMachine sm(ruleset, sim_cfg.random_closure, sim_cfg.seed);
    auto events = SyntheticGenerator::generate(
        sim_cfg, sim_cfg.instruments.at(0),
        sm.phase_1_start_ns(), sm.phase_2_start_ns(), sm.random_closure_ns());

    for (auto _ : state) {
        SimulationEngine engine(sim_cfg, ruleset);
        auto res = engine.run(events);
        benchmark::DoNotOptimize(res.state_hash);
    }
    state.SetItemsProcessed(static_cast<int64_t>(events.size()) * state.iterations());
    state.counters["peak_rss_mb"] = get_peak_rss_mb();
}

BENCHMARK(BM_SyntheticSimulation10k)->Iterations(10);
BENCHMARK(BM_Replay1MEvents)->Iterations(3)->Unit(benchmark::kMillisecond);
