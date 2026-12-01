#pragma once

#include <string_view>

namespace auctionlab {

enum class ErrorCode {
    OK = 0,
    INVALID_EVENT,
    INVALID_TIMESTAMP,
    INVALID_SEQUENCE,
    INVALID_INSTRUMENT,
    INSTRUMENT_NOT_ELIGIBLE,
    INVALID_ORDER_TYPE,
    INVALID_PRICE,
    INVALID_QUANTITY,
    LOT_SIZE_VIOLATION,
    PRICE_BAND_VIOLATION,
    DUPLICATE_ORDER_ID,
    ORDER_NOT_FOUND,
    ORDER_ALREADY_FILLED,
    ORDER_ALREADY_CANCELLED,
    ORDER_ALREADY_LOCKED,
    MARKET_ORDER_LOCKED,
    MARKET_ORDER_ENTRY_CLOSED,
    ORDER_ENTRY_CLOSED,
    MATCHING_PHASE_ACTIVE,
    CANCELLATION_NOT_ALLOWED,
    MODIFICATION_NOT_ALLOWED,
    INVALID_STATE_TRANSITION,
    SESSION_NOT_STARTED,
    SESSION_ALREADY_COMPLETED,
    RULESET_MISMATCH
};

constexpr std::string_view to_string(ErrorCode code) noexcept {
    switch (code) {
        case ErrorCode::OK: return "OK";
        case ErrorCode::INVALID_EVENT: return "INVALID_EVENT";
        case ErrorCode::INVALID_TIMESTAMP: return "INVALID_TIMESTAMP";
        case ErrorCode::INVALID_SEQUENCE: return "INVALID_SEQUENCE";
        case ErrorCode::INVALID_INSTRUMENT: return "INVALID_INSTRUMENT";
        case ErrorCode::INSTRUMENT_NOT_ELIGIBLE: return "INSTRUMENT_NOT_ELIGIBLE";
        case ErrorCode::INVALID_ORDER_TYPE: return "INVALID_ORDER_TYPE";
        case ErrorCode::INVALID_PRICE: return "INVALID_PRICE";
        case ErrorCode::INVALID_QUANTITY: return "INVALID_QUANTITY";
        case ErrorCode::LOT_SIZE_VIOLATION: return "LOT_SIZE_VIOLATION";
        case ErrorCode::PRICE_BAND_VIOLATION: return "PRICE_BAND_VIOLATION";
        case ErrorCode::DUPLICATE_ORDER_ID: return "DUPLICATE_ORDER_ID";
        case ErrorCode::ORDER_NOT_FOUND: return "ORDER_NOT_FOUND";
        case ErrorCode::ORDER_ALREADY_FILLED: return "ORDER_ALREADY_FILLED";
        case ErrorCode::ORDER_ALREADY_CANCELLED: return "ORDER_ALREADY_CANCELLED";
        case ErrorCode::ORDER_ALREADY_LOCKED: return "ORDER_ALREADY_LOCKED";
        case ErrorCode::MARKET_ORDER_LOCKED: return "MARKET_ORDER_LOCKED";
        case ErrorCode::MARKET_ORDER_ENTRY_CLOSED: return "MARKET_ORDER_ENTRY_CLOSED";
        case ErrorCode::ORDER_ENTRY_CLOSED: return "ORDER_ENTRY_CLOSED";
        case ErrorCode::MATCHING_PHASE_ACTIVE: return "MATCHING_PHASE_ACTIVE";
        case ErrorCode::CANCELLATION_NOT_ALLOWED: return "CANCELLATION_NOT_ALLOWED";
        case ErrorCode::MODIFICATION_NOT_ALLOWED: return "MODIFICATION_NOT_ALLOWED";
        case ErrorCode::INVALID_STATE_TRANSITION: return "INVALID_STATE_TRANSITION";
        case ErrorCode::SESSION_NOT_STARTED: return "SESSION_NOT_STARTED";
        case ErrorCode::SESSION_ALREADY_COMPLETED: return "SESSION_ALREADY_COMPLETED";
        case ErrorCode::RULESET_MISMATCH: return "RULESET_MISMATCH";
    }
    return "UNKNOWN_ERROR";
}

}  // namespace auctionlab
