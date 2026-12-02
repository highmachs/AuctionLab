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
Copy `.env.example` to `.env` and set `MARKET_DATA_DIR` to your own local NSE market data directory (or any compatible historical NSE snapshot archive):
```powershell
Copy-Item .env.example .env
# Edit .env and set MARKET_DATA_DIR=/path/to/your/market_data_dir
uv run python scripts/run_full_research.py
```
If `MARKET_DATA_DIR` is missing, `run_full_research.py` fails fast with a clear configuration error pointing to `.env.example`. For a quick standalone NSE IEP conformance check without an external market data directory, use the included `data/raw/sample_preopen_fo.jsonl` in `.\scripts\demo.ps1`.

---

## 5. Running All Tests & Benchmarks
```powershell
.\scripts\test.ps1
.\build\release\auctionlab_latency.exe
.\build\release\auctionlab_benchmarks.exe
```
