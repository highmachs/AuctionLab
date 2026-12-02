#include "auctionlab/transfer/transfer_engine.hpp"
#include <algorithm>

namespace auctionlab {

TransferResult TransferEngine::transfer_unmatched(OrderBook& book,
                                                  PriceTicks fallback_or_eq_price_ticks) {
    TransferResult res;
    std::vector<OrderId> to_transfer;
    for (const auto& slot : book.order_pool().slots()) {
        if (slot.order.is_active_for_matching()) {
            to_transfer.push_back(slot.order.order_id);
        }
    }
    std::sort(to_transfer.begin(), to_transfer.end());

    for (OrderId id : to_transfer) {
        Order* ord = book.find_order_mut(id);
        if (!ord || !ord->is_active_for_matching()) continue;

        TransferredOrder t;
        t.order_id = ord->order_id;
        t.participant_id = ord->participant_id;
        t.instrument_id = ord->instrument_id;
        t.side = ord->side;
        t.remaining_quantity = ord->remaining_quantity;
        t.original_timestamp_ns = ord->original_timestamp_ns;
        t.original_sequence = ord->original_sequence;

        if (ord->type == OrderType::MARKET) {
            t.converted_from_market = true;
            t.limit_price_ticks = fallback_or_eq_price_ticks;
            ord->converted_from_market = true;
            ord->limit_price_ticks = fallback_or_eq_price_ticks;
            ++res.market_conversion_count;
        } else {
            t.converted_from_market = false;
            t.limit_price_ticks = ord->limit_price_ticks;
        }

        ord->transition_to(OrderState::TRANSFERRED);
        if (t.side == Side::BUY) res.transferred_buy_qty += t.remaining_quantity;
        else res.transferred_sell_qty += t.remaining_quantity;

        res.orders.push_back(t);
        ++res.transferred_count;
    }

    return res;
}

}  // namespace auctionlab
