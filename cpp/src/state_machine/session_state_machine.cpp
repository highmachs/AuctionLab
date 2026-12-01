#include "auctionlab/state_machine/session_state_machine.hpp"
#include <sstream>
#include <stdexcept>

namespace auctionlab {

TimestampNs SessionStateMachine::parse_hhmmss_to_ns(const std::string& hhmmss) {
    int h = 0, m = 0, s = 0;
    char c1 = 0, c2 = 0;
    std::istringstream iss(hhmmss);
    if (!(iss >> h >> c1 >> m >> c2 >> s) || c1 != ':' || c2 != ':' ||
        h < 0 || h > 23 || m < 0 || m > 59 || s < 0 || s > 59) {
        throw std::invalid_argument("Invalid HH:MM:SS time string: " + hhmmss);
    }
    return (static_cast<TimestampNs>(h) * 3600 +
            static_cast<TimestampNs>(m) * 60 +
            static_cast<TimestampNs>(s)) *
           1'000'000'000LL;
}

SessionStateMachine::SessionStateMachine(const RulesetConfig& ruleset,
                                         const RandomClosureConfig& closure_cfg,
                                         uint64_t seed)
    : ruleset_(ruleset) {
    phase_1_start_ns_ = parse_hhmmss_to_ns(ruleset.phase_1_start);
    phase_2_start_ns_ = parse_hhmmss_to_ns(ruleset.phase_2_start);
    matching_end_ns_ = parse_hhmmss_to_ns(ruleset.matching_end);
    buffer_end_ns_ = parse_hhmmss_to_ns(ruleset.buffer_end);

    if (closure_cfg.fixed_time.has_value()) {
        random_closure_ns_ = parse_hhmmss_to_ns(*closure_cfg.fixed_time);
    } else if (!closure_cfg.enabled) {
        random_closure_ns_ = parse_hhmmss_to_ns(closure_cfg.latest);
    } else {
        TimestampNs earliest = parse_hhmmss_to_ns(closure_cfg.earliest);
        TimestampNs latest = parse_hhmmss_to_ns(closure_cfg.latest);
        if (earliest >= latest) {
            random_closure_ns_ = earliest;
        } else {
            std::mt19937_64 rng(seed);
            std::uniform_int_distribution<TimestampNs> dist(earliest, latest);
            random_closure_ns_ = dist(rng);
        }
    }
}

ErrorCode SessionStateMachine::transition_to(SessionPhase next) noexcept {
    auto valid = false;
    switch (phase_) {
        case SessionPhase::PRE_OPEN_START:
            valid = (next == SessionPhase::PHASE_1_MARKET_AND_LIMIT);
            break;
        case SessionPhase::PHASE_1_MARKET_AND_LIMIT:
            valid = (next == SessionPhase::PHASE_2_LIMIT_ONLY);
            break;
        case SessionPhase::PHASE_2_LIMIT_ONLY:
            valid = (next == SessionPhase::ORDER_ENTRY_RANDOMLY_CLOSED);
            break;
        case SessionPhase::ORDER_ENTRY_RANDOMLY_CLOSED:
            valid = (next == SessionPhase::MATCHING);
            break;
        case SessionPhase::MATCHING:
            valid = (next == SessionPhase::BUFFER);
            break;
        case SessionPhase::BUFFER:
            valid = (next == SessionPhase::CONTINUOUS_TRADING || next == SessionPhase::COMPLETED);
            break;
        case SessionPhase::CONTINUOUS_TRADING:
            valid = (next == SessionPhase::COMPLETED);
            break;
        case SessionPhase::COMPLETED:
            valid = false;
            break;
    }
    if (!valid) return ErrorCode::INVALID_STATE_TRANSITION;
    phase_ = next;
    return ErrorCode::OK;
}

SessionPhase SessionStateMachine::expected_phase_for_time(TimestampNs ts_ns) const noexcept {
    if (ts_ns < phase_1_start_ns_) return SessionPhase::PRE_OPEN_START;
    if (ts_ns < phase_2_start_ns_) return SessionPhase::PHASE_1_MARKET_AND_LIMIT;
    if (ts_ns < random_closure_ns_) return SessionPhase::PHASE_2_LIMIT_ONLY;
    return SessionPhase::ORDER_ENTRY_RANDOMLY_CLOSED;
}

ErrorCode SessionStateMachine::validate_order_submit(OrderType type) const noexcept {
    if (phase_ == SessionPhase::PRE_OPEN_START) return ErrorCode::SESSION_NOT_STARTED;
    if (phase_ == SessionPhase::COMPLETED) return ErrorCode::SESSION_ALREADY_COMPLETED;
    if (phase_ == SessionPhase::MATCHING) return ErrorCode::MATCHING_PHASE_ACTIVE;
    if (phase_ >= SessionPhase::ORDER_ENTRY_RANDOMLY_CLOSED) return ErrorCode::ORDER_ENTRY_CLOSED;

    if (type == OrderType::MARKET && phase_ == SessionPhase::PHASE_2_LIMIT_ONLY &&
        !ruleset_.phase_2_allow_market_submit) {
        return ErrorCode::MARKET_ORDER_ENTRY_CLOSED;
    }
    return ErrorCode::OK;
}

ErrorCode SessionStateMachine::validate_order_modify(OrderType type, bool is_locked) const noexcept {
    if (phase_ == SessionPhase::PRE_OPEN_START) return ErrorCode::SESSION_NOT_STARTED;
    if (phase_ == SessionPhase::COMPLETED) return ErrorCode::SESSION_ALREADY_COMPLETED;
    if (phase_ == SessionPhase::MATCHING) return ErrorCode::MATCHING_PHASE_ACTIVE;
    if (phase_ >= SessionPhase::ORDER_ENTRY_RANDOMLY_CLOSED) return ErrorCode::MODIFICATION_NOT_ALLOWED;
    if (is_locked || (type == OrderType::MARKET && phase_ == SessionPhase::PHASE_2_LIMIT_ONLY &&
                      !ruleset_.phase_2_allow_market_modify_cancel)) {
        return ErrorCode::MARKET_ORDER_LOCKED;
    }
    return ErrorCode::OK;
}

ErrorCode SessionStateMachine::validate_order_cancel(OrderType type, bool is_locked) const noexcept {
    if (phase_ == SessionPhase::PRE_OPEN_START) return ErrorCode::SESSION_NOT_STARTED;
    if (phase_ == SessionPhase::COMPLETED) return ErrorCode::SESSION_ALREADY_COMPLETED;
    if (phase_ == SessionPhase::MATCHING) return ErrorCode::MATCHING_PHASE_ACTIVE;
    if (phase_ >= SessionPhase::ORDER_ENTRY_RANDOMLY_CLOSED) return ErrorCode::CANCELLATION_NOT_ALLOWED;
    if (is_locked || (type == OrderType::MARKET && phase_ == SessionPhase::PHASE_2_LIMIT_ONLY &&
                      !ruleset_.phase_2_allow_market_modify_cancel)) {
        return ErrorCode::MARKET_ORDER_LOCKED;
    }
    return ErrorCode::OK;
}

}  // namespace auctionlab
