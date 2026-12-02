#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <nlohmann/json.hpp>
#include "auctionlab/book/order_book.hpp"
#include "auctionlab/core/config.hpp"
#include "auctionlab/core/simulation_engine.hpp"
#include "auctionlab/matching/matcher.hpp"
#include "auctionlab/price_discovery/equilibrium.hpp"
#include "auctionlab/transfer/transfer_engine.hpp"

using namespace auctionlab;

namespace {

Instrument make_fixture_inst(const nlohmann::json& j) {
    Instrument inst;
    inst.id = 1001;
    inst.symbol = "FIXTURE";
    inst.tick_size_value = 0.05;
    inst.tick_size_ticks = 1;
    inst.lot_size = 1;
    inst.previous_close_ticks = j.at("previous_close_ticks").get<PriceTicks>();
    inst.adjusted_base_ticks = inst.previous_close_ticks;
    inst.lower_price_band_ticks = j.at("lower_band_ticks").get<PriceTicks>();
    inst.upper_price_band_ticks = j.at("upper_band_ticks").get<PriceTicks>();
    return inst;
}

void populate_book(OrderBook& book, const nlohmann::json& orders) {
    SequenceNumber seq = 1;
    for (const auto& o : orders) {
        Order ord;
        ord.order_id = o.at("id").get<OrderId>();
        ord.participant_id = static_cast<ParticipantId>(ord.order_id);
        ord.instrument_id = 1001;
        ord.arrival_sequence = seq++;
        ord.timestamp_ns = static_cast<TimestampNs>(seq * 1000);
        ord.side = *parse_side(o.at("side").get<std::string>());
        ord.type = *parse_order_type(o.at("type").get<std::string>());
        ord.limit_price_ticks = o.at("price_ticks").get<PriceTicks>();
        ord.original_quantity = o.at("qty").get<Quantity>();
        ord.remaining_quantity = ord.original_quantity;
        ord.original_sequence = ord.arrival_sequence;
        ord.original_timestamp_ns = ord.timestamp_ns;
        REQUIRE(book.insert_order(ord) == ErrorCode::OK);
    }
}

}  // namespace

TEST_CASE("Independent JSON fixtures: price discovery", "[conformance][fixtures]") {
    for (const char* path : {
             "specifications/fixtures/price_discovery/symmetric_tie_break.json",
             "specifications/fixtures/price_discovery/market_only_both_sides.json"}) {
        std::ifstream f(path);
        REQUIRE(f.is_open());
        auto j = nlohmann::json::parse(f);
        auto inst = make_fixture_inst(j);
        OrderBook book(1001);
        populate_book(book, j.at("orders"));

        auto eq = EquilibriumCalculator::discover(book, inst);
        const auto& exp = j.at("expected");
        REQUIRE(eq.price_discovered == exp.at("price_discovered").get<bool>());
        REQUIRE(eq.price_ticks == exp.at("price_ticks").get<PriceTicks>());
        REQUIRE(eq.executable_quantity == exp.at("executable_quantity").get<Quantity>());
        REQUIRE(eq.abs_imbalance == exp.at("abs_imbalance").get<Quantity>());
    }
}

TEST_CASE("Independent JSON fixtures: three-stage matching and transfer", "[conformance][fixtures]") {
    std::ifstream f("specifications/fixtures/matching/three_stage_partial.json");
    REQUIRE(f.is_open());
    auto j = nlohmann::json::parse(f);
    auto inst = make_fixture_inst(j);
    OrderBook book(1001);
    populate_book(book, j.at("orders"));
    book.lock_market_orders();

    auto eq = EquilibriumCalculator::discover(book, inst);
    const auto& exp = j.at("expected");
    REQUIRE(eq.price_ticks == exp.at("price_ticks").get<PriceTicks>());

    auto mres = ThreeStageMatcher::match(book, eq.price_ticks, 999999);
    REQUIRE(mres.stage1_qty == exp.at("stage1_qty").get<Quantity>());
    REQUIRE(mres.stage2_qty == exp.at("stage2_qty").get<Quantity>());
    REQUIRE(mres.stage3_qty == exp.at("stage3_qty").get<Quantity>());
    REQUIRE(mres.total_traded_qty == exp.at("total_traded_qty").get<Quantity>());

    auto tres = TransferEngine::transfer_unmatched(book, eq.price_ticks);
    REQUIRE(tres.transferred_count == exp.at("transferred_count").get<size_t>());
}

