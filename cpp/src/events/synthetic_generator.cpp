#include "auctionlab/events/synthetic_generator.hpp"
#include <algorithm>
#include <cmath>
#include <random>

namespace auctionlab {

std::vector<EventEnvelope> SyntheticGenerator::generate(const SimulationConfig& cfg,
                                                      const Instrument& instrument,
                                                      TimestampNs phase1_start_ns,
                                                      TimestampNs phase2_start_ns,
                                                      TimestampNs closure_ns) {
    std::vector<EventEnvelope> events;
    const size_t total = cfg.data_generator.order_count;
    events.reserve(total);

    std::mt19937_64 rng(cfg.seed ^ 0x9e3779b97f4a7c15ULL);
    std::uniform_real_distribution<double> u01(0.0, 1.0);
    std::normal_distribution<double> price_norm(0.0, 15.0);
    std::uniform_int_distribution<ParticipantId> part_dist(1, 200);
    std::uniform_int_distribution<Quantity> lot_mult_dist(1, 20);

    const TimestampNs span = std::max<TimestampNs>(1, closure_ns - phase1_start_ns - 1000);
    std::vector<OrderId> active_limit_ids;
    OrderId next_order_id = 1;
    EventId next_event_id = 1;

    for (size_t i = 0; i < total; ++i) {
        TimestampNs ts = phase1_start_ns +
                         static_cast<TimestampNs>((static_cast<double>(i) / static_cast<double>(std::max<size_t>(1, total))) * static_cast<double>(span));
        bool in_phase1 = (ts < phase2_start_ns);

        double action_r = u01(rng);
        if (!active_limit_ids.empty() && action_r < cfg.data_generator.cancellation_ratio) {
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

        if (!active_limit_ids.empty() &&
            action_r < cfg.data_generator.cancellation_ratio + cfg.data_generator.modification_ratio) {
            std::uniform_int_distribution<size_t> idx_dist(0, active_limit_ids.size() - 1);
            OrderId target_id = active_limit_ids[idx_dist(rng)];
            Quantity new_qty = lot_mult_dist(rng) * instrument.lot_size;
            PriceTicks offset = static_cast<PriceTicks>(std::llround(price_norm(rng)));
            PriceTicks new_px = std::clamp(
                instrument.previous_close_ticks + offset * instrument.tick_size_ticks,
                instrument.lower_price_band_ticks,
                instrument.upper_price_band_ticks);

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
        Side side = (u01(rng) < cfg.data_generator.buy_order_ratio) ? Side::BUY : Side::SELL;
        Quantity qty = lot_mult_dist(rng) * instrument.lot_size;
        PriceTicks px = 0;
        if (!is_market) {
            PriceTicks offset = static_cast<PriceTicks>(std::llround(price_norm(rng)));
            px = std::clamp(
                instrument.previous_close_ticks + offset * instrument.tick_size_ticks,
                instrument.lower_price_band_ticks,
                instrument.upper_price_band_ticks);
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
