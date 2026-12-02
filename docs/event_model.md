# Event Model & Deterministic Processing Contract

All state mutations in AuctionLab flow through `SimulationEngine` (`cpp/src/core/simulation_engine.cpp`) via `EventEnvelope` (`cpp/include/auctionlab/events/event.hpp`).

## EventEnvelope Fields
- `event_id` (`uint64_t`): Unique event identifier.
- `timestamp_ns` (`int64_t`): Logical event timestamp in nanoseconds since midnight (`Asia/Kolkata`).
- `sequence` (`uint64_t`): Strictly increasing sequence number for equal timestamps.
- `type` (`EventType`): `ORDER_SUBMIT`, `ORDER_MODIFY`, `ORDER_CANCEL`, and lifecycle markers.
- `instrument_id` (`uint64_t`): Target instrument ID dispatched to its dedicated `OrderBook`.
- `source` (`string`): Provenance tag (e.g., `SYNTHETIC`, `NSE_CENTRAL_HUB_SPOT_L2`, `FIXTURE`).
- `payload` (`json`): Event-specific fields (`order_id`, `participant_id`, `side`, `order_type`, `limit_price_ticks`, `quantity`, etc.).

## Processing Contract
1. Validate timestamp monotonicity (`ev.timestamp_ns >= last_ts`) and sequence monotonicity (`ev.sequence > last_seq` on equal timestamps).
2. Advance `SessionStateMachine` phase at `phase_2_start_ns` (locking market orders) and `random_closure_ns`.
3. Dispatch by `ev.instrument_id` to the registered `Instrument` and `OrderBook` (returning `INVALID_INSTRUMENT` if unregistered).
4. Validate phase eligibility, tick alignment, price bands, and lot size.
5. Mutate `OrderBook` via O(1) `OrderPool` + `IntrusiveOrderQueue` operations.
6. Record accepted/rejected outcome in `Journal` (`events.jsonl`).
