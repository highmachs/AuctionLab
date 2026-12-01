#pragma once

#include <nlohmann/json.hpp>
#include "auctionlab/core/enums.hpp"
#include "auctionlab/core/types.hpp"

namespace auctionlab {

struct Trade {
    uint64_t trade_id{0};
    InstrumentId instrument_id{0};
    OrderId buy_order_id{0};
    OrderId sell_order_id{0};
    ParticipantId buyer_id{0};
    ParticipantId seller_id{0};
    PriceTicks execution_price_ticks{0};
    Quantity quantity{0};
    TimestampNs execution_timestamp_ns{0};
    MatchStage stage{MatchStage::LIMIT_LIMIT};

    nlohmann::json to_json() const {
        return nlohmann::json{
            {"trade_id", trade_id},
            {"instrument_id", instrument_id},
            {"buy_order_id", buy_order_id},
            {"sell_order_id", sell_order_id},
            {"buyer_id", buyer_id},
            {"seller_id", seller_id},
            {"execution_price_ticks", execution_price_ticks},
            {"quantity", quantity},
            {"execution_timestamp_ns", execution_timestamp_ns},
            {"stage", static_cast<int>(stage)}
        };
    }
};

}  // namespace auctionlab
