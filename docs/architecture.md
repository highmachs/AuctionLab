# AuctionLab Architecture

AuctionLab is a two-layer deterministic market-microstructure simulator and temporal ML research platform:

```mermaid
flowchart LR
    A["Events / NSE Snapshots"] --> B["C++20 Core Engine"]
    B -->|"OrderPool + Intrusive FIFO"| C["4-Tier Equilibrium & 3-Stage Matching"]
    C -->|"SHA-256 Journal + Checkpoint"| D["Bit-Exact Replay"]
    C -->|"Auto-Parquet Export"| E["Polars Feature Extractor (Leakage-Guarded)"]
    E --> F["PyTorch TCN / GRU + Baselines + MLflow"]
    C --> G["Plotly Interactive Dashboard"]
```

## 1. C++20 Simulation Core (`cpp/`)
- **Memory & Order Book (`OrderBook`, `OrderPool`, `FlatOrderIndex`, `IntrusiveOrderQueue`):** Slab-allocated `OrderPool`, flat hash index for $O(1)$ lookup/cancel, and intrusive FIFO price-level queues.
- **Session & Rules (`SessionStateMachine`):** Enforces NSE pre-open session phases (`ORDER_ENTRY`, `ORDER_MODIFICATION_CLOSE`, `PRICE_DISCOVERY`, `MATCHING`, `TRANSFER_TO_CONTINUOUS`) driven by versioned YAML rulesets (`specifications/rules/`).
- **Price Discovery (`EquilibriumCalculator`):** 4-tier NSE tie-break (max executable volume → min imbalance → closest to reference price → reference price).
- **Matching & Transfer (`ThreeStageMatcher`, `TransferEngine`):** Limit-vs-limit, market-vs-limit, market-vs-market clearing, followed by unexecuted order transfer (with market-to-limit conversion).
- **Deterministic Replay (`Journal`, `Sha256`, `CheckpointState`):** Emits event journals and SHA-256 state hashes; supports checkpoint + delta replay.
- **Unified CLI (`auctionlab.exe`):** `simulate`, `replay`, `explain`, `export-trades`, `benchmark`, plus forwarding to Python ML subcommands.

## 2. pybind11 Bindings (`bindings/python/`)
- Exposes `Simulation.from_config()` to Python with `py::gil_scoped_release` for zero-copy/low-overhead batch simulation.

## 3. Python Research & ML (`python/auctionlab/`)
- **Data & Conformance (`data/`):** Parquet artifact exporter and `nse_adapter.py` for validating real NSE `pre_open_FO` snapshots.
- **Leakage-Free Features & Datasets (`features/`, `datasets/`):** Pre-cutoff feature extraction with automated temporal-leakage tests (`tests/python/leakage/`) and chronological session-date splits.
- **Models & Inference (`models/`, `training/`, `inference/`):** Baselines (`ZeroDrift`, `LinearDrift`, `LogisticDirection`), `AuctionGRU`, `AuctionTCN`, MLflow tracking, and `AuctionPredictor` with OOD detection.
- **Reporting (`reports/`):** Interactive Plotly order-book depth and equilibrium dashboard (`auction_dashboard.html`).
