#include "auctionlab/book/order_book.hpp"
#include <algorithm>

namespace auctionlab {

ErrorCode OrderBook::insert_order(Order order) {
    if (orders_.find(order.order_id) != orders_.end()) {
        return ErrorCode::DUPLICATE_ORDER_ID;
    }
    if (order.instrument_id != instrument_id_) {
        return ErrorCode::INVALID_INSTRUMENT;
    }
    if (order.original_quantity <= 0 || order.remaining_quantity <= 0 ||
        order.remaining_quantity > order.original_quantity) {
        return ErrorCode::INVALID_QUANTITY;
    }
    if (order.type == OrderType::LIMIT && order.limit_price_ticks <= 0) {
        return ErrorCode::INVALID_PRICE;
    }

    order.state = OrderState::ACTIVE;
    OrderId id = order.order_id;
    orders_.emplace(id, std::move(order));
    add_to_queue(orders_.at(id));
    return ErrorCode::OK;
}

ErrorCode OrderBook::cancel_order(OrderId order_id) {
    auto it = orders_.find(order_id);
    if (it == orders_.end()) {
        return ErrorCode::ORDER_NOT_FOUND;
    }
    Order& ord = it->second;
    if (ord.state == OrderState::FILLED) return ErrorCode::ORDER_ALREADY_FILLED;
    if (ord.state == OrderState::CANCELLED) return ErrorCode::ORDER_ALREADY_CANCELLED;
    if (ord.state == OrderState::LOCKED || ord.locked) return ErrorCode::MARKET_ORDER_LOCKED;
    if (!ord.is_active_for_matching()) return ErrorCode::CANCELLATION_NOT_ALLOWED;

    remove_from_queue(ord);
    ord.remaining_quantity = 0;
    return ord.transition_to(OrderState::CANCELLED);
}

ErrorCode OrderBook::modify_order(OrderId order_id,
                                  Quantity new_remaining_qty,
                                  std::optional<PriceTicks> new_limit_price,
                                  SequenceNumber new_sequence,
                                  TimestampNs new_timestamp_ns,
                                  bool qty_reduction_retains_priority) {
    auto it = orders_.find(order_id);
    if (it == orders_.end()) {
        return ErrorCode::ORDER_NOT_FOUND;
    }
    Order& ord = it->second;
    if (ord.state == OrderState::FILLED) return ErrorCode::ORDER_ALREADY_FILLED;
    if (ord.state == OrderState::CANCELLED) return ErrorCode::ORDER_ALREADY_CANCELLED;
    if (ord.state == OrderState::LOCKED || ord.locked) return ErrorCode::MARKET_ORDER_LOCKED;
    if (!ord.is_active_for_matching()) return ErrorCode::MODIFICATION_NOT_ALLOWED;
    if (new_remaining_qty <= 0) return ErrorCode::INVALID_QUANTITY;

    bool price_changed = new_limit_price.has_value() && (*new_limit_price != ord.limit_price_ticks);
    bool qty_increased = new_remaining_qty > ord.remaining_quantity;

    if (!price_changed && !qty_increased && qty_reduction_retains_priority) {
        ord.remaining_quantity = new_remaining_qty;
        return ErrorCode::OK;
    }

    // Lose priority: remove from old queue, update, re-insert at back
    remove_from_queue(ord);
    if (new_limit_price.has_value()) {
        if (ord.type == OrderType::LIMIT && *new_limit_price <= 0) {
            add_to_queue(ord);
            return ErrorCode::INVALID_PRICE;
        }
        ord.limit_price_ticks = *new_limit_price;
    }
    ord.remaining_quantity = new_remaining_qty;
    if (new_remaining_qty > ord.original_quantity) {
        ord.original_quantity = new_remaining_qty;
    }
    ord.arrival_sequence = new_sequence;
    ord.timestamp_ns = new_timestamp_ns;
    add_to_queue(ord);
    return ErrorCode::OK;
}

size_t OrderBook::lock_market_orders() {
    size_t locked_count = 0;
    for (OrderId id : market_buys_) {
        auto& ord = orders_.at(id);
        if (ord.state == OrderState::ACTIVE) {
            ord.transition_to(OrderState::LOCKED);
            ++locked_count;
        }
    }
    for (OrderId id : market_sells_) {
        auto& ord = orders_.at(id);
        if (ord.state == OrderState::ACTIVE) {
            ord.transition_to(OrderState::LOCKED);
            ++locked_count;
        }
    }
    return locked_count;
}

ErrorCode OrderBook::fill_order(OrderId order_id, Quantity fill_qty) {
    auto it = orders_.find(order_id);
    if (it == orders_.end()) return ErrorCode::ORDER_NOT_FOUND;
    Order& ord = it->second;
    if (fill_qty <= 0 || fill_qty > ord.remaining_quantity) {
        return ErrorCode::INVALID_QUANTITY;
    }
    ord.remaining_quantity -= fill_qty;
    if (ord.remaining_quantity == 0) {
        remove_from_queue(ord);
        return ord.transition_to(OrderState::FILLED);
    } else if (ord.state == OrderState::ACTIVE || ord.state == OrderState::LOCKED) {
        return ord.transition_to(OrderState::PARTIALLY_FILLED);
    }
    return ErrorCode::OK;
}

const Order* OrderBook::find_order(OrderId order_id) const noexcept {
    auto it = orders_.find(order_id);
    return it == orders_.end() ? nullptr : &it->second;
}

Order* OrderBook::find_order_mut(OrderId order_id) noexcept {
    auto it = orders_.find(order_id);
    return it == orders_.end() ? nullptr : &it->second;
}

std::optional<PriceTicks> OrderBook::best_bid() const noexcept {
    if (bids_.empty()) return std::nullopt;
    return bids_.begin()->first;
}

std::optional<PriceTicks> OrderBook::best_ask() const noexcept {
    if (asks_.empty()) return std::nullopt;
    return asks_.begin()->first;
}

Quantity OrderBook::total_market_buy_qty() const noexcept {
    Quantity total = 0;
    for (OrderId id : market_buys_) total += orders_.at(id).remaining_quantity;
    return total;
}

Quantity OrderBook::total_market_sell_qty() const noexcept {
    Quantity total = 0;
    for (OrderId id : market_sells_) total += orders_.at(id).remaining_quantity;
    return total;
}

Quantity OrderBook::total_limit_buy_qty() const noexcept {
    Quantity total = 0;
    for (const auto& [px, q] : bids_) {
        for (OrderId id : q) total += orders_.at(id).remaining_quantity;
    }
    return total;
}

Quantity OrderBook::total_limit_sell_qty() const noexcept {
    Quantity total = 0;
    for (const auto& [px, q] : asks_) {
        for (OrderId id : q) total += orders_.at(id).remaining_quantity;
    }
    return total;
}

BookSnapshot OrderBook::snapshot(size_t max_levels) const {
    BookSnapshot snap;
    snap.market_buy_qty = total_market_buy_qty();
    snap.market_sell_qty = total_market_sell_qty();
    snap.market_buy_count = market_buys_.size();
    snap.market_sell_count = market_sells_.size();

    size_t count = 0;
    for (const auto& [px, q] : bids_) {
        if (count++ >= max_levels) break;
        Quantity qty = 0;
        for (OrderId id : q) qty += orders_.at(id).remaining_quantity;
        snap.bids.push_back({px, qty, q.size()});
    }
    count = 0;
    for (const auto& [px, q] : asks_) {
        if (count++ >= max_levels) break;
        Quantity qty = 0;
        for (OrderId id : q) qty += orders_.at(id).remaining_quantity;
        snap.asks.push_back({px, qty, q.size()});
    }
    return snap;
}

void OrderBook::remove_from_queue(const Order& ord) {
    auto erase_id = [](std::deque<OrderId>& q, OrderId id) {
        auto it = std::find(q.begin(), q.end(), id);
        if (it != q.end()) q.erase(it);
    };
    if (ord.type == OrderType::MARKET) {
        if (ord.side == Side::BUY) erase_id(market_buys_, ord.order_id);
        else erase_id(market_sells_, ord.order_id);
    } else {
        if (ord.side == Side::BUY) {
            auto map_it = bids_.find(ord.limit_price_ticks);
            if (map_it != bids_.end()) {
                erase_id(map_it->second, ord.order_id);
                if (map_it->second.empty()) bids_.erase(map_it);
            }
        } else {
            auto map_it = asks_.find(ord.limit_price_ticks);
            if (map_it != asks_.end()) {
                erase_id(map_it->second, ord.order_id);
                if (map_it->second.empty()) asks_.erase(map_it);
            }
        }
    }
}

void OrderBook::add_to_queue(const Order& ord) {
    if (ord.type == OrderType::MARKET) {
        if (ord.side == Side::BUY) market_buys_.push_back(ord.order_id);
        else market_sells_.push_back(ord.order_id);
    } else {
        if (ord.side == Side::BUY) bids_[ord.limit_price_ticks].push_back(ord.order_id);
        else asks_[ord.limit_price_ticks].push_back(ord.order_id);
    }
}

}  // namespace auctionlab
