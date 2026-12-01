#include "auctionlab/price_discovery/equilibrium.hpp"
#include <algorithm>
#include <cmath>
#include <set>

namespace auctionlab {

EquilibriumResult EquilibriumCalculator::discover(const OrderBook& book, const Instrument& instrument) {
    EquilibriumResult res;

    const Quantity mkt_buy = book.total_market_buy_qty();
    const Quantity mkt_sell = book.total_market_sell_qty();

    // Collect unique eligible limit prices (tick-aligned & within price bands)
    std::set<PriceTicks> candidate_set;
    for (const auto& [px, q] : book.bids()) {
        if (!q.empty() && instrument.is_tick_aligned(px) && instrument.is_within_price_band(px)) {
            candidate_set.insert(px);
        }
    }
    for (const auto& [px, q] : book.asks()) {
        if (!q.empty() && instrument.is_tick_aligned(px) && instrument.is_within_price_band(px)) {
            candidate_set.insert(px);
        }
    }

    if (candidate_set.empty()) {
        if (mkt_buy > 0 && mkt_sell > 0) {
            // Market orders on both sides with no limit orders: use previous close as reference
            res.price_discovered = true;
            res.price_ticks = instrument.previous_close_ticks;
            res.demand = mkt_buy;
            res.supply = mkt_sell;
            res.executable_quantity = std::min(mkt_buy, mkt_sell);
            res.signed_imbalance = mkt_buy - mkt_sell;
            res.abs_imbalance = std::abs(res.signed_imbalance);
            res.unmatched_buy = mkt_buy - res.executable_quantity;
            res.unmatched_sell = mkt_sell - res.executable_quantity;
            res.selection_reason = "MARKET_ONLY_BOTH_SIDES_PREVIOUS_CLOSE";
        } else {
            res.price_discovered = false;
            res.selection_reason = "NO_CANDIDATE_PRICES";
        }
        return res;
    }

    std::vector<PriceTicks> prices(candidate_set.begin(), candidate_set.end());
    const size_t n = prices.size();
    res.candidates.resize(n);

    // Precompute bid qty at each candidate price & ask qty at each candidate price
    // bids_ is descending, asks_ is ascending
    std::vector<Quantity> bid_at(n, 0);
    std::vector<Quantity> ask_at(n, 0);

    for (size_t i = 0; i < n; ++i) {
        PriceTicks p = prices[i];
        auto bit = book.bids().find(p);
        if (bit != book.bids().end()) {
            for (OrderId id : bit->second) {
                bid_at[i] += book.find_order(id)->remaining_quantity;
            }
        }
        auto ait = book.asks().find(p);
        if (ait != book.asks().end()) {
            for (OrderId id : ait->second) {
                ask_at[i] += book.find_order(id)->remaining_quantity;
            }
        }
    }

    // Cumulative demand from highest price down: D(P) = mkt_buy + sum_{p >= P} bid_at(p)
    Quantity cum_bid = 0;
    for (size_t i = n; i-- > 0;) {
        cum_bid += bid_at[i];
        res.candidates[i].price_ticks = prices[i];
        res.candidates[i].demand = mkt_buy + cum_bid;
    }

    // Cumulative supply from lowest price up: S(P) = mkt_sell + sum_{p <= P} ask_at(p)
    Quantity cum_ask = 0;
    Quantity max_vol = 0;
    for (size_t i = 0; i < n; ++i) {
        cum_ask += ask_at[i];
        auto& c = res.candidates[i];
        c.supply = mkt_sell + cum_ask;
        c.executable_volume = std::min(c.demand, c.supply);
        c.signed_imbalance = c.demand - c.supply;
        c.abs_imbalance = std::abs(c.signed_imbalance);
        c.distance_to_reference = std::abs(c.price_ticks - instrument.previous_close_ticks);
        if (c.executable_volume > max_vol) {
            max_vol = c.executable_volume;
        }
    }

    if (max_vol == 0) {
        res.price_discovered = false;
        res.selection_reason = "NO_EXECUTABLE_VOLUME";
        return res;
    }

    // Filter 1: max executable volume -> find min abs imbalance
    Quantity min_imb = std::numeric_limits<Quantity>::max();
    for (auto& c : res.candidates) {
        if (c.executable_volume == max_vol) {
            c.is_max_volume = true;
            if (c.abs_imbalance < min_imb) {
                min_imb = c.abs_imbalance;
            }
        }
    }

    // Filter 2: min abs imbalance -> find min distance to reference
    PriceTicks min_dist = std::numeric_limits<PriceTicks>::max();
    for (auto& c : res.candidates) {
        if (c.is_max_volume && c.abs_imbalance == min_imb) {
            c.is_min_imbalance = true;
            if (c.distance_to_reference < min_dist) {
                min_dist = c.distance_to_reference;
            }
        }
    }

    // Filter 3: closest to reference (if still tied, select first/lowest price deterministically)
    size_t selected_idx = 0;
    size_t tie_count = 0;
    for (size_t i = 0; i < n; ++i) {
        auto& c = res.candidates[i];
        if (c.is_min_imbalance && c.distance_to_reference == min_dist) {
            c.is_closest_to_ref = true;
            if (tie_count == 0) {
                selected_idx = i;
            }
            ++tie_count;
        }
    }

    auto& sel = res.candidates[selected_idx];
    sel.selected = true;

    res.price_discovered = true;
    res.price_ticks = sel.price_ticks;
    res.executable_quantity = sel.executable_volume;
    res.demand = sel.demand;
    res.supply = sel.supply;
    res.signed_imbalance = sel.signed_imbalance;
    res.abs_imbalance = sel.abs_imbalance;
    res.unmatched_buy = sel.demand - sel.executable_volume;
    res.unmatched_sell = sel.supply - sel.executable_volume;

    if (tie_count > 1) {
        res.selection_reason = "TIE_BREAK_CLOSEST_TO_REF_LOWER_PRICE";
    } else {
        res.selection_reason = "MAX_VOLUME_MIN_IMBALANCE_CLOSEST_TO_REF";
    }

    return res;
}

}  // namespace auctionlab
