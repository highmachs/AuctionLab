#pragma once

#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <unordered_map>
#include <vector>
#include "auctionlab/core/enums.hpp"
#include "auctionlab/core/error_codes.hpp"
#include "auctionlab/core/types.hpp"
#include "auctionlab/orders/order.hpp"

namespace auctionlab {

struct PriceLevelSummary {
    PriceTicks price_ticks{0};
    Quantity total_quantity{0};
    size_t order_count{0};
};

struct BookSnapshot {
    Quantity market_buy_qty{0};
    Quantity market_sell_qty{0};
    size_t market_buy_count{0};
    size_t market_sell_count{0};
    std::vector<PriceLevelSummary> bids;
    std::vector<PriceLevelSummary> asks;
};

class OrderBook {
public:
    explicit OrderBook(InstrumentId instrument_id) : instrument_id_(instrument_id) {}

    InstrumentId instrument_id() const noexcept { return instrument_id_; }

    ErrorCode insert_order(Order order);
    ErrorCode cancel_order(OrderId order_id);
    ErrorCode modify_order(OrderId order_id,
                           Quantity new_remaining_qty,
                           std::optional<PriceTicks> new_limit_price,
                           SequenceNumber new_sequence,
                           TimestampNs new_timestamp_ns,
                           bool qty_reduction_retains_priority = true);

    // Locks all active market orders (at Phase 2 transition)
    size_t lock_market_orders();

    // Applies a fill of `fill_qty` to `order_id`
    ErrorCode fill_order(OrderId order_id, Quantity fill_qty);

    const Order* find_order(OrderId order_id) const noexcept;
    Order* find_order_mut(OrderId order_id) noexcept;

    std::optional<PriceTicks> best_bid() const noexcept;
    std::optional<PriceTicks> best_ask() const noexcept;

    Quantity total_market_buy_qty() const noexcept;
    Quantity total_market_sell_qty() const noexcept;
    Quantity total_limit_buy_qty() const noexcept;
    Quantity total_limit_sell_qty() const noexcept;

    const std::deque<OrderId>& market_buys() const noexcept { return market_buys_; }
    const std::deque<OrderId>& market_sells() const noexcept { return market_sells_; }
    const std::map<PriceTicks, std::deque<OrderId>, std::greater<PriceTicks>>& bids() const noexcept { return bids_; }
    const std::map<PriceTicks, std::deque<OrderId>, std::less<PriceTicks>>& asks() const noexcept { return asks_; }
    const std::unordered_map<OrderId, Order>& all_orders() const noexcept { return orders_; }

    BookSnapshot snapshot(size_t max_levels = 10) const;

private:
    void remove_from_queue(const Order& ord);
    void add_to_queue(const Order& ord);

    InstrumentId instrument_id_;
    std::unordered_map<OrderId, Order> orders_;
    std::deque<OrderId> market_buys_;
    std::deque<OrderId> market_sells_;
    std::map<PriceTicks, std::deque<OrderId>, std::greater<PriceTicks>> bids_;
    std::map<PriceTicks, std::deque<OrderId>, std::less<PriceTicks>> asks_;
};

}  // namespace auctionlab
