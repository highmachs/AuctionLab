# AuctionLab User Guide

Welcome to **AuctionLab**! This guide walks you through setup, running simulations, inspecting audit trails, visualizing order books, verifying real NSE IEP conformance, and training ML models.

---

## 1. Prerequisites (Windows 11)
- **C++20 Compiler**: MinGW-w64 `g++` (GCC 13+) or MSVC
- **Build Tools**: `cmake` (3.24+) and `ninja`
- **Python**: `uv` (manages Python 3.12+ and all dependencies automatically)

Run the one-step bootstrap:
```powershell
.\scripts\setup_windows.ps1
```

---

## 2. One-Command Demo
Run the full end-to-end showcase (simulation, Parquet export, deterministic replay check, audit trail, real NSE IEP check, and interactive Plotly dashboard):
```powershell
.\scripts\demo.ps1
```
Open `outputs/simulations/demo_run/auction_dashboard.html` in any browser to explore the Demand/Supply curve, indicative price trajectory, and 3-stage matching breakdown.

---

## 3. Core CLI Commands (`auctionlab.exe`)

| Task | Command |
| :--- | :--- |
| **Run Simulation + Parquet Export** | `.\build\release\auctionlab.exe simulate -c configs/simulation/default.yaml -o outputs/simulations/run_001` |
| **Verify Deterministic Replay** | `.\build\release\auctionlab.exe replay -i outputs/simulations/run_001/events.jsonl -c configs/simulation/default.yaml --verify` |
| **Checkpoint + Delta Replay** | `.\build\release\auctionlab.exe replay --checkpoint cp.json --delta delta.jsonl -c configs/simulation/default.yaml --verify` |
| **Audit Equilibrium & Matching** | `.\build\release\auctionlab.exe explain -s outputs/simulations/run_001` |
| **Export Trades (Parquet/CSV/JSON)** | `.\build\release\auctionlab.exe export-trades -s outputs/simulations/run_001 -f parquet` |
| **100k-Order Throughput Benchmark** | `.\build\release\auctionlab.exe benchmark --orders 100000 --seed 42` |

---

## 4. Python Research & ML Pipeline

### Generate Real C++ Multi-Regime Dataset
```powershell
.\build\release\auctionlab.exe dataset -o data/datasets/preopen_v1.parquet --sessions 60 --seed 42
```

### Train & Evaluate `AuctionGRU` / `AuctionTCN`
```powershell
.\build\release\auctionlab.exe train -d data/datasets/preopen_v1.parquet -o outputs/models/gru_v1 --epochs 20
.\build\release\auctionlab.exe evaluate -m outputs/models/gru_v1 -d data/datasets/preopen_v1.parquet
```

### Run Full Multi-Model Research Report (MLflow + Plotly)
```powershell
uv run python scripts/run_full_research.py
```
If you have a local `NSE_Central_Hub` data lake, point `NSE_DATA_LAKE_DIR` to it before running:
```powershell
$env:NSE_DATA_LAKE_DIR = "C:\path\to\NSE_Central_Hub\data_lake"
uv run python scripts/run_full_research.py
```
Without `NSE_DATA_LAKE_DIR`, it automatically uses the included `data/raw/sample_preopen_fo.jsonl` fixture for NSE IEP conformance.

---

## 5. Running All Tests & Benchmarks
```powershell
.\scripts\test.ps1
.\build\release\auctionlab_latency.exe
.\build\release\auctionlab_benchmarks.exe
```
