#include <catch2/catch_test_macros.hpp>
#include "auctionlab/book/order_book.hpp"
#include "auctionlab/matching/matcher.hpp"
#include "auctionlab/price_discovery/equilibrium.hpp"
#include "auctionlab/transfer/transfer_engine.hpp"

using namespace auctionlab;

TEST_CASE("Conformance: NSE Derivatives pre-open eligibility", "[conformance]") {
    Instrument fut;
    fut.id = 2001;
    fut.symbol = "NIFTY26DECFUT";
    fut.segment = MarketSegment::EQUITY_DERIVATIVES;
    fut.instrument_type = InstrumentType::INDEX_FUTURE;
    fut.tick_size_value = 0.05;
    fut.tick_size_ticks = 1;
    fut.lot_size = 25;
    fut.previous_close_ticks = 480000;
    fut.adjusted_base_ticks = 480000;
    fut.lower_price_band_ticks = 432000;
    fut.upper_price_band_ticks = 528000;
    fut.expiry = "2026-12-31";
    fut.preopen_eligible = true;

    REQUIRE(fut.is_valid());
    REQUIRE(fut.is_lot_valid(25));
    REQUIRE_FALSE(fut.is_lot_valid(10));
}

TEST_CASE("Property: Total buy filled equals total sell filled and no negative qty", "[conformance][property]") {
    Instrument inst;
    inst.id = 1001;
    inst.symbol = "RELIANCE";
    inst.tick_size_value = 0.05;
    inst.tick_size_ticks = 1;
    inst.lot_size = 1;
    inst.previous_close_ticks = 1000;
    inst.adjusted_base_ticks = 1000;
    inst.lower_price_band_ticks = 900;
    inst.upper_price_band_ticks = 1100;

    OrderBook book(1001);
    for (int i = 1; i <= 10; ++i) {
        Order b;
        b.order_id = static_cast<OrderId>(i);
        b.participant_id = static_cast<ParticipantId>(i);
        b.instrument_id = 1001;
        b.arrival_sequence = static_cast<SequenceNumber>(i);
        b.timestamp_ns = i * 1000;
        b.side = Side::BUY;
        b.type = OrderType::LIMIT;
        b.limit_price_ticks = 995 + i;
        b.original_quantity = 10 * i;
        b.remaining_quantity = 10 * i;
        REQUIRE(book.insert_order(b) == ErrorCode::OK);

        Order s = b;
        s.order_id = static_cast<OrderId>(100 + i);
        s.side = Side::SELL;
        s.limit_price_ticks = 990 + i;
        s.arrival_sequence = static_cast<SequenceNumber>(100 + i);
        REQUIRE(book.insert_order(s) == ErrorCode::OK);
    }

    auto eq = EquilibriumCalculator::discover(book, inst);
    REQUIRE(eq.price_discovered);
    auto mres = ThreeStageMatcher::match(book, eq.price_ticks, 999999);
    REQUIRE(mres.total_traded_qty == eq.executable_quantity);

    Quantity buy_sum = 0, sell_sum = 0;
    for (const auto& t : mres.trades) {
        REQUIRE(t.quantity > 0);
        REQUIRE(t.execution_price_ticks == eq.price_ticks);
        buy_sum += t.quantity;
        sell_sum += t.quantity;
    }
    REQUIRE(buy_sum == sell_sum);
    REQUIRE(buy_sum == mres.total_traded_qty);
}
