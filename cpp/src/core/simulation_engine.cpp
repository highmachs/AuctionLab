#include "auctionlab/core/simulation_engine.hpp"
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include "auctionlab/events/synthetic_generator.hpp"
#include "auctionlab/replay/sha256.hpp"

namespace auctionlab {

namespace {

std::shared_ptr<spdlog::logger> get_auctionlab_logger() {
    auto logger = spdlog::get("auctionlab");
    if (!logger) {
        logger = spdlog::stdout_color_mt("auctionlab");
        logger->set_level(spdlog::level::warn);
        logger->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%n] [%^%l%$] %v");
    }
    return logger;
}

}  // namespace

SimulationEngine::SimulationEngine(SimulationConfig config, RulesetConfig ruleset)
    : config_(std::move(config)), ruleset_(std::move(ruleset)) {}

SimulationResult SimulationEngine::run_synthetic() {
    SessionStateMachine sm(ruleset_, config_.random_closure, config_.seed);
    if (config_.instruments.size() <= 1) {
        const auto& inst = config_.instruments.at(0);
        auto events = SyntheticGenerator::generate(
            config_, inst, sm.phase_1_start_ns(), sm.phase_2_start_ns(), sm.random_closure_ns());
        return run(events);
    }

    // Multi-instrument synthetic generation: generate per-instrument streams and merge chronologically
    std::vector<EventEnvelope> all_events;
    const size_t n_inst = config_.instruments.size();
    SimulationConfig per_inst_cfg = config_;
    per_inst_cfg.data_generator.order_count = std::max<size_t>(1, config_.data_generator.order_count / n_inst);

    for (size_t i = 0; i < n_inst; ++i) {
        per_inst_cfg.seed = config_.seed + static_cast<uint64_t>(i) * 1009ULL;
        auto inst_events = SyntheticGenerator::generate(
            per_inst_cfg, config_.instruments[i],
            sm.phase_1_start_ns(), sm.phase_2_start_ns(), sm.random_closure_ns());
        const OrderId id_offset = static_cast<OrderId>(i) * 10000000ULL;
        for (auto& ev : inst_events) {
            if (ev.payload.contains("order_id")) {
                ev.payload["order_id"] = ev.payload["order_id"].get<OrderId>() + id_offset;
            }
            all_events.push_back(std::move(ev));
        }
    }

    std::stable_sort(all_events.begin(), all_events.end(),
                     [](const EventEnvelope& a, const EventEnvelope& b) {
                         if (a.timestamp_ns != b.timestamp_ns) return a.timestamp_ns < b.timestamp_ns;
                         return a.sequence < b.sequence;
                     });
    for (size_t i = 0; i < all_events.size(); ++i) {
        all_events[i].event_id = static_cast<EventId>(i + 1);
        all_events[i].sequence = static_cast<SequenceNumber>(i + 1);
    }
    return run(all_events);
}

SimulationResult SimulationEngine::run(const std::vector<EventEnvelope>& input_events) {
    return run_internal(input_events, nullptr);
}

