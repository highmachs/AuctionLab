#include "auctionlab/core/simulation_engine.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include "auctionlab/events/synthetic_generator.hpp"
#include "auctionlab/replay/sha256.hpp"

namespace auctionlab {

SimulationEngine::SimulationEngine(SimulationConfig config, RulesetConfig ruleset)
    : config_(std::move(config)), ruleset_(std::move(ruleset)) {}

SimulationResult SimulationEngine::run_synthetic() {
    SessionStateMachine sm(ruleset_, config_.random_closure, config_.seed);
    const auto& inst = config_.instruments.at(0);
    auto events = SyntheticGenerator::generate(
        config_, inst, sm.phase_1_start_ns(), sm.phase_2_start_ns(), sm.random_closure_ns());
    return run(events);
}

SimulationResult SimulationEngine::run(const std::vector<EventEnvelope>& input_events) {
    auto t0 = std::chrono::steady_clock::now();
    journal_.clear();

    SimulationResult res;
    const auto& inst = config_.instruments.at(0);
    SessionStateMachine sm(ruleset_, config_.random_closure, config_.seed);
    OrderBook book(inst.id);

    sm.transition_to(SessionPhase::PHASE_1_MARKET_AND_LIMIT);

    TimestampNs last_ts = -1;
    SequenceNumber last_seq = 0;

    for (const auto& ev : input_events) {
        ++res.metrics.total_events;

        // Advance phase based on event timestamp
        if (sm.current_phase() == SessionPhase::PHASE_1_MARKET_AND_LIMIT &&
            ev.timestamp_ns >= sm.phase_2_start_ns()) {
            sm.transition_to(SessionPhase::PHASE_2_LIMIT_ONLY);
            res.metrics.market_orders_locked += book.lock_market_orders();
        }
        if (sm.current_phase() == SessionPhase::PHASE_2_LIMIT_ONLY &&
            ev.timestamp_ns >= sm.random_closure_ns()) {
            sm.transition_to(SessionPhase::ORDER_ENTRY_RANDOMLY_CLOSED);
        }

        ErrorCode err = ErrorCode::OK;
        if (ev.timestamp_ns < last_ts) {
            err = ErrorCode::INVALID_TIMESTAMP;
        } else if (ev.timestamp_ns == last_ts && ev.sequence <= last_seq) {
            err = ErrorCode::INVALID_SEQUENCE;
        } else {
            last_ts = ev.timestamp_ns;
            last_seq = ev.sequence;
            err = process_event(ev, sm, book, inst);
        }

        EventEnvelope logged = ev;
        logged.accepted = (err == ErrorCode::OK);
        logged.error_code = err;
        if (err == ErrorCode::OK) {
            ++res.metrics.accepted_events;
            if (ev.type == EventType::ORDER_SUBMIT) ++res.metrics.orders_submitted;
            else if (ev.type == EventType::ORDER_MODIFY) ++res.metrics.orders_modified;
            else if (ev.type == EventType::ORDER_CANCEL) ++res.metrics.orders_cancelled;
        } else {
            ++res.metrics.rejected_events;
            logged.message = std::string(to_string(err));
        }

        if (config_.engine.record_event_journal) {
            journal_.append(std::move(logged));
        }

        if (config_.engine.record_book_snapshots &&
            config_.engine.snapshot_interval_events > 0 &&
            (res.metrics.total_events % config_.engine.snapshot_interval_events == 0)) {
            res.indicative_snapshots.push_back(
                {ev.timestamp_ns, ev.sequence, EquilibriumCalculator::discover(book, inst)});
        }
    }

    // Ensure we reach closure & matching
    if (sm.current_phase() == SessionPhase::PHASE_1_MARKET_AND_LIMIT) {
        sm.transition_to(SessionPhase::PHASE_2_LIMIT_ONLY);
        res.metrics.market_orders_locked += book.lock_market_orders();
    }
    if (sm.current_phase() == SessionPhase::PHASE_2_LIMIT_ONLY) {
        sm.transition_to(SessionPhase::ORDER_ENTRY_RANDOMLY_CLOSED);
    }
    if (sm.current_phase() == SessionPhase::ORDER_ENTRY_RANDOMLY_CLOSED) {
        sm.transition_to(SessionPhase::MATCHING);
    }

    res.equilibrium = EquilibriumCalculator::discover(book, inst);

    if (res.equilibrium.price_discovered) {
        res.match_result = ThreeStageMatcher::match(
            book, res.equilibrium.price_ticks, sm.random_closure_ns());
        res.metrics.trade_count = res.match_result.trades.size();
        res.metrics.total_traded_qty = res.match_result.total_traded_qty;
        res.metrics.stage1_qty = res.match_result.stage1_qty;
        res.metrics.stage2_qty = res.match_result.stage2_qty;
        res.metrics.stage3_qty = res.match_result.stage3_qty;
    }

    sm.transition_to(SessionPhase::BUFFER);
    PriceTicks transfer_px = res.equilibrium.price_discovered
                                 ? res.equilibrium.price_ticks
                                 : inst.previous_close_ticks;
    res.transfer_result = TransferEngine::transfer_unmatched(book, transfer_px);
    res.metrics.transferred_count = res.transfer_result.transferred_count;
    res.metrics.market_conversion_count = res.transfer_result.market_conversion_count;

    sm.transition_to(SessionPhase::CONTINUOUS_TRADING);
    sm.transition_to(SessionPhase::COMPLETED);

    auto t1 = std::chrono::steady_clock::now();
    res.metrics.duration_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    if (res.metrics.duration_ms > 0.0) {
        res.metrics.events_per_sec =
            (static_cast<double>(res.metrics.total_events) * 1000.0) / res.metrics.duration_ms;
    }

    res.state_hash = compute_state_hash(sm, book, res);
    return res;
}

ErrorCode SimulationEngine::process_event(const EventEnvelope& ev,
                                          SessionStateMachine& sm,
                                          OrderBook& book,
                                          const Instrument& inst) {
    if (ev.instrument_id != inst.id) return ErrorCode::INVALID_INSTRUMENT;

    if (ev.type == EventType::ORDER_SUBMIT) {
        auto otype = parse_order_type(ev.payload.value("order_type", ""));
        auto side = parse_side(ev.payload.value("side", ""));
        if (!otype) return ErrorCode::INVALID_ORDER_TYPE;
        if (!side) return ErrorCode::INVALID_EVENT;

        ErrorCode phase_err = sm.validate_order_submit(*otype);
        if (phase_err != ErrorCode::OK) return phase_err;

        Quantity qty = ev.payload.value("quantity", Quantity{0});
        if (qty <= 0) return ErrorCode::INVALID_QUANTITY;
        if (!inst.is_lot_valid(qty)) return ErrorCode::LOT_SIZE_VIOLATION;

        PriceTicks px = ev.payload.value("limit_price_ticks", PriceTicks{0});
        if (*otype == OrderType::LIMIT) {
            if (!inst.is_tick_aligned(px)) return ErrorCode::INVALID_PRICE;
            if (!inst.is_within_price_band(px)) return ErrorCode::PRICE_BAND_VIOLATION;
        } else {
            px = 0;
        }

        Order ord;
        ord.order_id = ev.payload.value("order_id", OrderId{0});
        ord.participant_id = ev.payload.value("participant_id", ParticipantId{0});
        ord.instrument_id = inst.id;
        ord.arrival_sequence = ev.sequence;
        ord.timestamp_ns = ev.timestamp_ns;
        ord.original_sequence = ev.sequence;
        ord.original_timestamp_ns = ev.timestamp_ns;
        ord.side = *side;
        ord.type = *otype;
        ord.limit_price_ticks = px;
        ord.original_quantity = qty;
        ord.remaining_quantity = qty;
        return book.insert_order(std::move(ord));
    }

    if (ev.type == EventType::ORDER_CANCEL) {
        OrderId oid = ev.payload.value("order_id", OrderId{0});
        const Order* existing = book.find_order(oid);
        if (!existing) return ErrorCode::ORDER_NOT_FOUND;
        ErrorCode phase_err = sm.validate_order_cancel(existing->type, existing->locked);
        if (phase_err != ErrorCode::OK) return phase_err;
        return book.cancel_order(oid);
    }

    if (ev.type == EventType::ORDER_MODIFY) {
        OrderId oid = ev.payload.value("order_id", OrderId{0});
        const Order* existing = book.find_order(oid);
        if (!existing) return ErrorCode::ORDER_NOT_FOUND;
        ErrorCode phase_err = sm.validate_order_modify(existing->type, existing->locked);
        if (phase_err != ErrorCode::OK) return phase_err;

        Quantity new_qty = ev.payload.value("new_quantity", Quantity{0});
        if (new_qty <= 0) return ErrorCode::INVALID_QUANTITY;
        if (!inst.is_lot_valid(new_qty)) return ErrorCode::LOT_SIZE_VIOLATION;

        std::optional<PriceTicks> new_px;
        if (ev.payload.contains("new_limit_price_ticks")) {
            PriceTicks px = ev.payload.at("new_limit_price_ticks").get<PriceTicks>();
            if (existing->type == OrderType::LIMIT) {
                if (!inst.is_tick_aligned(px)) return ErrorCode::INVALID_PRICE;
                if (!inst.is_within_price_band(px)) return ErrorCode::PRICE_BAND_VIOLATION;
            }
            new_px = px;
        }
        return book.modify_order(oid, new_qty, new_px, ev.sequence, ev.timestamp_ns,
                                 ruleset_.qty_reduction_retains_priority);
    }

    return ErrorCode::INVALID_EVENT;
}

std::string SimulationEngine::compute_state_hash(const SessionStateMachine& sm,
                                                 const OrderBook& book,
                                                 const SimulationResult& res) const {
    nlohmann::json canonical;
    canonical["phase"] = to_string(sm.current_phase());
    canonical["equilibrium"] = res.equilibrium.to_json();
    canonical["trade_count"] = res.match_result.trades.size();
    canonical["total_traded_qty"] = res.match_result.total_traded_qty;
    canonical["transferred_count"] = res.transfer_result.transferred_count;
    canonical["order_count"] = book.all_orders().size();
    return Sha256::hash(canonical.dump());
}

void SimulationEngine::export_artifacts(const std::string& output_dir,
                                        const SimulationResult& result) const {
    namespace fs = std::filesystem;
    fs::create_directories(output_dir);

    auto write_json = [&](const std::string& name, const nlohmann::json& j) {
        std::ofstream f(fs::path(output_dir) / name);
        f << j.dump(2) << "\n";
    };

    write_json("metadata.json", {
        {"name", config_.name},
        {"seed", config_.seed},
        {"session_date", config_.session_date},
        {"ruleset_id", config_.ruleset_id},
        {"ruleset_version", config_.ruleset_version},
        {"engine_version", kEngineVersion},
        {"provenance", "SYNTHETIC"},
        {"replayable", true}
    });

    if (config_.engine.record_event_journal) {
        journal_.write_jsonl((fs::path(output_dir) / "events.jsonl").string());
    }

    write_json("equilibrium.json", result.equilibrium.to_json());
    write_json("metrics.json", result.metrics.to_json());

    nlohmann::json trades_arr = nlohmann::json::array();
    for (const auto& t : result.match_result.trades) trades_arr.push_back(t.to_json());
    write_json("trades.json", trades_arr);

    nlohmann::json trans_arr = nlohmann::json::array();
    for (const auto& o : result.transfer_result.orders) trans_arr.push_back(o.to_json());
    write_json("transferred_orders.json", trans_arr);

    nlohmann::json snaps_arr = nlohmann::json::array();
    for (const auto& s : result.indicative_snapshots) {
        snaps_arr.push_back({
            {"timestamp_ns", s.timestamp_ns},
            {"sequence", s.sequence},
            {"equilibrium", s.equilibrium.to_json()}
        });
    }
    write_json("indicative_price_snapshots.json", snaps_arr);

    {
        std::ofstream hf(fs::path(output_dir) / "state_hash.txt");
        hf << result.state_hash << "\n";
    }

    {
        std::ofstream rf(fs::path(output_dir) / "report.md");
        rf << "# AuctionLab Simulation Report: " << config_.name << "\n\n"
           << "- **Seed:** " << config_.seed << "\n"
           << "- **Equilibrium Discovered:** " << (result.equilibrium.price_discovered ? "Yes" : "No") << "\n"
           << "- **Equilibrium Price (ticks):** " << result.equilibrium.price_ticks << "\n"
           << "- **Executable Quantity:** " << result.equilibrium.executable_quantity << "\n"
           << "- **Total Traded Qty:** " << result.metrics.total_traded_qty << "\n"
           << "- **Trades:** " << result.metrics.trade_count << "\n"
           << "- **Transferred Orders:** " << result.metrics.transferred_count << "\n"
           << "- **State Hash (SHA-256):** `" << result.state_hash << "`\n";
    }
}

}  // namespace auctionlab
