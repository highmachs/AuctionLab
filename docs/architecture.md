# AuctionLab Architecture

- **C++20 Core (`cpp/`):** Independent deterministic simulation engine, `OrderBook`, `SessionStateMachine`, `EquilibriumCalculator`, `ThreeStageMatcher`, `TransferEngine`, `Journal`, `Sha256`, `SyntheticGenerator`.
- **pybind11 Bindings (`bindings/python/`):** Exposes `Simulation.from_config()` to Python with `py::gil_scoped_release`.
- **Python Research & ML (`python/auctionlab/`):** Versioned feature extraction with temporal leakage guards, chronological session-date splitting, baselines (`ZeroDrift`, `LinearDrift`, `LogisticDirection`), `AuctionGRU`, `AuctionTCN`, and `AuctionPredictor` with OOD detection.
