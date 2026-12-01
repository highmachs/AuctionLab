#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <nlohmann/json.hpp>
#include "auctionlab/book/order_book.hpp"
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
