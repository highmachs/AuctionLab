#include <catch2/catch_test_macros.hpp>
#include "auctionlab/book/order_book.hpp"

using namespace auctionlab;

namespace {
Order make_limit(OrderId id, Side side, PriceTicks px, Quantity qty, SequenceNumber seq) {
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
    o.original_sequence = seq;
    o.original_timestamp_ns = o.timestamp_ns;
    return o;
}

Order make_market(OrderId id, Side side, Quantity qty, SequenceNumber seq) {
    Order o = make_limit(id, side, 0, qty, seq);
    o.type = OrderType::MARKET;
    return o;
}
}  // namespace

TEST_CASE("OrderBook insert, priority, modify, cancel, lock, fill", "[book]") {
    OrderBook book(1001);

    REQUIRE(book.insert_order(make_limit(1, Side::BUY, 100, 10, 1)) == ErrorCode::OK);
    REQUIRE(book.insert_order(make_limit(2, Side::BUY, 100, 20, 2)) == ErrorCode::OK);
    REQUIRE(book.insert_order(make_limit(1, Side::BUY, 100, 10, 3)) == ErrorCode::DUPLICATE_ORDER_ID);
    REQUIRE(book.best_bid() == 100);

    // Qty reduction retains priority (order 1 stays ahead of order 2)
    REQUIRE(book.modify_order(1, 5, std::nullopt, 4, 4000, true) == ErrorCode::OK);
    REQUIRE(book.bids().at(100).front() == 1);

    // Qty increase loses priority (order 1 moves behind order 2)
    REQUIRE(book.modify_order(1, 15, std::nullopt, 5, 5000, true) == ErrorCode::OK);
    REQUIRE(book.bids().at(100).front() == 2);
    REQUIRE(book.bids().at(100).back() == 1);

    // Cancel order 2
    REQUIRE(book.cancel_order(2) == ErrorCode::OK);
    REQUIRE(book.find_order(2)->state == OrderState::CANCELLED);
    REQUIRE(book.find_order(2)->remaining_quantity == 0);

    // Market order lock
    REQUIRE(book.insert_order(make_market(3, Side::BUY, 50, 6)) == ErrorCode::OK);
    REQUIRE(book.lock_market_orders() == 1);
    REQUIRE(book.find_order(3)->locked);
    REQUIRE(book.cancel_order(3) == ErrorCode::MARKET_ORDER_LOCKED);

    // Fill order 1 partially then fully
    REQUIRE(book.fill_order(1, 5) == ErrorCode::OK);
    REQUIRE(book.find_order(1)->state == OrderState::PARTIALLY_FILLED);
    REQUIRE(book.fill_order(1, 10) == ErrorCode::OK);
    REQUIRE(book.find_order(1)->state == OrderState::FILLED);
    REQUIRE_FALSE(book.best_bid().has_value());
}
