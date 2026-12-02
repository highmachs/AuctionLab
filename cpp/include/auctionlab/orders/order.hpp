#pragma once

#include <nlohmann/json.hpp>
#include <stdexcept>
#include "auctionlab/core/enums.hpp"
#include "auctionlab/core/error_codes.hpp"
#include "auctionlab/core/types.hpp"

namespace auctionlab {

struct Order {
    OrderId order_id{0};
    ParticipantId participant_id{0};
    InstrumentId instrument_id{0};
    SequenceNumber arrival_sequence{0};
    TimestampNs timestamp_ns{0};

    Side side{Side::BUY};
    OrderType type{OrderType::LIMIT};
    PriceTicks limit_price_ticks{0};  // 0 for MARKET orders
    Quantity original_quantity{0};
    Quantity remaining_quantity{0};

    OrderState state{OrderState::CREATED};
    TimestampNs original_timestamp_ns{0};
    SequenceNumber original_sequence{0};
    bool locked{false};
    bool converted_from_market{false};

    static constexpr bool can_transition(OrderState from, OrderState to) noexcept {
        if (from == to) return false;
        switch (from) {
            case OrderState::CREATED:
                return to == OrderState::VALIDATING || to == OrderState::REJECTED;
            case OrderState::VALIDATING:
                return to == OrderState::ACCEPTED || to == OrderState::REJECTED;
            case OrderState::ACCEPTED:
                return to == OrderState::ACTIVE || to == OrderState::REJECTED;
            case OrderState::ACTIVE:
                return to == OrderState::LOCKED ||
                       to == OrderState::PARTIALLY_FILLED ||
                       to == OrderState::FILLED ||
                       to == OrderState::CANCELLED ||
                       to == OrderState::TRANSFERRED;
            case OrderState::LOCKED:
                return to == OrderState::PARTIALLY_FILLED ||
                       to == OrderState::FILLED ||
                       to == OrderState::TRANSFERRED;
            case OrderState::PARTIALLY_FILLED:
                return to == OrderState::FILLED ||
                       to == OrderState::CANCELLED ||
                       to == OrderState::TRANSFERRED;
            case OrderState::FILLED:
            case OrderState::CANCELLED:
            case OrderState::REJECTED:
            case OrderState::TRANSFERRED:
                return false;
        }
        return false;
    }

    ErrorCode transition_to(OrderState next) noexcept {
        if (!can_transition(state, next)) {
            return ErrorCode::INVALID_STATE_TRANSITION;
        }
        state = next;
        if (next == OrderState::LOCKED) {
            locked = true;
        }
        return ErrorCode::OK;
    }

    bool is_active_for_matching() const noexcept {
        return (state == OrderState::ACTIVE ||
                state == OrderState::LOCKED ||
                state == OrderState::PARTIALLY_FILLED) &&
               remaining_quantity > 0;
    }

    bool is_terminal() const noexcept {
        return state == OrderState::FILLED ||
               state == OrderState::CANCELLED ||
               state == OrderState::REJECTED ||
               state == OrderState::TRANSFERRED;
    }

    nlohmann::json to_json() const {
        return nlohmann::json{
            {"order_id", order_id},
            {"participant_id", participant_id},
            {"instrument_id", instrument_id},
            {"arrival_sequence", arrival_sequence},
            {"timestamp_ns", timestamp_ns},
            {"side", std::string(to_string(side))},
            {"type", std::string(to_string(type))},
            {"limit_price_ticks", limit_price_ticks},
            {"original_quantity", original_quantity},
            {"remaining_quantity", remaining_quantity},
            {"state", std::string(to_string(state))},
            {"original_timestamp_ns", original_timestamp_ns},
            {"original_sequence", original_sequence},
            {"locked", locked},
            {"converted_from_market", converted_from_market}
        };
    }

    static Order from_json(const nlohmann::json& j) {
        Order o;
        o.order_id = j.at("order_id").get<OrderId>();
        o.participant_id = j.at("participant_id").get<ParticipantId>();
        o.instrument_id = j.at("instrument_id").get<InstrumentId>();
        o.arrival_sequence = j.at("arrival_sequence").get<SequenceNumber>();
        o.timestamp_ns = j.at("timestamp_ns").get<TimestampNs>();
        auto s = parse_side(j.at("side").get<std::string>());
        auto t = parse_order_type(j.at("type").get<std::string>());
        auto st = parse_order_state(j.at("state").get<std::string>());
        if (!s || !t || !st) {
            throw std::runtime_error("Invalid enum in Order::from_json");
        }
        o.side = *s;
        o.type = *t;
        o.state = *st;
        o.limit_price_ticks = j.at("limit_price_ticks").get<PriceTicks>();
        o.original_quantity = j.at("original_quantity").get<Quantity>();
        o.remaining_quantity = j.at("remaining_quantity").get<Quantity>();
        o.original_timestamp_ns = j.at("original_timestamp_ns").get<TimestampNs>();
        o.original_sequence = j.at("original_sequence").get<SequenceNumber>();
        o.locked = j.value("locked", false);
        o.converted_from_market = j.value("converted_from_market", false);
        return o;
    }
};

}  // namespace auctionlab
