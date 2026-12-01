#include "auctionlab/matching/matcher.hpp"
#include <algorithm>
#include <vector>

namespace auctionlab {

MatchResult ThreeStageMatcher::match(OrderBook& book,
                                     PriceTicks equilibrium_price_ticks,
                                     TimestampNs execution_timestamp_ns,
                                     uint64_t starting_trade_id) {
    MatchResult res;
    uint64_t next_trade_id = starting_trade_id;

    auto emit_trade = [&](OrderId buy_id, OrderId sell_id, Quantity qty, MatchStage stage) {
        const Order* b = book.find_order(buy_id);
        const Order* s = book.find_order(sell_id);
        Trade t;
        t.trade_id = next_trade_id++;
        t.instrument_id = book.instrument_id();
        t.buy_order_id = buy_id;
        t.sell_order_id = sell_id;
        t.buyer_id = b->participant_id;
        t.seller_id = s->participant_id;
        t.execution_price_ticks = equilibrium_price_ticks;
        t.quantity = qty;
        t.execution_timestamp_ns = execution_timestamp_ns;
        t.stage = stage;
        book.fill_order(buy_id, qty);
        book.fill_order(sell_id, qty);
        res.trades.push_back(t);
        res.total_traded_qty += qty;
        if (stage == MatchStage::MARKET_MARKET) res.stage1_qty += qty;
        else if (stage == MatchStage::MARKET_LIMIT) res.stage2_qty += qty;
        else res.stage3_qty += qty;
    };

    // Stage 1: Market-Market (FIFO vs FIFO)
    while (!book.market_buys().empty() && !book.market_sells().empty()) {
        OrderId buy_id = book.market_buys().front();
        OrderId sell_id = book.market_sells().front();
        Quantity qty = std::min(book.find_order(buy_id)->remaining_quantity,
                                book.find_order(sell_id)->remaining_quantity);
        emit_trade(buy_id, sell_id, qty, MatchStage::MARKET_MARKET);
    }

    // Stage 2a: Residual Market Buys vs Lowest Eligible Asks (<= equilibrium)
    while (!book.market_buys().empty() && !book.asks().empty()) {
        auto ask_it = book.asks().begin();
        if (ask_it->first > equilibrium_price_ticks) break;
        OrderId buy_id = book.market_buys().front();
        OrderId sell_id = ask_it->second.front();
        Quantity qty = std::min(book.find_order(buy_id)->remaining_quantity,
                                book.find_order(sell_id)->remaining_quantity);
        emit_trade(buy_id, sell_id, qty, MatchStage::MARKET_LIMIT);
    }

    // Stage 2b: Residual Market Sells vs Highest Eligible Bids (>= equilibrium)
    while (!book.market_sells().empty() && !book.bids().empty()) {
        auto bid_it = book.bids().begin();
        if (bid_it->first < equilibrium_price_ticks) break;
        OrderId buy_id = bid_it->second.front();
        OrderId sell_id = book.market_sells().front();
        Quantity qty = std::min(book.find_order(buy_id)->remaining_quantity,
                                book.find_order(sell_id)->remaining_quantity);
        emit_trade(buy_id, sell_id, qty, MatchStage::MARKET_LIMIT);
    }

    // Stage 3: Remaining Limit-Limit (bid >= equilibrium, ask <= equilibrium)
    while (!book.bids().empty() && !book.asks().empty()) {
        auto bid_it = book.bids().begin();
        auto ask_it = book.asks().begin();
        if (bid_it->first < equilibrium_price_ticks || ask_it->first > equilibrium_price_ticks) {
            break;
        }
        OrderId buy_id = bid_it->second.front();
        OrderId sell_id = ask_it->second.front();
        Quantity qty = std::min(book.find_order(buy_id)->remaining_quantity,
                                book.find_order(sell_id)->remaining_quantity);
        emit_trade(buy_id, sell_id, qty, MatchStage::LIMIT_LIMIT);
    }

    return res;
}

}  // namespace auctionlab
