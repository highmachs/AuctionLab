<div align="center">

<!-- Cool Banner -->
<img src="https://capsule-render.vercel.app/api?type=waving&color=0:0f172a,50:1e293b,100:0284c7&height=200&section=header&text=AuctionLab&fontSize=64&fontColor=38bdf8&animation=fadeIn&fontAlignY=38&desc=Deterministic%20C%2B%2B20%20NSE%20Pre-Open%20Call-Auction%20Simulator%20%26%20ML%20Pipeline&descAlignY=62&descSize=18" width="100%" alt="AuctionLab Banner" />

[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?style=for-the-badge&logo=cplusplus&logoColor=white)](https://en.cppreference.com/w/cpp/20)
[![Python 3.12+](https://img.shields.io/badge/Python-3.12%2B-3776AB?style=for-the-badge&logo=python&logoColor=white)](https://www.python.org/)
[![pybind11](https://img.shields.io/badge/pybind11-2.13-orange?style=for-the-badge)](https://github.com/pybind/pybind11)
[![PyTorch](https://img.shields.io/badge/PyTorch-GRU%20%7C%20TCN-EE4C2C?style=for-the-badge&logo=pytorch&logoColor=white)](https://pytorch.org/)
[![License: MIT](https://img.shields.io/badge/License-MIT-22c55e?style=for-the-badge)](LICENSE)

**Low-Latency C++20 Exchange Call-Auction Engine · Bit-Exact SHA-256 Replay · Real NSE IEP Conformance · Leakage-Free Temporal ML**

[User Guide](USERGUIDE.md) · [Architecture](docs/architecture.md) · [Matching Rules](docs/matching.md) · [Implementation Status](IMPLEMENTATION_STATUS.md)

</div>

---

## Why AuctionLab?

**AuctionLab** is a local-first quantitative research and exchange simulation platform modeling the **NSE Pre-Open Call Auction** (`09:00–09:15 IST`) at single-event granularity with integer-tick determinism:

- **Zero-Allocation Hot Path (`OrderPool`)**: Contiguous slot-pool arena, open-addressed `FlatOrderIndex`, and intrusive doubly-linked FIFO queues (`IntrusiveOrderQueue`) eliminate per-order heap allocations and linear cancel scans.
- **Exact Exchange Mechanics**: Versioned YAML rulesets (`nse_equity_preopen`, `nse_equity_derivatives_preopen`), Phase 1/Phase 2 market-order locking, seeded random closure, independent `O(n log n)` equilibrium discovery with observable tie-breaking, 3-stage matching (`Market-Market`, `Market-Limit`, `Limit-Limit`), and unmatched-order transfer.
- **Bit-Exact Replay**: Full event-tape replay, checkpoint + delta replay, and canonical SHA-256 state hashing across multi-instrument books.
- **Real Exchange Verification**: Verified directly against real NSE `pre_open_FO` book snapshots (`4/4` exact Indicative Equilibrium Price matches) and calibrated across 39 real NSE trading days.
- **Leakage-Free ML Pipeline**: `pybind11` C++ integration generating real multi-regime sessions, strict `<= 09:05:00` cutoff enforcement, chronological & regime-holdout splits, 7-model comparison (`ZeroDrift`, `LastObserved`, `Linear`, `HistGradientBoosting`, `Logistic`, `AuctionGRU`, `AuctionTCN`), calibration (`ECE`, `PR-AUC`), MLflow tracking, and interactive Plotly dashboards.

---

## Architecture

```mermaid
flowchart LR
    A[YAML Config & Ruleset] --> B[C++20 SimulationEngine]
    C[6-Regime Synthetic / NSE L2 Events] --> B
    B --> D[SessionStateMachine]
    B --> E[OrderPool + Intrusive OrderBook]
    E --> F[EquilibriumCalculator]
    F --> G[ThreeStageMatcher]
    G --> H[TransferEngine + SHA-256 Journal]
    H --> I[JSON + Parquet + Plotly Dashboard]
    B -->|pybind11| J[Python Feature Extractor <= 09:05]
    J --> K[Baselines + AuctionGRU + AuctionTCN]
    K --> L[MLflow + Calibration & Regime Report]
```

---

## Verified Benchmarks & Results

### C++20 Engine Performance (Release `-O3 -DNDEBUG`, Windows 11, GCC 15.2)

| Benchmark | Measured Result | Target |
| :--- | :--- | :--- |
| **100k-Order Simulation Throughput** | **953,448 events/sec** (`104.88 ms`, `37,232` trades) | `> 500,000 events/s` |
| **1,000,000-Event Replay** | **2,860 ms** (`362k events/s`) | `< 5,000 ms` |
| **1M-Event Peak Memory (RSS)** | **964.26 MB** | `< 2,048 MB` |
| **`OrderBook::insert` Latency** | `p50 = 200 ns` · `p99 = 600 ns` · `p99.9 = 6,300 ns` | `< 20,000 ns p99` |
| **`OrderBook::cancel` Latency** | `p50 = 100 ns` · `p99 = 300 ns` · `p99.9 = 500 ns` | `< 20,000 ns p99` |

### Real NSE Conformance & ML Research Evaluation

| Benchmark | Result |
| :--- | :--- |
| **Real NSE `pre_open_FO` IEP Match** | **4/4 exact matches** (`IDEA`, `ONGC`, `YESBANK`, `IDFCFIRSTB`; `mean_abs_tick_diff = 0.0`) |
| **120-Session Multi-Regime ML** | `HistGradientBoosting` RMSE **`38.39`** (**-19.8%** vs `ZeroDrift` `47.85`), `77.8%` DirAcc |
| **39-Day NSE-Calibrated ML** | `AuctionTCN` RMSE **`1.458`** (**-14.8%** vs `ZeroDrift` `1.711`), `42.9%` DirAcc |
| **Test Suites** | **16/16** CTest (Debug & Release) · **11/11** Pytest · **0** Ruff errors |

---

## Quick Start (3 Commands)

```powershell
# 1. One-step setup (uv + CMake Debug & Release + pybind11)
.\scripts\setup_windows.ps1

# 2. Run the 10-second end-to-end demo (simulate + replay --verify + explain + NSE IEP + Plotly dashboard)
.\scripts\demo.ps1

# 3. Run all C++ & Python tests
.\scripts\test.ps1
```

For full CLI usage, Python ML workflows, and dashboard options, see **[USERGUIDE.md](USERGUIDE.md)**.

---

## Documentation
- [User Guide](USERGUIDE.md)
- [Architecture](docs/architecture.md)
- [Exchange Rules](docs/rules.md)
- [Event Model](docs/event_model.md)
- [Matching & Price Discovery](docs/matching.md)
- [Replay & State Hashing](docs/replay.md)
- [ML Pipeline](docs/ml_pipeline.md)
- [Data Dictionary](docs/data_dictionary.md)
- [Benchmark Methodology](docs/benchmark_methodology.md)
- [Implementation Status](IMPLEMENTATION_STATUS.md)

<div align="center">
<img src="https://capsule-render.vercel.app/api?type=waving&color=0:0284c7,50:1e293b,100:0f172a&height=100&section=footer" width="100%" alt="AuctionLab Footer" />
</div>