CheckpointState SimulationEngine::create_checkpoint(const std::vector<EventEnvelope>& prefix_events) {
    SessionStateMachine sm(ruleset_, config_.random_closure, config_.seed);
    std::unordered_map<InstrumentId, Instrument> instruments;
    std::unordered_map<InstrumentId, OrderBook> books;
    std::vector<InstrumentId> sorted_ids;

    for (const auto& inst : config_.instruments) {
        instruments.emplace(inst.id, inst);
        books.try_emplace(inst.id, inst.id, std::max<size_t>(1024, config_.data_generator.order_count + 16));
        sorted_ids.push_back(inst.id);
    }
    std::sort(sorted_ids.begin(), sorted_ids.end());

    sm.transition_to(SessionPhase::PHASE_1_MARKET_AND_LIMIT);

    CheckpointState cp;
    for (const auto& ev : prefix_events) {
        ++cp.total_events;
        if (sm.current_phase() == SessionPhase::PHASE_1_MARKET_AND_LIMIT &&
            ev.timestamp_ns >= sm.phase_2_start_ns()) {
            sm.transition_to(SessionPhase::PHASE_2_LIMIT_ONLY);
            for (InstrumentId id : sorted_ids) {
                cp.market_orders_locked += books.at(id).lock_market_orders();
            }
        }
        if (sm.current_phase() == SessionPhase::PHASE_2_LIMIT_ONLY &&
            ev.timestamp_ns >= sm.random_closure_ns()) {
            sm.transition_to(SessionPhase::ORDER_ENTRY_RANDOMLY_CLOSED);
        }

        ErrorCode err = ErrorCode::OK;
        if (ev.timestamp_ns < cp.last_timestamp_ns) {
            err = ErrorCode::INVALID_TIMESTAMP;
        } else if (ev.timestamp_ns == cp.last_timestamp_ns && ev.sequence <= cp.last_sequence) {
            err = ErrorCode::INVALID_SEQUENCE;
        } else {
            cp.last_timestamp_ns = ev.timestamp_ns;
            cp.last_sequence = ev.sequence;
            auto iit = instruments.find(ev.instrument_id);
            auto bit = books.find(ev.instrument_id);
            if (iit == instruments.end() || bit == books.end()) {
                err = ErrorCode::INVALID_INSTRUMENT;
            } else {
                err = process_event(ev, sm, bit->second, iit->second);
            }
        }

        if (err == ErrorCode::OK) {
            ++cp.accepted_events;
            if (ev.type == EventType::ORDER_SUBMIT) ++cp.orders_submitted;
            else if (ev.type == EventType::ORDER_MODIFY) ++cp.orders_modified;
            else if (ev.type == EventType::ORDER_CANCEL) ++cp.orders_cancelled;
        } else {
            ++cp.rejected_events;
        }
    }

    cp.phase = sm.current_phase();
    for (InstrumentId id : sorted_ids) {
        std::vector<Order> orders;
        const auto& slots = books.at(id).order_pool().slots();
        orders.reserve(slots.size());
        for (const auto& slot : slots) {
            orders.push_back(slot.order);
        }
        std::sort(orders.begin(), orders.end(), [](const Order& a, const Order& b) {
            if (a.arrival_sequence != b.arrival_sequence) return a.arrival_sequence < b.arrival_sequence;
            return a.order_id < b.order_id;
        });
        cp.books.emplace(id, std::move(orders));
    }
    cp.state_hash = Sha256::hash(cp.to_json().dump());
    return cp;
}

SimulationResult SimulationEngine::replay_from_checkpoint(
    const CheckpointState& checkpoint,
    const std::vector<EventEnvelope>& delta_events) {
    return run_internal(delta_events, &checkpoint);
}

SimulationResult SimulationEngine::replay_from_checkpoint(
    const std::string& checkpoint_path,
    const std::vector<EventEnvelope>& delta_events) {
    auto cp = CheckpointState::load_from_file(checkpoint_path);
    return run_internal(delta_events, &cp);
}

