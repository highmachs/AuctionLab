#pragma once

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>
#include "auctionlab/core/enums.hpp"
#include "auctionlab/instruments/instrument.hpp"

namespace auctionlab {

struct ConfigError : public std::runtime_error {
    std::string config_path;
    ConfigError(const std::string& path, const std::string& msg)
        : std::runtime_error("Config error at '" + path + "': " + msg), config_path(path) {}
};

struct RulesetConfig {
    std::string rule_id;
    std::string version;
    std::string exchange{"NSE"};
    MarketSegment segment{MarketSegment::EQUITY};
    std::vector<InstrumentType> instrument_categories;
    std::string effective_date;
    std::string timezone{"Asia/Kolkata"};
    std::string source_url;
    std::string verification_date;

    std::string phase_1_start{"09:00:00"};
    std::string phase_1_end{"09:05:00"};
    std::string phase_2_start{"09:05:00"};
    std::string random_closure_earliest{"09:08:00"};
    std::string random_closure_latest{"09:10:00"};
    std::string matching_end{"09:12:00"};
    std::string buffer_end{"09:15:00"};

    bool allow_market_orders{true};
    bool allow_limit_orders{true};
    bool phase_1_allow_market_submit{true};
    bool phase_1_allow_market_modify_cancel{true};
    bool phase_2_allow_market_submit{false};
    bool phase_2_allow_market_modify_cancel{false};
    bool lock_market_orders_at_phase_2{true};
    bool qty_reduction_retains_priority{true};
    bool three_stage_matching{true};
    bool price_discovery_independent{true};
    bool fallback_to_previous_close_on_no_discovery{true};
};

struct RandomClosureConfig {
    bool enabled{true};
    std::optional<std::string> fixed_time;
    std::string earliest{"09:08:00"};
    std::string latest{"09:10:00"};
};

struct EngineConfig {
    size_t event_queue_capacity{1000000};
    bool record_event_journal{true};
    bool record_book_snapshots{true};
    size_t snapshot_interval_events{1000};
};

struct DataGeneratorConfig {
    bool enabled{false};
    std::string mode{"synthetic"};
    std::string regime;
    size_t order_count{10000};
    std::string arrival_distribution{"poisson"};
    double market_order_ratio{0.15};
    double buy_order_ratio{0.50};
    std::string price_distribution{"normal_reference"};
    double cancellation_ratio{0.10};
    double modification_ratio{0.10};
    double price_std_ticks{15.0};
    double imbalance_bias{0.0};
    double cluster_burst_prob{0.25};
};

struct SimulationConfig {
    std::string name;
    uint64_t seed{0};
    bool has_seed{false};
    std::string timezone{"Asia/Kolkata"};
    std::string session_date;
    std::string ruleset_id;
    std::string ruleset_version;
    RandomClosureConfig random_closure;
    EngineConfig engine;
    std::vector<Instrument> instruments;
    DataGeneratorConfig data_generator;
};

RulesetConfig load_ruleset_yaml(const std::string& path);
SimulationConfig load_simulation_config_yaml(const std::string& path);

}  // namespace auctionlab
