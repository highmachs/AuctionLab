#pragma once

#include <cstdint>
#include <string>

namespace auctionlab {

using OrderId = uint64_t;
using EventId = uint64_t;
using InstrumentId = uint32_t;
using ParticipantId = uint32_t;
using SequenceNumber = uint64_t;
using Quantity = int64_t;
using PriceTicks = int64_t;
using TimestampNs = int64_t;

inline constexpr const char* kEngineVersion = "1.0.0";

}  // namespace auctionlab