SimulationResult SimulationEngine::run_internal(const std::vector<EventEnvelope>& events,
                                                const CheckpointState* checkpoint) {
    auto logger = get_auctionlab_logger();
    auto t0 = std::chrono::steady_clock::now();
    journal_.clear();

    SimulationResult res;
    std::unordered_map<InstrumentId, Instrument> instruments;
    std::unordered_map<InstrumentId, OrderBook> books;
    std::vector<InstrumentId> sorted_ids;

    const size_t pool_cap = std::max<size_t>(1024, (events.size() * 4) / 5 + 64);
    for (const auto& inst : config_.instruments) {
        instruments.emplace(inst.id, inst);
        books.try_emplace(inst.id, inst.id, pool_cap);
        sorted_ids.push_back(inst.id);
    }
    std::sort(sorted_ids.begin(), sorted_ids.end());

    SessionStateMachine sm(ruleset_, config_.random_closure, config_.seed);

    logger->info("simulation_start name={} seed={} ruleset={}@{} instruments={}",
                 config_.name, config_.seed, config_.ruleset_id, config_.ruleset_version,
                 sorted_ids.size());

    TimestampNs last_ts = -1;
    SequenceNumber last_seq = 0;

    try {
        if (checkpoint != nullptr) {
            // Restore state machine phase along valid transitions
            if (checkpoint->phase >= SessionPhase::PHASE_1_MARKET_AND_LIMIT) {
                sm.transition_to(SessionPhase::PHASE_1_MARKET_AND_LIMIT);
            }
            if (checkpoint->phase >= SessionPhase::PHASE_2_LIMIT_ONLY) {
                sm.transition_to(SessionPhase::PHASE_2_LIMIT_ONLY);
            }
            if (checkpoint->phase >= SessionPhase::ORDER_ENTRY_RANDOMLY_CLOSED) {
                sm.transition_to(SessionPhase::ORDER_ENTRY_RANDOMLY_CLOSED);
            }
            last_ts = checkpoint->last_timestamp_ns;
            last_seq = checkpoint->last_sequence;
            res.metrics.total_events = checkpoint->total_events;
            res.metrics.accepted_events = checkpoint->accepted_events;
            res.metrics.rejected_events = checkpoint->rejected_events;
            res.metrics.orders_submitted = checkpoint->orders_submitted;
            res.metrics.orders_modified = checkpoint->orders_modified;
            res.metrics.orders_cancelled = checkpoint->orders_cancelled;
            res.metrics.market_orders_locked = checkpoint->market_orders_locked;

            for (const auto& [inst_id, orders] : checkpoint->books) {
                auto book_it = books.find(inst_id);
                if (book_it != books.end()) {
                    for (const auto& ord : orders) {
                        book_it->second.restore_order(ord);
                    }
                }
            }
        } else {
            sm.transition_to(SessionPhase::PHASE_1_MARKET_AND_LIMIT);
            logger->info("phase_change phase={} timestamp_ns={} market_orders_locked=0",
                         to_string(sm.current_phase()), sm.phase_1_start_ns());
        }

        InstrumentId cached_inst_id = 0;
        const Instrument* cached_inst = nullptr;
        OrderBook* cached_book = nullptr;
        const bool trace_enabled = logger->should_log(spdlog::level::trace);

        for (const auto& ev : events) {
            ++res.metrics.total_events;

            // Advance phase based on event timestamp
            if (sm.current_phase() == SessionPhase::PHASE_1_MARKET_AND_LIMIT &&
                ev.timestamp_ns >= sm.phase_2_start_ns()) {
                sm.transition_to(SessionPhase::PHASE_2_LIMIT_ONLY);
                size_t newly_locked = 0;
                for (InstrumentId id : sorted_ids) {
                    newly_locked += books.at(id).lock_market_orders();
                }
                res.metrics.market_orders_locked += newly_locked;
                logger->info("phase_change phase={} timestamp_ns={} market_orders_locked={}",
                             to_string(sm.current_phase()), ev.timestamp_ns, newly_locked);
            }
            if (sm.current_phase() == SessionPhase::PHASE_2_LIMIT_ONLY &&
                ev.timestamp_ns >= sm.random_closure_ns()) {
                sm.transition_to(SessionPhase::ORDER_ENTRY_RANDOMLY_CLOSED);
                logger->info("phase_change phase={} timestamp_ns={} market_orders_locked={}",
                             to_string(sm.current_phase()), ev.timestamp_ns, res.metrics.market_orders_locked);
            }

            ErrorCode err = ErrorCode::OK;
            if (ev.timestamp_ns < last_ts) {
                err = ErrorCode::INVALID_TIMESTAMP;
            } else if (ev.timestamp_ns == last_ts && ev.sequence <= last_seq) {
                err = ErrorCode::INVALID_SEQUENCE;
            } else {
                last_ts = ev.timestamp_ns;
                last_seq = ev.sequence;
                if (ev.instrument_id != cached_inst_id || cached_inst == nullptr) {
                    auto iit = instruments.find(ev.instrument_id);
                    auto bit = books.find(ev.instrument_id);
                    if (iit == instruments.end() || bit == books.end()) {
                        cached_inst_id = 0;
                        cached_inst = nullptr;
                        cached_book = nullptr;
                        err = ErrorCode::INVALID_INSTRUMENT;
                    } else {
                        cached_inst_id = ev.instrument_id;
                        cached_inst = &iit->second;
                        cached_book = &bit->second;
                        err = process_event(ev, sm, *cached_book, *cached_inst);
                    }
                } else {
                    err = process_event(ev, sm, *cached_book, *cached_inst);
                }
            }

            if (trace_enabled) {
                logger->trace("event id={} seq={} ts={} inst={} outcome={}",
                              ev.event_id, ev.sequence, ev.timestamp_ns, ev.instrument_id, to_string(err));
            }

            if (err == ErrorCode::OK) {
                ++res.metrics.accepted_events;
                if (ev.type == EventType::ORDER_SUBMIT) {
                    ++res.metrics.orders_submitted;
                    if (config_.engine.record_event_journal && cached_book != nullptr) {
                        const Order* inserted = cached_book->find_order(
                            ev.payload.value("order_id", OrderId{0}));
                        if (inserted) {
                            res.orders_initial.push_back(*inserted);
                        }
                    }
                } else if (ev.type == EventType::ORDER_MODIFY) {
                    ++res.metrics.orders_modified;
                } else if (ev.type == EventType::ORDER_CANCEL) {
                    ++res.metrics.orders_cancelled;
                }
            } else {
                ++res.metrics.rejected_events;
            }

            if (config_.engine.record_event_journal) {
                EventEnvelope logged = ev;
                logged.accepted = (err == ErrorCode::OK);
                logged.error_code = err;
                if (err != ErrorCode::OK) {
                    logged.message = std::string(to_string(err));
                }
                journal_.append(std::move(logged));
            }

            if (config_.engine.record_book_snapshots &&
                config_.engine.snapshot_interval_events > 0 &&
                (res.metrics.total_events % config_.engine.snapshot_interval_events == 0)) {
                for (InstrumentId id : sorted_ids) {
                    const auto& b = books.at(id);
                    const auto& inst = instruments.at(id);
                    res.indicative_snapshots.push_back(
                        {ev.timestamp_ns, ev.sequence, id, EquilibriumCalculator::discover(b, inst)});
                    res.book_snapshots.push_back(
                        {ev.timestamp_ns, ev.sequence, id, b.snapshot(10)});
                }
            }
        }
    } catch (const std::exception& ex) {
        res.failed = true;
        res.last_sequence = last_seq;
        res.failure_code = ErrorCode::INVALID_EVENT;
        res.failure_component = "SimulationEngine";
        res.failure_message = ex.what();
        logger->error("simulation_failed last_sequence={} error={}", last_seq, ex.what());
        auto t1 = std::chrono::steady_clock::now();
        res.metrics.duration_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        return res;
    }

    // Ensure we reach closure & matching
    if (sm.current_phase() == SessionPhase::PHASE_1_MARKET_AND_LIMIT) {
        sm.transition_to(SessionPhase::PHASE_2_LIMIT_ONLY);
        size_t newly_locked = 0;
        for (InstrumentId id : sorted_ids) {
            newly_locked += books.at(id).lock_market_orders();
        }
        res.metrics.market_orders_locked += newly_locked;
        logger->info("phase_change phase={} timestamp_ns={} market_orders_locked={}",
                     to_string(sm.current_phase()), sm.phase_2_start_ns(), newly_locked);
    }
    if (sm.current_phase() == SessionPhase::PHASE_2_LIMIT_ONLY) {
        sm.transition_to(SessionPhase::ORDER_ENTRY_RANDOMLY_CLOSED);
        logger->info("phase_change phase={} timestamp_ns={} market_orders_locked={}",
                     to_string(sm.current_phase()), sm.random_closure_ns(), res.metrics.market_orders_locked);
    }
    if (sm.current_phase() == SessionPhase::ORDER_ENTRY_RANDOMLY_CLOSED) {
        sm.transition_to(SessionPhase::MATCHING);
        logger->info("phase_change phase={} timestamp_ns={} market_orders_locked={}",
                     to_string(sm.current_phase()), sm.random_closure_ns(), res.metrics.market_orders_locked);
    }

    uint64_t next_trade_id = 1;
    for (InstrumentId id : sorted_ids) {
        auto& book = books.at(id);
        const auto& inst = instruments.at(id);
        InstrumentSimulationResult inst_res;
        inst_res.instrument_id = id;
        inst_res.equilibrium = EquilibriumCalculator::discover(book, inst);

        logger->info("equilibrium_discovered instrument_id={} discovered={} price_ticks={} executable_qty={} reason={}",
                     id, inst_res.equilibrium.price_discovered, inst_res.equilibrium.price_ticks,
                     inst_res.equilibrium.executable_quantity, inst_res.equilibrium.selection_reason);

        if (inst_res.equilibrium.price_discovered) {
            inst_res.match_result = ThreeStageMatcher::match(
                book, inst_res.equilibrium.price_ticks, sm.random_closure_ns(), next_trade_id);
            next_trade_id += inst_res.match_result.trades.size();
            res.metrics.trade_count += inst_res.match_result.trades.size();
            res.metrics.total_traded_qty += inst_res.match_result.total_traded_qty;
            res.metrics.stage1_qty += inst_res.match_result.stage1_qty;
            res.metrics.stage2_qty += inst_res.match_result.stage2_qty;
            res.metrics.stage3_qty += inst_res.match_result.stage3_qty;

            res.match_result.trades.insert(
                res.match_result.trades.end(),
                inst_res.match_result.trades.begin(),
                inst_res.match_result.trades.end());
            res.match_result.total_traded_qty += inst_res.match_result.total_traded_qty;
            res.match_result.stage1_qty += inst_res.match_result.stage1_qty;
            res.match_result.stage2_qty += inst_res.match_result.stage2_qty;
            res.match_result.stage3_qty += inst_res.match_result.stage3_qty;
        }

        res.instrument_results.emplace(id, std::move(inst_res));
    }

    logger->info("matching_complete trades={} stage1_qty={} stage2_qty={} stage3_qty={}",
                 res.metrics.trade_count, res.metrics.stage1_qty,
                 res.metrics.stage2_qty, res.metrics.stage3_qty);

    sm.transition_to(SessionPhase::BUFFER);
    for (InstrumentId id : sorted_ids) {
        auto& book = books.at(id);
        const auto& inst = instruments.at(id);
        auto& inst_res = res.instrument_results.at(id);
        PriceTicks transfer_px = inst_res.equilibrium.price_discovered
                                     ? inst_res.equilibrium.price_ticks
                                     : inst.previous_close_ticks;
        inst_res.transfer_result = TransferEngine::transfer_unmatched(book, transfer_px);
        res.metrics.transferred_count += inst_res.transfer_result.transferred_count;
        res.metrics.market_conversion_count += inst_res.transfer_result.market_conversion_count;

        res.transfer_result.orders.insert(
            res.transfer_result.orders.end(),
            inst_res.transfer_result.orders.begin(),
            inst_res.transfer_result.orders.end());
        res.transfer_result.transferred_buy_qty += inst_res.transfer_result.transferred_buy_qty;
        res.transfer_result.transferred_sell_qty += inst_res.transfer_result.transferred_sell_qty;
        res.transfer_result.transferred_count += inst_res.transfer_result.transferred_count;
        res.transfer_result.market_conversion_count += inst_res.transfer_result.market_conversion_count;
    }

    logger->info("transfer_complete transferred_count={} market_conversions={}",
                 res.metrics.transferred_count, res.metrics.market_conversion_count);

    // Populate top-level primary equilibrium for backward compatibility
    if (!sorted_ids.empty()) {
        res.equilibrium = res.instrument_results.at(sorted_ids.front()).equilibrium;
    }

    if (config_.engine.record_event_journal) {
        for (InstrumentId id : sorted_ids) {
            for (const auto& slot : books.at(id).order_pool().slots()) {
                res.orders_final.push_back(slot.order);
            }
        }
    }

    sm.transition_to(SessionPhase::CONTINUOUS_TRADING);
    sm.transition_to(SessionPhase::COMPLETED);

    auto t1 = std::chrono::steady_clock::now();
    res.metrics.duration_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    if (res.metrics.duration_ms > 0.0) {
        res.metrics.events_per_sec =
            (static_cast<double>(res.metrics.total_events) * 1000.0) / res.metrics.duration_ms;
    }

    res.state_hash = compute_state_hash(sm, sorted_ids, books, res);

    logger->info("simulation_complete duration_ms={:.3f} events_per_sec={:.1f} state_hash={}",
                 res.metrics.duration_ms, res.metrics.events_per_sec, res.state_hash);
    return res;
}

