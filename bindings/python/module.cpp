#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#include "auctionlab/book/order_book.hpp"
#include "auctionlab/core/config.hpp"
#include "auctionlab/core/simulation_engine.hpp"
#include "auctionlab/price_discovery/equilibrium.hpp"

namespace py = pybind11;
using namespace auctionlab;

PYBIND11_MODULE(_auctionlab_core, m) {
    m.doc() = "AuctionLab C++20 deterministic simulation core bindings";

    py::class_<EquilibriumResult>(m, "EquilibriumResult")
        .def_readonly("price_discovered", &EquilibriumResult::price_discovered)
        .def_readonly("price_ticks", &EquilibriumResult::price_ticks)
        .def_readonly("executable_quantity", &EquilibriumResult::executable_quantity)
        .def_readonly("demand", &EquilibriumResult::demand)
        .def_readonly("supply", &EquilibriumResult::supply)
        .def_readonly("unmatched_buy", &EquilibriumResult::unmatched_buy)
        .def_readonly("unmatched_sell", &EquilibriumResult::unmatched_sell)
        .def_readonly("signed_imbalance", &EquilibriumResult::signed_imbalance)
        .def_readonly("abs_imbalance", &EquilibriumResult::abs_imbalance)
        .def_readonly("selection_reason", &EquilibriumResult::selection_reason);

    py::class_<Trade>(m, "Trade")
        .def_readonly("trade_id", &Trade::trade_id)
        .def_readonly("instrument_id", &Trade::instrument_id)
        .def_readonly("buy_order_id", &Trade::buy_order_id)
        .def_readonly("sell_order_id", &Trade::sell_order_id)
        .def_readonly("execution_price_ticks", &Trade::execution_price_ticks)
        .def_readonly("quantity", &Trade::quantity)
        .def_readonly("execution_timestamp_ns", &Trade::execution_timestamp_ns);

    py::class_<TransferredOrder>(m, "TransferredOrder")
        .def_readonly("order_id", &TransferredOrder::order_id)
        .def_readonly("participant_id", &TransferredOrder::participant_id)
        .def_readonly("instrument_id", &TransferredOrder::instrument_id)
        .def_readonly("limit_price_ticks", &TransferredOrder::limit_price_ticks)
        .def_readonly("remaining_quantity", &TransferredOrder::remaining_quantity)
        .def_readonly("converted_from_market", &TransferredOrder::converted_from_market);

    py::class_<SimulationMetrics>(m, "SimulationMetrics")
        .def_readonly("total_events", &SimulationMetrics::total_events)
        .def_readonly("accepted_events", &SimulationMetrics::accepted_events)
        .def_readonly("rejected_events", &SimulationMetrics::rejected_events)
        .def_readonly("trade_count", &SimulationMetrics::trade_count)
        .def_readonly("total_traded_qty", &SimulationMetrics::total_traded_qty)
        .def_readonly("transferred_count", &SimulationMetrics::transferred_count)
        .def_readonly("duration_ms", &SimulationMetrics::duration_ms)
        .def_readonly("events_per_sec", &SimulationMetrics::events_per_sec);

    py::class_<MatchResult>(m, "MatchResult")
        .def_readonly("trades", &MatchResult::trades)
        .def_readonly("stage1_qty", &MatchResult::stage1_qty)
        .def_readonly("stage2_qty", &MatchResult::stage2_qty)
        .def_readonly("stage3_qty", &MatchResult::stage3_qty)
        .def_readonly("total_traded_qty", &MatchResult::total_traded_qty);

    py::class_<TransferResult>(m, "TransferResult")
        .def_readonly("orders", &TransferResult::orders)
        .def_readonly("transferred_buy_qty", &TransferResult::transferred_buy_qty)
        .def_readonly("transferred_sell_qty", &TransferResult::transferred_sell_qty)
        .def_readonly("transferred_count", &TransferResult::transferred_count)
        .def_readonly("market_conversion_count", &TransferResult::market_conversion_count);

    py::class_<PriceLevelSummary>(m, "PriceLevelSummary")
        .def_readonly("price_ticks", &PriceLevelSummary::price_ticks)
        .def_readonly("total_quantity", &PriceLevelSummary::total_quantity)
        .def_readonly("order_count", &PriceLevelSummary::order_count);

    py::class_<BookSnapshot>(m, "BookSnapshot")
        .def_readonly("market_buy_qty", &BookSnapshot::market_buy_qty)
        .def_readonly("market_sell_qty", &BookSnapshot::market_sell_qty)
        .def_readonly("market_buy_count", &BookSnapshot::market_buy_count)
        .def_readonly("market_sell_count", &BookSnapshot::market_sell_count)
        .def_readonly("bids", &BookSnapshot::bids)
        .def_readonly("asks", &BookSnapshot::asks);

    py::class_<IndicativeSnapshot>(m, "IndicativeSnapshot")
        .def_readonly("timestamp_ns", &IndicativeSnapshot::timestamp_ns)
        .def_readonly("sequence", &IndicativeSnapshot::sequence)
        .def_readonly("instrument_id", &IndicativeSnapshot::instrument_id)
        .def_readonly("equilibrium", &IndicativeSnapshot::equilibrium);

    py::class_<TimedBookSnapshot>(m, "TimedBookSnapshot")
        .def_readonly("timestamp_ns", &TimedBookSnapshot::timestamp_ns)
        .def_readonly("sequence", &TimedBookSnapshot::sequence)
        .def_readonly("instrument_id", &TimedBookSnapshot::instrument_id)
        .def_readonly("snapshot", &TimedBookSnapshot::snapshot);

    py::class_<SimulationResult>(m, "SimulationResult")
        .def_readonly("equilibrium", &SimulationResult::equilibrium)
        .def_readonly("match_result", &SimulationResult::match_result)
        .def_readonly("transfer_result", &SimulationResult::transfer_result)
        .def_readonly("metrics", &SimulationResult::metrics)
        .def_readonly("indicative_snapshots", &SimulationResult::indicative_snapshots)
        .def_readonly("book_snapshots", &SimulationResult::book_snapshots)
        .def_readonly("state_hash", &SimulationResult::state_hash);

    py::class_<SimulationEngine>(m, "SimulationEngine")
        .def("run_synthetic", &SimulationEngine::run_synthetic,
             py::call_guard<py::gil_scoped_release>())
        .def("export_artifacts", &SimulationEngine::export_artifacts);

    m.def("create_engine_from_config", [](const std::string& config_path,
                                         const std::string& ruleset_path) {
        auto sim_cfg = load_simulation_config_yaml(config_path);
        auto ruleset = load_ruleset_yaml(ruleset_path);
        return SimulationEngine(std::move(sim_cfg), std::move(ruleset));
    });

    m.def("run_synthetic_session", [](const std::string& config_path,
                                      const std::string& ruleset_path,
                                      const std::string& regime,
                                      uint64_t seed,
                                      size_t order_count,
                                      size_t snapshot_interval_events,
                                      int64_t previous_close_ticks) {
        auto sim_cfg = load_simulation_config_yaml(config_path);
        auto ruleset = load_ruleset_yaml(ruleset_path);
        sim_cfg.seed = seed;
        sim_cfg.data_generator.regime = regime;
        sim_cfg.data_generator.order_count = order_count;
        sim_cfg.engine.record_event_journal = false;
        sim_cfg.engine.record_book_snapshots = true;
        sim_cfg.engine.snapshot_interval_events = snapshot_interval_events;
        if (previous_close_ticks > 0 && !sim_cfg.instruments.empty()) {
            auto& inst = sim_cfg.instruments[0];
            inst.previous_close_ticks = previous_close_ticks;
            inst.adjusted_base_ticks = previous_close_ticks;
            inst.lower_price_band_ticks = std::max<PriceTicks>(1, previous_close_ticks * 9 / 10);
            inst.upper_price_band_ticks = previous_close_ticks * 11 / 10;
        }
        SimulationEngine engine(std::move(sim_cfg), std::move(ruleset));
        py::gil_scoped_release release;
        return engine.run_synthetic();
    });

    m.def("discover_equilibrium_from_levels", [](PriceTicks previous_close_ticks,
                                                 PriceTicks lower_band_ticks,
                                                 PriceTicks upper_band_ticks,
                                                 Quantity market_buy_qty,
                                                 Quantity market_sell_qty,
                                                 const std::vector<std::tuple<PriceTicks, Quantity, Quantity>>& levels) {
        Instrument inst;
        inst.id = 1001;
        inst.symbol = "NSE_L2";
        inst.tick_size_ticks = 1;
        inst.tick_size_value = 0.05;
        inst.lot_size = 1;
        inst.previous_close_ticks = previous_close_ticks;
        inst.adjusted_base_ticks = previous_close_ticks;
        inst.lower_price_band_ticks = lower_band_ticks;
        inst.upper_price_band_ticks = upper_band_ticks;

        OrderBook book(inst.id, std::max<size_t>(64, levels.size() * 2 + 16));
        OrderId next_id = 1;
        SequenceNumber next_seq = 1;

        auto add_ord = [&](Side s, OrderType t, PriceTicks px, Quantity qty) {
            if (qty <= 0) return;
            Order o;
            o.order_id = next_id++;
            o.participant_id = 1;
            o.instrument_id = inst.id;
            o.arrival_sequence = next_seq++;
            o.timestamp_ns = static_cast<TimestampNs>(o.arrival_sequence) * 1000;
            o.side = s;
            o.type = t;
            o.limit_price_ticks = px;
            o.original_quantity = qty;
            o.remaining_quantity = qty;
            o.original_sequence = o.arrival_sequence;
            o.original_timestamp_ns = o.timestamp_ns;
            book.insert_order(std::move(o));
        };

        add_ord(Side::BUY, OrderType::MARKET, 0, market_buy_qty);
        add_ord(Side::SELL, OrderType::MARKET, 0, market_sell_qty);
        for (const auto& [px, bq, sq] : levels) {
            if (bq > 0) add_ord(Side::BUY, OrderType::LIMIT, px, bq);
            if (sq > 0) add_ord(Side::SELL, OrderType::LIMIT, px, sq);
        }
        return EquilibriumCalculator::discover(book, inst);
    });
}
