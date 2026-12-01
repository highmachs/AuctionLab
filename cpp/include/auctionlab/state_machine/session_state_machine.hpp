#pragma once

#include <cstdint>
#include <optional>
#include <random>
#include <string>
#include "auctionlab/core/config.hpp"
#include "auctionlab/core/enums.hpp"
#include "auctionlab/core/error_codes.hpp"
#include "auctionlab/core/types.hpp"

namespace auctionlab {

class SessionStateMachine {
public:
    SessionStateMachine(const RulesetConfig& ruleset,
                        const RandomClosureConfig& closure_cfg,
                        uint64_t seed);

    SessionPhase current_phase() const noexcept { return phase_; }
    TimestampNs random_closure_ns() const noexcept { return random_closure_ns_; }
    TimestampNs phase_1_start_ns() const noexcept { return phase_1_start_ns_; }
    TimestampNs phase_2_start_ns() const noexcept { return phase_2_start_ns_; }
    TimestampNs matching_end_ns() const noexcept { return matching_end_ns_; }
    TimestampNs buffer_end_ns() const noexcept { return buffer_end_ns_; }

    ErrorCode transition_to(SessionPhase next) noexcept;
    SessionPhase expected_phase_for_time(TimestampNs ts_ns) const noexcept;

    ErrorCode validate_order_submit(OrderType type) const noexcept;
    ErrorCode validate_order_modify(OrderType type, bool is_locked) const noexcept;
    ErrorCode validate_order_cancel(OrderType type, bool is_locked) const noexcept;

    static TimestampNs parse_hhmmss_to_ns(const std::string& hhmmss);

private:
    RulesetConfig ruleset_;
    SessionPhase phase_{SessionPhase::PRE_OPEN_START};
    TimestampNs phase_1_start_ns_{0};
    TimestampNs phase_2_start_ns_{0};
    TimestampNs random_closure_ns_{0};
    TimestampNs matching_end_ns_{0};
    TimestampNs buffer_end_ns_{0};
};

}  // namespace auctionlab
