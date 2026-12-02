#pragma once

#include <optional>
#include <string_view>

namespace auctionlab {

enum class Side { BUY, SELL };

enum class OrderType { MARKET, LIMIT };

enum class MarketSegment { EQUITY, EQUITY_DERIVATIVES };

enum class InstrumentType { EQUITY, INDEX_FUTURE, STOCK_FUTURE };

enum class OrderState {
    CREATED,
    VALIDATING,
    ACCEPTED,
    ACTIVE,
    LOCKED,
    PARTIALLY_FILLED,
    FILLED,
    CANCELLED,
    REJECTED,
    TRANSFERRED
};

enum class SessionPhase {
    PRE_OPEN_START,
    PHASE_1_MARKET_AND_LIMIT,
    PHASE_2_LIMIT_ONLY,
    ORDER_ENTRY_RANDOMLY_CLOSED,
    MATCHING,
    BUFFER,
    CONTINUOUS_TRADING,
    COMPLETED
};

enum class MatchStage {
    MARKET_MARKET = 1,
    MARKET_LIMIT = 2,
    LIMIT_LIMIT = 3
};

enum class EventType {
    SESSION_START,
    PHASE_CHANGE,
    ORDER_SUBMIT,
    ORDER_ACCEPT,
    ORDER_REJECT,
    ORDER_MODIFY,
    ORDER_CANCEL,
    ORDER_LOCK,
    INDICATIVE_PRICE_UPDATE,
    RANDOM_CLOSURE,
    EQUILIBRIUM_DISCOVERY,
    MATCHING_START,
    TRADE,
    ORDER_PARTIAL_FILL,
    ORDER_FULL_FILL,
    TRANSFER_START,
    MARKET_ORDER_CONVERSION,
    ORDER_TRANSFER,
    TRANSFER_COMPLETE,
    SESSION_COMPLETE,
    SIMULATION_FAIL
};

constexpr std::string_view to_string(Side s) noexcept {
    return s == Side::BUY ? "BUY" : "SELL";
}

constexpr std::string_view to_string(OrderType t) noexcept {
    return t == OrderType::MARKET ? "MARKET" : "LIMIT";
}

constexpr std::string_view to_string(MarketSegment seg) noexcept {
    return seg == MarketSegment::EQUITY ? "EQUITY" : "EQUITY_DERIVATIVES";
}

constexpr std::string_view to_string(InstrumentType it) noexcept {
    switch (it) {
        case InstrumentType::EQUITY: return "EQUITY";
        case InstrumentType::INDEX_FUTURE: return "INDEX_FUTURE";
        case InstrumentType::STOCK_FUTURE: return "STOCK_FUTURE";
    }
    return "UNKNOWN";
}

constexpr std::string_view to_string(OrderState st) noexcept {
    switch (st) {
        case OrderState::CREATED: return "CREATED";
        case OrderState::VALIDATING: return "VALIDATING";
        case OrderState::ACCEPTED: return "ACCEPTED";
        case OrderState::ACTIVE: return "ACTIVE";
        case OrderState::LOCKED: return "LOCKED";
        case OrderState::PARTIALLY_FILLED: return "PARTIALLY_FILLED";
        case OrderState::FILLED: return "FILLED";
        case OrderState::CANCELLED: return "CANCELLED";
        case OrderState::REJECTED: return "REJECTED";
        case OrderState::TRANSFERRED: return "TRANSFERRED";
    }
    return "UNKNOWN";
}

constexpr std::string_view to_string(SessionPhase p) noexcept {
    switch (p) {
        case SessionPhase::PRE_OPEN_START: return "PRE_OPEN_START";
        case SessionPhase::PHASE_1_MARKET_AND_LIMIT: return "PHASE_1_MARKET_AND_LIMIT";
        case SessionPhase::PHASE_2_LIMIT_ONLY: return "PHASE_2_LIMIT_ONLY";
        case SessionPhase::ORDER_ENTRY_RANDOMLY_CLOSED: return "ORDER_ENTRY_RANDOMLY_CLOSED";
        case SessionPhase::MATCHING: return "MATCHING";
        case SessionPhase::BUFFER: return "BUFFER";
        case SessionPhase::CONTINUOUS_TRADING: return "CONTINUOUS_TRADING";
        case SessionPhase::COMPLETED: return "COMPLETED";
    }
    return "UNKNOWN";
}

constexpr std::string_view to_string(EventType e) noexcept {
    switch (e) {
        case EventType::SESSION_START: return "SESSION_START";
        case EventType::PHASE_CHANGE: return "PHASE_CHANGE";
        case EventType::ORDER_SUBMIT: return "ORDER_SUBMIT";
        case EventType::ORDER_ACCEPT: return "ORDER_ACCEPT";
        case EventType::ORDER_REJECT: return "ORDER_REJECT";
        case EventType::ORDER_MODIFY: return "ORDER_MODIFY";
        case EventType::ORDER_CANCEL: return "ORDER_CANCEL";
        case EventType::ORDER_LOCK: return "ORDER_LOCK";
        case EventType::INDICATIVE_PRICE_UPDATE: return "INDICATIVE_PRICE_UPDATE";
        case EventType::RANDOM_CLOSURE: return "RANDOM_CLOSURE";
        case EventType::EQUILIBRIUM_DISCOVERY: return "EQUILIBRIUM_DISCOVERY";
        case EventType::MATCHING_START: return "MATCHING_START";
        case EventType::TRADE: return "TRADE";
        case EventType::ORDER_PARTIAL_FILL: return "ORDER_PARTIAL_FILL";
        case EventType::ORDER_FULL_FILL: return "ORDER_FULL_FILL";
        case EventType::TRANSFER_START: return "TRANSFER_START";
        case EventType::MARKET_ORDER_CONVERSION: return "MARKET_ORDER_CONVERSION";
        case EventType::ORDER_TRANSFER: return "ORDER_TRANSFER";
        case EventType::TRANSFER_COMPLETE: return "TRANSFER_COMPLETE";
        case EventType::SESSION_COMPLETE: return "SESSION_COMPLETE";
        case EventType::SIMULATION_FAIL: return "SIMULATION_FAIL";
    }
    return "UNKNOWN";
}

inline std::optional<Side> parse_side(std::string_view s) noexcept {
    if (s == "BUY") return Side::BUY;
    if (s == "SELL") return Side::SELL;
    return std::nullopt;
}

inline std::optional<OrderType> parse_order_type(std::string_view s) noexcept {
    if (s == "MARKET") return OrderType::MARKET;
    if (s == "LIMIT") return OrderType::LIMIT;
    return std::nullopt;
}

inline std::optional<MarketSegment> parse_segment(std::string_view s) noexcept {
    if (s == "EQUITY") return MarketSegment::EQUITY;
    if (s == "EQUITY_DERIVATIVES") return MarketSegment::EQUITY_DERIVATIVES;
    return std::nullopt;
}

inline std::optional<InstrumentType> parse_instrument_type(std::string_view s) noexcept {
    if (s == "EQUITY") return InstrumentType::EQUITY;
    if (s == "INDEX_FUTURE") return InstrumentType::INDEX_FUTURE;
    if (s == "STOCK_FUTURE") return InstrumentType::STOCK_FUTURE;
    return std::nullopt;
}

inline std::optional<OrderState> parse_order_state(std::string_view s) noexcept {
    if (s == "CREATED") return OrderState::CREATED;
    if (s == "VALIDATING") return OrderState::VALIDATING;
    if (s == "ACCEPTED") return OrderState::ACCEPTED;
    if (s == "ACTIVE") return OrderState::ACTIVE;
    if (s == "LOCKED") return OrderState::LOCKED;
    if (s == "PARTIALLY_FILLED") return OrderState::PARTIALLY_FILLED;
    if (s == "FILLED") return OrderState::FILLED;
    if (s == "CANCELLED") return OrderState::CANCELLED;
    if (s == "REJECTED") return OrderState::REJECTED;
    if (s == "TRANSFERRED") return OrderState::TRANSFERRED;
    return std::nullopt;
}

inline std::optional<SessionPhase> parse_session_phase(std::string_view s) noexcept {
    if (s == "PRE_OPEN_START") return SessionPhase::PRE_OPEN_START;
    if (s == "PHASE_1_MARKET_AND_LIMIT") return SessionPhase::PHASE_1_MARKET_AND_LIMIT;
    if (s == "PHASE_2_LIMIT_ONLY") return SessionPhase::PHASE_2_LIMIT_ONLY;
    if (s == "ORDER_ENTRY_RANDOMLY_CLOSED") return SessionPhase::ORDER_ENTRY_RANDOMLY_CLOSED;
    if (s == "MATCHING") return SessionPhase::MATCHING;
    if (s == "BUFFER") return SessionPhase::BUFFER;
    if (s == "CONTINUOUS_TRADING") return SessionPhase::CONTINUOUS_TRADING;
    if (s == "COMPLETED") return SessionPhase::COMPLETED;
    return std::nullopt;
}

}  // namespace auctionlab