TEST_CASE("Independent JSON fixtures: transfer market conversion and fallback", "[conformance][fixtures]") {
    std::ifstream f("specifications/fixtures/transfers/market_conversion_and_fallback.json");
    REQUIRE(f.is_open());
    auto j = nlohmann::json::parse(f);
    auto inst = make_fixture_inst(j);
    OrderBook book(1001);
    populate_book(book, j.at("orders"));
    book.lock_market_orders();

    auto eq = EquilibriumCalculator::discover(book, inst);
    const auto& exp = j.at("expected");
    REQUIRE(eq.price_discovered == exp.at("price_discovered").get<bool>());

    PriceTicks fallback_px = eq.price_discovered ? eq.price_ticks : inst.previous_close_ticks;
    REQUIRE(fallback_px == exp.at("fallback_price_ticks").get<PriceTicks>());

    auto tres = TransferEngine::transfer_unmatched(book, fallback_px);
    REQUIRE(tres.transferred_count == exp.at("transferred_count").get<size_t>());
    REQUIRE(tres.market_conversion_count == exp.at("market_conversion_count").get<size_t>());
    REQUIRE(tres.transferred_buy_qty == exp.at("transferred_buy_qty").get<Quantity>());
    REQUIRE(tres.transferred_sell_qty == exp.at("transferred_sell_qty").get<Quantity>());
}

TEST_CASE("Independent JSON fixtures: full session lifecycle", "[conformance][fixtures]") {
    std::ifstream f("specifications/fixtures/sessions/full_session_lifecycle.json");
    REQUIRE(f.is_open());
    auto j = nlohmann::json::parse(f);

    auto sim_cfg = load_simulation_config_yaml("configs/simulation/default.yaml");
    auto ruleset = load_ruleset_yaml("specifications/rules/nse_equity_preopen_v1.yaml");
    sim_cfg.instruments.at(0).previous_close_ticks = j.at("previous_close_ticks").get<PriceTicks>();
    sim_cfg.instruments.at(0).adjusted_base_ticks = sim_cfg.instruments.at(0).previous_close_ticks;
    sim_cfg.instruments.at(0).lower_price_band_ticks = j.at("lower_band_ticks").get<PriceTicks>();
    sim_cfg.instruments.at(0).upper_price_band_ticks = j.at("upper_band_ticks").get<PriceTicks>();

    std::vector<EventEnvelope> events;
    for (const auto& ej : j.at("events")) {
        EventEnvelope ev;
        ev.event_id = ej.at("event_id").get<EventId>();
        ev.timestamp_ns = ej.at("timestamp_ns").get<TimestampNs>();
        ev.sequence = ej.at("sequence").get<SequenceNumber>();
        ev.instrument_id = ej.at("instrument_id").get<InstrumentId>();
        ev.source = ej.at("source").get<std::string>();
        ev.payload = ej.at("payload");
        ev.type = EventType::ORDER_SUBMIT;
        events.push_back(std::move(ev));
    }

    SimulationEngine engine(sim_cfg, ruleset);
    auto res = engine.run(events);
    const auto& exp = j.at("expected");
    REQUIRE(res.metrics.accepted_events == exp.at("accepted_events").get<size_t>());
    REQUIRE(res.metrics.rejected_events == exp.at("rejected_events").get<size_t>());
    REQUIRE(res.equilibrium.price_discovered == exp.at("price_discovered").get<bool>());
    REQUIRE(res.equilibrium.price_ticks == exp.at("price_ticks").get<PriceTicks>());
    REQUIRE(res.metrics.total_traded_qty == exp.at("total_traded_qty").get<Quantity>());
    REQUIRE(res.metrics.transferred_count == exp.at("transferred_count").get<size_t>());
}
