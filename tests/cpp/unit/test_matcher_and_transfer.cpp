#include <catch2/catch_test_macros.hpp>
#include "auctionlab/book/order_book.hpp"
#include "auctionlab/matching/matcher.hpp"
#include "auctionlab/price_discovery/equilibrium.hpp"
#include "auctionlab/transfer/transfer_engine.hpp"

using namespace auctionlab;

namespace {
Order mk_ord(OrderId id, Side side, OrderType type, PriceTicks px, Quantity qty, SequenceNumber seq) {
    Order o;
    o.order_id = id;
    o.participant_id = static_cast<ParticipantId>(id);
    o.instrument_id = 1001;
    o.arrival_sequence = seq;
    o.timestamp_ns = static_cast<TimestampNs>(seq * 1000);
    o.side = side;
    o.type = type;
    o.limit_price_ticks = px;
    o.original_quantity = qty;
    o.remaining_quantity = qty;
    o.original_sequence = seq;
    o.original_timestamp_ns = o.timestamp_ns;
    return o;
}
}  // namespace

TEST_CASE("ThreeStageMatcher and TransferEngine invariants", "[matching][transfer]") {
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

    OrderBook book(1001);
    // Stage 1: Mkt Buy 50 vs Mkt Sell 30 -> 30 traded (Mkt Buy 20 left)
    REQUIRE(book.insert_order(mk_ord(1, Side::BUY, OrderType::MARKET, 0, 50, 1)) == ErrorCode::OK);
    REQUIRE(book.insert_order(mk_ord(2, Side::SELL, OrderType::MARKET, 0, 30, 2)) == ErrorCode::OK);
    // Stage 2: Mkt Buy 20 left vs Limit Sell 40 @ 100 -> 20 traded (Limit Sell 20 left)
    REQUIRE(book.insert_order(mk_ord(3, Side::SELL, OrderType::LIMIT, 100, 40, 3)) == ErrorCode::OK);
    // Stage 3: Limit Buy 50 @ 102 vs Limit Sell 20 left @ 100 -> 20 traded (Limit Buy 30 left)
    REQUIRE(book.insert_order(mk_ord(4, Side::BUY, OrderType::LIMIT, 102, 50, 4)) == ErrorCode::OK);

    book.lock_market_orders();
    auto eq = EquilibriumCalculator::discover(book, inst);
    REQUIRE(eq.price_discovered);
    REQUIRE(eq.price_ticks == 100);
    REQUIRE(eq.executable_quantity == 70);

    auto mres = ThreeStageMatcher::match(book, eq.price_ticks, 999999);
    REQUIRE(mres.stage1_qty == 30);
    REQUIRE(mres.stage2_qty == 20);
    REQUIRE(mres.stage3_qty == 20);
    REQUIRE(mres.total_traded_qty == 70);
    REQUIRE(mres.trades.size() == 3);
    for (const auto& t : mres.trades) {
        REQUIRE(t.execution_price_ticks == 100);
    }

    auto tres = TransferEngine::transfer_unmatched(book, eq.price_ticks);
    REQUIRE(tres.transferred_count == 1);
    REQUIRE(tres.transferred_buy_qty == 30);
    REQUIRE(tres.transferred_sell_qty == 0);
    REQUIRE(tres.orders[0].order_id == 4);
    REQUIRE(book.find_order(4)->state == OrderState::TRANSFERRED);
}
