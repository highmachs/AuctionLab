# Artifact & Dataset Data Dictionary (PRD Section 20)

Every simulation exported via `SimulationEngine::export_artifacts()` and `export_simulation_parquets()` writes:

| Artifact | Format | Description |
| :--- | :--- | :--- |
| `metadata.json` | JSON | Simulation name, seed, session_date, ruleset ID/version, engine version, provenance |
| `configuration.yaml` | YAML | Validated simulation configuration and instrument definitions |
| `ruleset.json` | JSON | Active exchange ruleset parameters |
| `events.jsonl` | JSONL | Streaming event journal (accepted & rejected events with error codes) |
| `orders_initial.parquet` | Parquet | Initial state of all accepted orders at submission |
| `orders_final.parquet` | Parquet | Final state of all orders after matching and transfer |
| `order_book_snapshots.parquet` | Parquet | Periodic L2 book snapshots (market qtys, best bid/ask, top qtys, level counts) |
| `indicative_price_snapshots.parquet` | Parquet | Periodic equilibrium discovery snapshots (price, executable qty, imbalance) |
| `equilibrium.json` | JSON | Final equilibrium discovery result and candidate evaluation table |
| `trades.parquet` | Parquet | Executed trades (`trade_id`, `buy_order_id`, `sell_order_id`, `execution_price_ticks`, `quantity`, `stage`) |
| `transferred_orders.parquet` | Parquet | Unmatched orders transferred to continuous trading (including `converted_from_market`) |
| `metrics.json` | JSON | Aggregate order, trade, transfer, duration, and throughput metrics |
| `state_hash.txt` | Text | Canonical SHA-256 state hash |
| `report.md` | Markdown | Human-readable simulation summary |