ErrorCode SimulationEngine::process_event(
    const EventEnvelope& ev,
    SessionStateMachine& sm,
    OrderBook& book,
    const Instrument& inst) {
    if (ev.instrument_id != inst.id) {
        return ErrorCode::INVALID_INSTRUMENT;
    }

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

std::string SimulationEngine::compute_state_hash(
    const SessionStateMachine& sm,
    const std::vector<InstrumentId>& sorted_ids,
    const std::unordered_map<InstrumentId, OrderBook>& books,
    const SimulationResult& res) const {
    nlohmann::json canonical;
    canonical["phase"] = to_string(sm.current_phase());
    nlohmann::json inst_arr = nlohmann::json::array();
    for (InstrumentId id : sorted_ids) {
        const auto& ir = res.instrument_results.at(id);
        inst_arr.push_back({
            {"instrument_id", id},
            {"equilibrium", ir.equilibrium.to_json()},
            {"trade_count", ir.match_result.trades.size()},
            {"total_traded_qty", ir.match_result.total_traded_qty},
            {"transferred_count", ir.transfer_result.transferred_count},
            {"order_count", books.at(id).order_count()}
        });
    }
    canonical["instruments"] = std::move(inst_arr);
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
        {"instrument_count", config_.instruments.size()},
        {"provenance", "SYNTHETIC"},
        {"replayable", !result.failed},
        {"status", result.failed ? "failed" : "completed"}
    });

    if (result.failed) {
        write_json("error.json", {
            {"status", "failed"},
            {"last_sequence", result.last_sequence},
            {"failure_code", std::string(to_string(result.failure_code))},
            {"failure_component", result.failure_component},
            {"failure_message", result.failure_message}
        });
        if (config_.engine.record_event_journal) {
            journal_.write_jsonl((fs::path(output_dir) / "events.jsonl").string());
        }
        return;
    }

    // Export ruleset.json
    write_json("ruleset.json", {
        {"rule_id", ruleset_.rule_id},
        {"version", ruleset_.version},
        {"exchange", ruleset_.exchange},
        {"segment", std::string(to_string(ruleset_.segment))},
        {"effective_date", ruleset_.effective_date},
        {"timezone", ruleset_.timezone},
        {"phase_1_start", ruleset_.phase_1_start},
        {"phase_1_end", ruleset_.phase_1_end},
        {"phase_2_start", ruleset_.phase_2_start},
        {"random_closure_earliest", ruleset_.random_closure_earliest},
        {"random_closure_latest", ruleset_.random_closure_latest},
        {"matching_end", ruleset_.matching_end},
        {"buffer_end", ruleset_.buffer_end},
        {"allow_market_orders", ruleset_.allow_market_orders},
        {"allow_limit_orders", ruleset_.allow_limit_orders},
        {"lock_market_orders_at_phase_2", ruleset_.lock_market_orders_at_phase_2},
        {"qty_reduction_retains_priority", ruleset_.qty_reduction_retains_priority},
        {"three_stage_matching", ruleset_.three_stage_matching},
        {"price_discovery_independent", ruleset_.price_discovery_independent},
        {"fallback_to_previous_close_on_no_discovery", ruleset_.fallback_to_previous_close_on_no_discovery}
    });

    // Export configuration.yaml
    {
        std::ofstream cf(fs::path(output_dir) / "configuration.yaml");
        cf << "simulation:\n"
           << "  name: " << config_.name << "\n"
           << "  seed: " << config_.seed << "\n"
           << "  timezone: " << config_.timezone << "\n"
           << "  session_date: " << config_.session_date << "\n"
           << "  ruleset: {id: " << config_.ruleset_id << ", version: " << config_.ruleset_version << "}\n"
           << "  random_closure:\n"
           << "    enabled: " << (config_.random_closure.enabled ? "true" : "false") << "\n"
           << "    earliest: '" << config_.random_closure.earliest << "'\n"
           << "    latest: '" << config_.random_closure.latest << "'\n"
           << "  engine:\n"
           << "    event_queue_capacity: " << config_.engine.event_queue_capacity << "\n"
           << "    record_event_journal: " << (config_.engine.record_event_journal ? "true" : "false") << "\n"
           << "    record_book_snapshots: " << (config_.engine.record_book_snapshots ? "true" : "false") << "\n"
           << "    snapshot_interval_events: " << config_.engine.snapshot_interval_events << "\n"
           << "  instruments:\n";
        for (const auto& inst : config_.instruments) {
            cf << "    - {id: " << inst.id
               << ", symbol: " << inst.symbol
               << ", segment: " << to_string(inst.segment)
               << ", instrument_type: " << to_string(inst.instrument_type)
               << ", tick_size: " << inst.tick_size_value
               << ", lot_size: " << inst.lot_size
               << ", previous_close_ticks: " << inst.previous_close_ticks
               << ", lower_price_band_ticks: " << inst.lower_price_band_ticks
               << ", upper_price_band_ticks: " << inst.upper_price_band_ticks
               << ", preopen_eligible: " << (inst.preopen_eligible ? "true" : "false") << "}\n";
        }
    }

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

    nlohmann::json init_arr = nlohmann::json::array();
    for (const auto& o : result.orders_initial) init_arr.push_back(o.to_json());
    write_json("orders_initial.json", init_arr);

    nlohmann::json final_arr = nlohmann::json::array();
    for (const auto& o : result.orders_final) final_arr.push_back(o.to_json());
    write_json("orders_final.json", final_arr);

    nlohmann::json snaps_arr = nlohmann::json::array();
    for (const auto& s : result.indicative_snapshots) {
        snaps_arr.push_back({
            {"timestamp_ns", s.timestamp_ns},
            {"sequence", s.sequence},
            {"instrument_id", s.instrument_id},
            {"equilibrium", s.equilibrium.to_json()}
        });
    }
    write_json("indicative_price_snapshots.json", snaps_arr);

    nlohmann::json book_snaps_arr = nlohmann::json::array();
    for (const auto& bs : result.book_snapshots) {
        nlohmann::json bids_arr = nlohmann::json::array();
        for (const auto& lvl : bs.snapshot.bids) {
            bids_arr.push_back({{"price_ticks", lvl.price_ticks}, {"total_quantity", lvl.total_quantity}, {"order_count", lvl.order_count}});
        }
        nlohmann::json asks_arr = nlohmann::json::array();
        for (const auto& lvl : bs.snapshot.asks) {
            asks_arr.push_back({{"price_ticks", lvl.price_ticks}, {"total_quantity", lvl.total_quantity}, {"order_count", lvl.order_count}});
        }
        book_snaps_arr.push_back({
            {"timestamp_ns", bs.timestamp_ns},
            {"sequence", bs.sequence},
            {"instrument_id", bs.instrument_id},
            {"market_buy_qty", bs.snapshot.market_buy_qty},
            {"market_sell_qty", bs.snapshot.market_sell_qty},
            {"market_buy_count", bs.snapshot.market_buy_count},
            {"market_sell_count", bs.snapshot.market_sell_count},
            {"bids", std::move(bids_arr)},
            {"asks", std::move(asks_arr)}
        });
    }
    write_json("order_book_snapshots.json", book_snaps_arr);

    {
        std::ofstream hf(fs::path(output_dir) / "state_hash.txt");
        hf << result.state_hash << "\n";
    }

    {
        std::ofstream rf(fs::path(output_dir) / "report.md");
        rf << "# AuctionLab Simulation Report: " << config_.name << "\n\n"
           << "- **Seed:** " << config_.seed << "\n"
           << "- **Instruments:** " << config_.instruments.size() << "\n"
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
