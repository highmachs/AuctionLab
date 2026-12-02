#include "auctionlab/events/synthetic_generator.hpp"
#include <algorithm>
#include <cmath>
#include <random>
#include <string>

namespace auctionlab {

std::vector<EventEnvelope> SyntheticGenerator::generate(const SimulationConfig& cfg,
                                                      const Instrument& instrument,
                                                      TimestampNs phase1_start_ns,
                                                      TimestampNs phase2_start_ns,
                                                      TimestampNs closure_ns) {
    std::vector<EventEnvelope> events;
    const size_t total = cfg.data_generator.order_count;
    events.reserve(total);

    const std::string& regime = cfg.data_generator.regime.empty()
                                    ? cfg.data_generator.price_distribution
                                    : cfg.data_generator.regime;

    std::mt19937_64 rng(cfg.seed ^ 0x9e3779b97f4a7c15ULL);
    std::uniform_real_distribution<double> u01(0.0, 1.0);
    std::uniform_int_distribution<ParticipantId> part_dist(1, 200);
    std::uniform_int_distribution<Quantity> lot_mult_dist(1, 20);

    const double base_std = std::max(1.0, cfg.data_generator.price_std_ticks);
    const double eff_std = (regime == "volatility_regime") ? (base_std * 3.0) : base_std;
    std::normal_distribution<double> price_norm(0.0, eff_std);
    std::student_t_distribution<double> fat_tail(3.0);

    const PriceTicks min_tick_offset =
        (instrument.lower_price_band_ticks - instrument.previous_close_ticks) /
        std::max<PriceTicks>(1, instrument.tick_size_ticks);
    const PriceTicks max_tick_offset =
        (instrument.upper_price_band_ticks - instrument.previous_close_ticks) /
        std::max<PriceTicks>(1, instrument.tick_size_ticks);
    std::uniform_int_distribution<PriceTicks> uniform_offset_dist(min_tick_offset, max_tick_offset);

    double eff_cancel_ratio = cfg.data_generator.cancellation_ratio;
    double eff_modify_ratio = cfg.data_generator.modification_ratio;
    if (regime == "cancellation_heavy") {
        eff_cancel_ratio = std::max(eff_cancel_ratio, 0.35);
        eff_modify_ratio = std::max(eff_modify_ratio, 0.20);
        if (eff_cancel_ratio + eff_modify_ratio > 0.75) {
            eff_modify_ratio = 0.75 - eff_cancel_ratio;
        }
    }

    double eff_buy_ratio = cfg.data_generator.buy_order_ratio;
    if (regime == "directional_imbalance") {
        double bias = cfg.data_generator.imbalance_bias;
        if (std::abs(bias) < 1e-9) {
            bias = (cfg.seed % 2 == 0) ? 0.22 : -0.22;
        }
        eff_buy_ratio = std::clamp(eff_buy_ratio + bias, 0.15, 0.85);
    }

    const TimestampNs span = std::max<TimestampNs>(1, closure_ns - phase1_start_ns - 1000);
    std::vector<OrderId> active_limit_ids;
    OrderId next_order_id = 1;
    EventId next_event_id = 1;

    // Clustered-flow state (Hawkes-like bursty arrivals & correlated direction)
    size_t cluster_remaining = 0;
    Side cluster_side = Side::BUY;
    PriceTicks cluster_anchor_offset = 0;
    TimestampNs prev_ts = phase1_start_ns;

    auto sample_limit_price = [&](Side side) -> PriceTicks {
        PriceTicks offset = 0;
        if (regime == "uniform") {
            offset = uniform_offset_dist(rng);
        } else if (regime == "volatility_regime") {
            if (u01(rng) < 0.20) {
                offset = static_cast<PriceTicks>(std::llround(fat_tail(rng) * eff_std));
            } else {
                offset = static_cast<PriceTicks>(std::llround(price_norm(rng)));
            }
        } else if (regime == "directional_imbalance") {
            double shift = (eff_buy_ratio >= 0.5) ? (0.6 * base_std) : (-0.6 * base_std);
            if (side == Side::BUY) {
                offset = static_cast<PriceTicks>(std::llround(price_norm(rng) + shift));
            } else {
                offset = static_cast<PriceTicks>(std::llround(price_norm(rng) + 0.2 * shift));
            }
        } else if (regime == "clustered_flow" && cluster_remaining > 0) {
            std::normal_distribution<double> tight(static_cast<double>(cluster_anchor_offset), 3.0);
            offset = static_cast<PriceTicks>(std::llround(tight(rng)));
        } else {
            offset = static_cast<PriceTicks>(std::llround(price_norm(rng)));
        }

        PriceTicks raw = instrument.previous_close_ticks + offset * instrument.tick_size_ticks;
        PriceTicks clamped = std::clamp(raw, instrument.lower_price_band_ticks, instrument.upper_price_band_ticks);
        // Ensure tick alignment
        PriceTicks rem = clamped % instrument.tick_size_ticks;
        if (rem != 0) clamped -= rem;
        return std::clamp(clamped, instrument.lower_price_band_ticks, instrument.upper_price_band_ticks);
    };

    for (size_t i = 0; i < total; ++i) {
        TimestampNs ts = phase1_start_ns +
                         static_cast<TimestampNs>(
                             (static_cast<double>(i) / static_cast<double>(std::max<size_t>(1, total))) *
                             static_cast<double>(span));

        if (regime == "clustered_flow") {
            if (cluster_remaining == 0 && u01(rng) < cfg.data_generator.cluster_burst_prob * 0.15) {
                cluster_remaining = 8 + static_cast<size_t>(u01(rng) * 16.0);
                cluster_side = (u01(rng) < eff_buy_ratio) ? Side::BUY : Side::SELL;
                cluster_anchor_offset = static_cast<PriceTicks>(std::llround(price_norm(rng)));
            }
            if (cluster_remaining > 0) {
                // Compress inter-arrival spacing during burst while staying monotonic
                ts = std::max(prev_ts, std::min(phase1_start_ns + span, prev_ts + 500000LL));
                --cluster_remaining;
            }
        }
        ts = std::max(ts, prev_ts);
        prev_ts = ts;

        const bool in_phase1 = (ts < phase2_start_ns);
        const double action_r = u01(rng);

        if (!active_limit_ids.empty() && action_r < eff_cancel_ratio) {
            std::uniform_int_distribution<size_t> idx_dist(0, active_limit_ids.size() - 1);
            size_t idx = idx_dist(rng);
            OrderId target_id = active_limit_ids[idx];
            active_limit_ids[idx] = active_limit_ids.back();
            active_limit_ids.pop_back();

            EventEnvelope ev;
            ev.event_id = next_event_id++;
            ev.timestamp_ns = ts;
            ev.sequence = static_cast<SequenceNumber>(i + 1);
            ev.type = EventType::ORDER_CANCEL;
            ev.instrument_id = instrument.id;
            ev.source = "SYNTHETIC";
            ev.payload = {{"order_id", target_id}};
            events.push_back(std::move(ev));
            continue;
        }

        if (!active_limit_ids.empty() && action_r < eff_cancel_ratio + eff_modify_ratio) {
            std::uniform_int_distribution<size_t> idx_dist(0, active_limit_ids.size() - 1);
            OrderId target_id = active_limit_ids[idx_dist(rng)];
            Quantity new_qty = lot_mult_dist(rng) * instrument.lot_size;
            Side mod_side = (u01(rng) < eff_buy_ratio) ? Side::BUY : Side::SELL;
            PriceTicks new_px = sample_limit_price(mod_side);

            EventEnvelope ev;
            ev.event_id = next_event_id++;
            ev.timestamp_ns = ts;
            ev.sequence = static_cast<SequenceNumber>(i + 1);
            ev.type = EventType::ORDER_MODIFY;
            ev.instrument_id = instrument.id;
            ev.source = "SYNTHETIC";
            ev.payload = {
                {"order_id", target_id},
                {"new_quantity", new_qty},
                {"new_limit_price_ticks", new_px}
            };
            events.push_back(std::move(ev));
            continue;
        }

        // ORDER_SUBMIT
        bool is_market = in_phase1 && (u01(rng) < cfg.data_generator.market_order_ratio);
        Side side = (regime == "clustered_flow" && cluster_remaining > 0 && u01(rng) < 0.75)
                        ? cluster_side
                        : ((u01(rng) < eff_buy_ratio) ? Side::BUY : Side::SELL);
        Quantity qty = lot_mult_dist(rng) * instrument.lot_size;
        if (regime == "clustered_flow" && cluster_remaining > 0) {
            qty *= 2;
        }
        PriceTicks px = 0;
        if (!is_market) {
            px = sample_limit_price(side);
            active_limit_ids.push_back(next_order_id);
        }

        EventEnvelope ev;
        ev.event_id = next_event_id++;
        ev.timestamp_ns = ts;
        ev.sequence = static_cast<SequenceNumber>(i + 1);
        ev.type = EventType::ORDER_SUBMIT;
        ev.instrument_id = instrument.id;
        ev.source = "SYNTHETIC";
        ev.payload = {
            {"order_id", next_order_id++},
            {"participant_id", part_dist(rng)},
            {"side", to_string(side)},
            {"order_type", to_string(is_market ? OrderType::MARKET : OrderType::LIMIT)},
            {"limit_price_ticks", px},
            {"quantity", qty}
        };
        events.push_back(std::move(ev));
    }

    return events;
}

}  // namespace auctionlab
