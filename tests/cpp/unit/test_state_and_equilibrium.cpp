#include <catch2/catch_test_macros.hpp>
#include "auctionlab/book/order_book.hpp"
#include "auctionlab/core/config.hpp"
#include "auctionlab/price_discovery/equilibrium.hpp"
#include "auctionlab/state_machine/session_state_machine.hpp"

using namespace auctionlab;

namespace {
Instrument make_inst() {
    Instrument inst;
    inst.id = 1001;
    inst.symbol = "RELIANCE";
    inst.tick_size_value = 0.05;
    inst.tick_size_ticks = 1;
    inst.lot_size = 1;
    inst.previous_close_ticks = 100;
    inst.adjusted_base_ticks = 100;
    inst.lower_price_band_ticks = 80;
    inst.upper_price_band_ticks = 120;
    return inst;
}

Order make_lim(OrderId id, Side side, PriceTicks px, Quantity qty, SequenceNumber seq) {
    Order o;
    o.order_id = id;
    o.participant_id = 1;
    o.instrument_id = 1001;
    o.arrival_sequence = seq;
    o.timestamp_ns = static_cast<TimestampNs>(seq * 1000);
    o.side = side;
    o.type = OrderType::LIMIT;
    o.limit_price_ticks = px;
    o.original_quantity = qty;
    o.remaining_quantity = qty;
    return o;
}
}  // namespace

TEST_CASE("SessionStateMachine phase transitions and seeded closure", "[state_machine]") {
    RulesetConfig rs;
    RandomClosureConfig rc;
    rc.enabled = true;
    rc.earliest = "09:08:00";
    rc.latest = "09:10:00";

    SessionStateMachine sm1(rs, rc, 42);
    SessionStateMachine sm2(rs, rc, 42);
    REQUIRE(sm1.random_closure_ns() == sm2.random_closure_ns());
    REQUIRE(sm1.random_closure_ns() >= SessionStateMachine::parse_hhmmss_to_ns("09:08:00"));
    REQUIRE(sm1.random_closure_ns() <= SessionStateMachine::parse_hhmmss_to_ns("09:10:00"));

    REQUIRE(sm1.transition_to(SessionPhase::PHASE_1_MARKET_AND_LIMIT) == ErrorCode::OK);
    REQUIRE(sm1.validate_order_submit(OrderType::MARKET) == ErrorCode::OK);

    REQUIRE(sm1.transition_to(SessionPhase::PHASE_2_LIMIT_ONLY) == ErrorCode::OK);
    REQUIRE(sm1.validate_order_submit(OrderType::MARKET) == ErrorCode::MARKET_ORDER_ENTRY_CLOSED);
    REQUIRE(sm1.validate_order_submit(OrderType::LIMIT) == ErrorCode::OK);
    REQUIRE(sm1.validate_order_cancel(OrderType::MARKET, true) == ErrorCode::MARKET_ORDER_LOCKED);
}

TEST_CASE("EquilibriumCalculator discovery and tie-breaking", "[equilibrium]") {
    Instrument inst = make_inst();
    OrderBook book(1001);

    // Buy: 100 @ 102, 100 @ 100
    // Sell: 100 @ 99, 100 @ 101
    // At 100: D=200, S=100 -> V=100, |I|=100
    // At 101: D=100, S=200 -> V=100, |I|=100
    // Both V=100, |I|=100 -> closest to ref (100) selects 100!
    REQUIRE(book.insert_order(make_lim(1, Side::BUY, 102, 100, 1)) == ErrorCode::OK);
    REQUIRE(book.insert_order(make_lim(2, Side::BUY, 100, 100, 2)) == ErrorCode::OK);
    REQUIRE(book.insert_order(make_lim(3, Side::SELL, 99, 100, 3)) == ErrorCode::OK);
    REQUIRE(book.insert_order(make_lim(4, Side::SELL, 101, 100, 4)) == ErrorCode::OK);

    auto eq = EquilibriumCalculator::discover(book, inst);
    REQUIRE(eq.price_discovered);
    REQUIRE(eq.price_ticks == 100);
    REQUIRE(eq.executable_quantity == 100);
    REQUIRE(eq.abs_imbalance == 100);
}
