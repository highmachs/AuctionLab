#pragma once

#include <nlohmann/json.hpp>
#include <vector>
#include "auctionlab/book/order_book.hpp"
#include "auctionlab/core/types.hpp"
#include "auctionlab/orders/order.hpp"

namespace auctionlab {

struct TransferredOrder {
    OrderId order_id{0};
    ParticipantId participant_id{0};
    InstrumentId instrument_id{0};
    Side side{Side::BUY};
    PriceTicks limit_price_ticks{0};
    Quantity remaining_quantity{0};
    TimestampNs original_timestamp_ns{0};
    SequenceNumber original_sequence{0};
    bool converted_from_market{false};

    nlohmann::json to_json() const {
        return nlohmann::json{
            {"order_id", order_id},
            {"participant_id", participant_id},
            {"instrument_id", instrument_id},
            {"side", to_string(side)},
            {"limit_price_ticks", limit_price_ticks},
            {"remaining_quantity", remaining_quantity},
            {"original_timestamp_ns", original_timestamp_ns},
            {"original_sequence", original_sequence},
            {"converted_from_market", converted_from_market}
        };
    }
};

struct TransferResult {
    std::vector<TransferredOrder> orders;
    Quantity transferred_buy_qty{0};
    Quantity transferred_sell_qty{0};
    size_t transferred_count{0};
    size_t market_conversion_count{0};
};

class TransferEngine {
public:
    static TransferResult transfer_unmatched(OrderBook& book,
                                             PriceTicks fallback_or_eq_price_ticks);
};

}  // namespace auctionlab
