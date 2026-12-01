#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include "auctionlab/core/enums.hpp"
#include "auctionlab/core/error_codes.hpp"
#include "auctionlab/core/types.hpp"

namespace auctionlab {

struct EventEnvelope {
    EventId event_id{0};
    TimestampNs timestamp_ns{0};
    SequenceNumber sequence{0};
    EventType type{EventType::ORDER_SUBMIT};
    InstrumentId instrument_id{0};
    std::string source{"engine"};
    bool accepted{true};
    ErrorCode error_code{ErrorCode::OK};
    std::string message;
    nlohmann::json payload = nlohmann::json::object();

    nlohmann::json to_json() const {
        return nlohmann::json{
            {"event_id", event_id},
            {"timestamp_ns", timestamp_ns},
            {"sequence", sequence},
            {"type", to_string(type)},
            {"instrument_id", instrument_id},
            {"source", source},
            {"accepted", accepted},
            {"error_code", to_string(error_code)},
            {"message", message},
            {"payload", payload}
        };
    }
};

}  // namespace auctionlab
