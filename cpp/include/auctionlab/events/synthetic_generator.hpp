#pragma once

#include <vector>
#include "auctionlab/core/config.hpp"
#include "auctionlab/events/event.hpp"
#include "auctionlab/instruments/instrument.hpp"

namespace auctionlab {

class SyntheticGenerator {
public:
    static std::vector<EventEnvelope> generate(const SimulationConfig& cfg,
                                               const Instrument& instrument,
                                               TimestampNs phase1_start_ns,
                                               TimestampNs phase2_start_ns,
                                               TimestampNs closure_ns);
};

}  // namespace auctionlab
