#include "auctionlab/core/config.hpp"
#include <yaml-cpp/yaml.h>
#include <set>
#include <unordered_set>

namespace auctionlab {

namespace {

void check_unknown_keys(const YAML::Node& node,
                        const std::set<std::string>& allowed,
                        const std::string& path) {
    if (!node.IsMap()) {
        throw ConfigError(path, "Expected a YAML map");
    }
    for (const auto& it : node) {
        std::string key = it.first.as<std::string>();
        if (allowed.find(key) == allowed.end()) {
            throw ConfigError(path + "." + key, "Unknown key in strict config mode");
        }
    }
}

template <typename T>
T require_key(const YAML::Node& node, const std::string& key, const std::string& path) {
    if (!node[key] || node[key].IsNull()) {
        throw ConfigError(path + "." + key, "Missing required key");
    }
    try {
        return node[key].as<T>();
    } catch (const YAML::Exception& e) {
        throw ConfigError(path + "." + key, std::string("Invalid type: ") + e.what());
    }
}

}  // namespace

RulesetConfig load_ruleset_yaml(const std::string& path) {
    YAML::Node root;
    try {
        root = YAML::LoadFile(path);
    } catch (const YAML::Exception& e) {
        throw ConfigError(path, std::string("Failed to load YAML: ") + e.what());
    }

    check_unknown_keys(root,
                       {"rule_id", "version", "exchange", "segment", "instrument_categories",
                        "effective_date", "timezone", "source_url", "verification_date",
                        "schedule", "eligible_orders", "phase_rules", "matching"},
                       "ruleset");

    RulesetConfig cfg;
    cfg.rule_id = require_key<std::string>(root, "rule_id", "ruleset");
    cfg.version = require_key<std::string>(root, "version", "ruleset");
    cfg.exchange = require_key<std::string>(root, "exchange", "ruleset");
    auto seg_str = require_key<std::string>(root, "segment", "ruleset");
    auto seg = parse_segment(seg_str);
    if (!seg) {
        throw ConfigError("ruleset.segment", "Invalid segment: " + seg_str);
    }
    cfg.segment = *seg;

    if (root["timezone"]) cfg.timezone = root["timezone"].as<std::string>();
    if (root["effective_date"]) cfg.effective_date = root["effective_date"].as<std::string>();
    if (root["source_url"]) cfg.source_url = root["source_url"].as<std::string>();
    if (root["verification_date"]) cfg.verification_date = root["verification_date"].as<std::string>();

    auto cats = root["instrument_categories"];
    if (!cats || !cats.IsSequence() || cats.size() == 0) {
        throw ConfigError("ruleset.instrument_categories", "Must be a non-empty sequence");
    }
    for (const auto& c : cats) {
        auto it = parse_instrument_type(c.as<std::string>());
        if (!it) {
            throw ConfigError("ruleset.instrument_categories", "Invalid instrument type");
        }
        cfg.instrument_categories.push_back(*it);
    }

    if (root["schedule"]) {
        const auto& s = root["schedule"];
        check_unknown_keys(s,
                           {"phase_1_start", "phase_1_end", "phase_2_start",
                            "random_closure_earliest", "random_closure_latest",
                            "matching_end", "buffer_end"},
                           "ruleset.schedule");
        cfg.phase_1_start = require_key<std::string>(s, "phase_1_start", "ruleset.schedule");
        cfg.phase_1_end = require_key<std::string>(s, "phase_1_end", "ruleset.schedule");
        cfg.phase_2_start = require_key<std::string>(s, "phase_2_start", "ruleset.schedule");
        cfg.random_closure_earliest = require_key<std::string>(s, "random_closure_earliest", "ruleset.schedule");
        cfg.random_closure_latest = require_key<std::string>(s, "random_closure_latest", "ruleset.schedule");
        cfg.matching_end = require_key<std::string>(s, "matching_end", "ruleset.schedule");
        cfg.buffer_end = require_key<std::string>(s, "buffer_end", "ruleset.schedule");
    }

    if (root["phase_rules"]) {
        const auto& pr = root["phase_rules"];
        if (pr["phase_1_allow_market_submit"]) cfg.phase_1_allow_market_submit = pr["phase_1_allow_market_submit"].as<bool>();
        if (pr["phase_1_allow_market_modify_cancel"]) cfg.phase_1_allow_market_modify_cancel = pr["phase_1_allow_market_modify_cancel"].as<bool>();
        if (pr["phase_2_allow_market_submit"]) cfg.phase_2_allow_market_submit = pr["phase_2_allow_market_submit"].as<bool>();
        if (pr["phase_2_allow_market_modify_cancel"]) cfg.phase_2_allow_market_modify_cancel = pr["phase_2_allow_market_modify_cancel"].as<bool>();
        if (pr["lock_market_orders_at_phase_2"]) cfg.lock_market_orders_at_phase_2 = pr["lock_market_orders_at_phase_2"].as<bool>();
        if (pr["qty_reduction_retains_priority"]) cfg.qty_reduction_retains_priority = pr["qty_reduction_retains_priority"].as<bool>();
    }

    return cfg;
}

SimulationConfig load_simulation_config_yaml(const std::string& path) {
    YAML::Node root;
    try {
        root = YAML::LoadFile(path);
    } catch (const YAML::Exception& e) {
        throw ConfigError(path, std::string("Failed to load YAML: ") + e.what());
    }

    check_unknown_keys(root, {"simulation"}, "root");
    const auto& sim = root["simulation"];
    if (!sim || !sim.IsMap()) {
        throw ConfigError("simulation", "Missing required 'simulation' section");
    }

    check_unknown_keys(sim,
                       {"name", "seed", "timezone", "session_date", "ruleset",
                        "random_closure", "engine", "instruments", "data_generator"},
                       "simulation");

    SimulationConfig cfg;
    cfg.name = require_key<std::string>(sim, "name", "simulation");
    if (!sim["seed"] || sim["seed"].IsNull()) {
        throw ConfigError("simulation.seed", "Seed is required in deterministic mode");
    }
    cfg.seed = sim["seed"].as<uint64_t>();
    cfg.has_seed = true;
    cfg.timezone = require_key<std::string>(sim, "timezone", "simulation");
    cfg.session_date = require_key<std::string>(sim, "session_date", "simulation");

    const auto& rs = sim["ruleset"];
    if (!rs || !rs.IsMap()) {
        throw ConfigError("simulation.ruleset", "Missing required ruleset section");
    }
    check_unknown_keys(rs, {"id", "version"}, "simulation.ruleset");
    cfg.ruleset_id = require_key<std::string>(rs, "id", "simulation.ruleset");
    cfg.ruleset_version = require_key<std::string>(rs, "version", "simulation.ruleset");

    if (sim["random_closure"]) {
        const auto& rc = sim["random_closure"];
        check_unknown_keys(rc, {"enabled", "fixed_time", "earliest", "latest"}, "simulation.random_closure");
        if (rc["enabled"]) cfg.random_closure.enabled = rc["enabled"].as<bool>();
        if (rc["fixed_time"] && !rc["fixed_time"].IsNull()) {
            cfg.random_closure.fixed_time = rc["fixed_time"].as<std::string>();
        }
        if (rc["earliest"]) cfg.random_closure.earliest = rc["earliest"].as<std::string>();
        if (rc["latest"]) cfg.random_closure.latest = rc["latest"].as<std::string>();
        if (cfg.random_closure.earliest > cfg.random_closure.latest) {
            throw ConfigError("simulation.random_closure", "earliest must be <= latest");
        }
    }

    if (sim["engine"]) {
        const auto& eng = sim["engine"];
        check_unknown_keys(eng,
                           {"event_queue_capacity", "record_event_journal",
                            "record_book_snapshots", "snapshot_interval_events"},
                           "simulation.engine");
        if (eng["event_queue_capacity"]) cfg.engine.event_queue_capacity = eng["event_queue_capacity"].as<size_t>();
        if (eng["record_event_journal"]) cfg.engine.record_event_journal = eng["record_event_journal"].as<bool>();
        if (eng["record_book_snapshots"]) cfg.engine.record_book_snapshots = eng["record_book_snapshots"].as<bool>();
        if (eng["snapshot_interval_events"]) cfg.engine.snapshot_interval_events = eng["snapshot_interval_events"].as<size_t>();
    }

    const auto& insts = sim["instruments"];
    if (!insts || !insts.IsSequence() || insts.size() == 0) {
        throw ConfigError("simulation.instruments", "At least one instrument is required");
    }
    std::unordered_set<InstrumentId> seen_ids;
    for (size_t i = 0; i < insts.size(); ++i) {
        std::string ipath = "simulation.instruments[" + std::to_string(i) + "]";
        const auto& in = insts[i];
        check_unknown_keys(in,
                           {"id", "symbol", "segment", "instrument_type", "tick_size",
                            "lot_size", "previous_close", "adjusted_base_price",
                            "lower_price_band", "upper_price_band", "expiry", "preopen_eligible"},
                           ipath);
        Instrument inst;
        inst.id = require_key<InstrumentId>(in, "id", ipath);
        if (!seen_ids.insert(inst.id).second) {
            throw ConfigError(ipath + ".id", "Duplicate instrument ID");
        }
        inst.symbol = require_key<std::string>(in, "symbol", ipath);
        auto seg = parse_segment(require_key<std::string>(in, "segment", ipath));
        if (!seg) throw ConfigError(ipath + ".segment", "Invalid market segment");
        inst.segment = *seg;

        auto itype = parse_instrument_type(require_key<std::string>(in, "instrument_type", ipath));
        if (!itype) throw ConfigError(ipath + ".instrument_type", "Invalid instrument type");
        inst.instrument_type = *itype;

        inst.tick_size_value = require_key<double>(in, "tick_size", ipath);
        inst.tick_size_ticks = 1;
        inst.lot_size = require_key<Quantity>(in, "lot_size", ipath);

        auto to_t = [&](const std::string& field) -> PriceTicks {
            double val = require_key<double>(in, field, ipath);
            auto t = Instrument::price_to_ticks(val, inst.tick_size_value);
            if (!t) {
                throw ConfigError(ipath + "." + field, "Price must be positive and tick-aligned");
            }
            return *t;
        };
        inst.previous_close_ticks = to_t("previous_close");
        inst.adjusted_base_ticks = to_t("adjusted_base_price");
        inst.lower_price_band_ticks = to_t("lower_price_band");
        inst.upper_price_band_ticks = to_t("upper_price_band");
        if (in["expiry"] && !in["expiry"].IsNull()) inst.expiry = in["expiry"].as<std::string>();
        if (in["preopen_eligible"]) inst.preopen_eligible = in["preopen_eligible"].as<bool>();

        if (!inst.preopen_eligible) {
            throw ConfigError(ipath + ".preopen_eligible", "Instrument is not preopen_eligible");
        }
        std::string reason;
        if (!inst.is_valid(&reason)) {
            throw ConfigError(ipath, reason);
        }
        cfg.instruments.push_back(std::move(inst));
    }

    if (sim["data_generator"]) {
        const auto& dg = sim["data_generator"];
        check_unknown_keys(dg,
                           {"enabled", "mode", "regime", "order_count", "arrival_distribution",
                            "market_order_ratio", "buy_order_ratio", "price_distribution",
                            "cancellation_ratio", "modification_ratio",
                            "price_std_ticks", "imbalance_bias", "cluster_burst_prob"},
                           "simulation.data_generator");
        if (dg["enabled"]) cfg.data_generator.enabled = dg["enabled"].as<bool>();
        if (dg["mode"]) cfg.data_generator.mode = dg["mode"].as<std::string>();
        if (dg["regime"]) cfg.data_generator.regime = dg["regime"].as<std::string>();
        if (dg["order_count"]) cfg.data_generator.order_count = dg["order_count"].as<size_t>();
        if (dg["arrival_distribution"]) cfg.data_generator.arrival_distribution = dg["arrival_distribution"].as<std::string>();
        if (dg["market_order_ratio"]) cfg.data_generator.market_order_ratio = dg["market_order_ratio"].as<double>();
        if (dg["buy_order_ratio"]) cfg.data_generator.buy_order_ratio = dg["buy_order_ratio"].as<double>();
        if (dg["price_distribution"]) cfg.data_generator.price_distribution = dg["price_distribution"].as<std::string>();
        if (dg["cancellation_ratio"]) cfg.data_generator.cancellation_ratio = dg["cancellation_ratio"].as<double>();
        if (dg["modification_ratio"]) cfg.data_generator.modification_ratio = dg["modification_ratio"].as<double>();
        if (dg["price_std_ticks"]) cfg.data_generator.price_std_ticks = dg["price_std_ticks"].as<double>();
        if (dg["imbalance_bias"]) cfg.data_generator.imbalance_bias = dg["imbalance_bias"].as<double>();
        if (dg["cluster_burst_prob"]) cfg.data_generator.cluster_burst_prob = dg["cluster_burst_prob"].as<double>();

        auto check_ratio = [&](double r, const std::string& f) {
            if (r < 0.0 || r > 1.0) {
                throw ConfigError("simulation.data_generator." + f, "Ratio must be in [0.0, 1.0]");
            }
        };
        check_ratio(cfg.data_generator.market_order_ratio, "market_order_ratio");
        check_ratio(cfg.data_generator.buy_order_ratio, "buy_order_ratio");
        check_ratio(cfg.data_generator.cancellation_ratio, "cancellation_ratio");
        check_ratio(cfg.data_generator.modification_ratio, "modification_ratio");
    }

    return cfg;
}

}  // namespace auctionlab
