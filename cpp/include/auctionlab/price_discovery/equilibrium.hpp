#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <vector>
#include "auctionlab/book/order_book.hpp"
#include "auctionlab/core/types.hpp"
#include "auctionlab/instruments/instrument.hpp"

namespace auctionlab {

struct CandidatePriceRecord {
    PriceTicks price_ticks{0};
    Quantity demand{0};
    Quantity supply{0};
    Quantity executable_volume{0};
    Quantity signed_imbalance{0};
    Quantity abs_imbalance{0};
    PriceTicks distance_to_reference{0};
    bool is_max_volume{false};
    bool is_min_imbalance{false};
    bool is_closest_to_ref{false};
    bool selected{false};
};

struct EquilibriumResult {
    bool price_discovered{false};
    PriceTicks price_ticks{0};
    Quantity executable_quantity{0};
    Quantity demand{0};
    Quantity supply{0};
    Quantity unmatched_buy{0};
    Quantity unmatched_sell{0};
    Quantity signed_imbalance{0};
    Quantity abs_imbalance{0};
    std::string selection_reason;
    std::vector<CandidatePriceRecord> candidates;

    nlohmann::json to_json() const {
        return nlohmann::json{
            {"price_discovered", price_discovered},
            {"price_ticks", price_ticks},
            {"executable_quantity", executable_quantity},
            {"demand", demand},
            {"supply", supply},
            {"unmatched_buy", unmatched_buy},
            {"unmatched_sell", unmatched_sell},
            {"signed_imbalance", signed_imbalance},
            {"abs_imbalance", abs_imbalance},
            {"selection_reason", selection_reason}
        };
    }
};

class EquilibriumCalculator {
public:
    static EquilibriumResult discover(const OrderBook& book, const Instrument& instrument);
};

}  // namespace auctionlab
