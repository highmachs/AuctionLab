#pragma once

#include <map>
#include <nlohmann/json.hpp>
#include <string>
#include <unordered_map>
#include <vector>
#include "auctionlab/book/order_book.hpp"
#include "auctionlab/core/config.hpp"
#include "auctionlab/core/types.hpp"
#include "auctionlab/events/event.hpp"
#include "auctionlab/matching/matcher.hpp"
#include "auctionlab/orders/order.hpp"
#include "auctionlab/price_discovery/equilibrium.hpp"
#include "auctionlab/replay/journal.hpp"
#include "auctionlab/state_machine/session_state_machine.hpp"
#include "auctionlab/transfer/transfer_engine.hpp"

namespace auctionlab {

struct IndicativeSnapshot {
    TimestampNs timestamp_ns{0};
    SequenceNumber sequence{0};
    InstrumentId instrument_id{0};
    EquilibriumResult equilibrium;
};

struct TimedBookSnapshot {
    TimestampNs timestamp_ns{0};
    SequenceNumber sequence{0};
    InstrumentId instrument_id{0};
    BookSnapshot snapshot;
};

struct InstrumentSimulationResult {
    InstrumentId instrument_id{0};
    EquilibriumResult equilibrium;
    MatchResult match_result;
    TransferResult transfer_result;
};

struct SimulationMetrics {
    size_t total_events{0};
    size_t accepted_events{0};
    size_t rejected_events{0};
    size_t orders_submitted{0};
    size_t orders_modified{0};
    size_t orders_cancelled{0};
    size_t market_orders_locked{0};
    size_t trade_count{0};
    Quantity total_traded_qty{0};
    Quantity stage1_qty{0};
    Quantity stage2_qty{0};
    Quantity stage3_qty{0};
    size_t transferred_count{0};
    size_t market_conversion_count{0};
    double duration_ms{0.0};
    double events_per_sec{0.0};

    nlohmann::json to_json() const {
        return nlohmann::json{
            {"total_events", total_events},
            {"accepted_events", accepted_events},
            {"rejected_events", rejected_events},
            {"orders_submitted", orders_submitted},
            {"orders_modified", orders_modified},
            {"orders_cancelled", orders_cancelled},
            {"market_orders_locked", market_orders_locked},
            {"trade_count", trade_count},
            {"total_traded_qty", total_traded_qty},
            {"stage1_qty", stage1_qty},
            {"stage2_qty", stage2_qty},
            {"stage3_qty", stage3_qty},
            {"transferred_count", transferred_count},
            {"market_conversion_count", market_conversion_count},
            {"duration_ms", duration_ms},
            {"events_per_sec", events_per_sec}
        };
    }
};

struct SimulationResult {
    EquilibriumResult equilibrium;
    MatchResult match_result;
    TransferResult transfer_result;
    SimulationMetrics metrics;
    std::map<InstrumentId, InstrumentSimulationResult> instrument_results;
    std::vector<IndicativeSnapshot> indicative_snapshots;
    std::vector<TimedBookSnapshot> book_snapshots;
    std::vector<Order> orders_initial;
    std::vector<Order> orders_final;
    std::string state_hash;
    bool failed{false};
    SequenceNumber last_sequence{0};
    ErrorCode failure_code{ErrorCode::OK};
    std::string failure_component;
    std::string failure_message;
};

class SimulationEngine {
public:
    SimulationEngine(SimulationConfig config, RulesetConfig ruleset);

    SimulationResult run(const std::vector<EventEnvelope>& input_events);
    SimulationResult run_synthetic();

    CheckpointState create_checkpoint(const std::vector<EventEnvelope>& prefix_events);
    SimulationResult replay_from_checkpoint(const CheckpointState& checkpoint,
                                            const std::vector<EventEnvelope>& delta_events);
    SimulationResult replay_from_checkpoint(const std::string& checkpoint_path,
                                            const std::vector<EventEnvelope>& delta_events);

    void export_artifacts(const std::string& output_dir, const SimulationResult& result) const;
    const Journal& journal() const noexcept { return journal_; }

private:
    SimulationResult run_internal(const std::vector<EventEnvelope>& events,
                                  const CheckpointState* checkpoint);

    ErrorCode process_event(const EventEnvelope& ev,
                            SessionStateMachine& sm,
                            OrderBook& book,
                            const Instrument& inst);

    std::string compute_state_hash(const SessionStateMachine& sm,
                                   const std::vector<InstrumentId>& sorted_ids,
                                   const std::unordered_map<InstrumentId, OrderBook>& books,
                                   const SimulationResult& res) const;

    SimulationConfig config_;
    RulesetConfig ruleset_;
    Journal journal_;
};

}  // namespace auctionlab
