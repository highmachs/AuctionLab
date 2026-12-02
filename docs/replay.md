# Journaling, Checkpointing & Deterministic Replay

AuctionLab guarantees 100% bit-exact deterministic replay across three modes (`cpp/include/auctionlab/replay/journal.hpp` & `cpp/src/core/simulation_engine.cpp`):

## Replay Modes
1. **Full Event Tape Replay**:
   `auctionlab replay --input <events.jsonl> --config <config.yaml> --verify`
2. **Checkpoint + Delta Replay**:
   - `SimulationEngine::create_checkpoint(prefix_events)` serializes `CheckpointState` (`phase`, `last_sequence`, `last_timestamp_ns`, event counters, per-instrument `OrderBook` orders sorted by `arrival_sequence`, and SHA-256 `state_hash`).
   - `SimulationEngine::replay_from_checkpoint(checkpoint_path, delta_events)` restores exact `OrderBook` FIFO queues via `OrderBook::restore_order()` and processes `delta_events` forward.
   - CLI: `auctionlab replay --checkpoint <cp.json> --delta <delta.jsonl> --config <config.yaml> --verify`
3. **Seeded Synthetic Rerun**:
   Deterministic `std::mt19937_64` PRNG seeded from `simulation.seed` reproduces identical event tapes, trades, transfers, and SHA-256 `state_hash`.

## Canonical State Hashing
`SimulationEngine::compute_state_hash()` hashes canonical JSON across all instruments in sorted `InstrumentId` order using `Sha256::hash()` (`cpp/include/auctionlab/replay/sha256.hpp`).
