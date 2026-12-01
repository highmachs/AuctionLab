#pragma once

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
};

}  // namespace auctionlab
