#pragma once

#include <vector>
#include "auctionlab/book/order_book.hpp"
#include "auctionlab/core/types.hpp"
#include "auctionlab/trades/trade.hpp"

namespace auctionlab {

struct MatchResult {
    std::vector<Trade> trades;
    Quantity stage1_qty{0};
    Quantity stage2_qty{0};
    Quantity stage3_qty{0};
    Quantity total_traded_qty{0};
};

class ThreeStageMatcher {
public:
    static MatchResult match(OrderBook& book,
                             PriceTicks equilibrium_price_ticks,
                             TimestampNs execution_timestamp_ns,
                             uint64_t starting_trade_id = 1);
};

}  // namespace auctionlab
