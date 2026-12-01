# AuctionLab

**Deterministic NSE Pre-Open Call-Auction Simulator, Event-Replay System, and Temporal ML Research Platform**

AuctionLab is a local-first quantitative research platform for simulating NSE pre-open call auctions at the event level. It reproduces order entry, modification/cancellation, market-order locking, random closure, indicative and final equilibrium price discovery, three-stage priority-based matching, trade confirmation, unmatched-order transfer, deterministic replay, synthetic data generation, and temporal prediction (baselines + PyTorch GRU/TCN).

## Quick Start

### Build C++ Core & CLI
```powershell
cmake --preset windows-release
cmake --build --preset windows-release
ctest --preset windows-release
```

### Python Environment (`uv`)
```powershell
uv sync --extra dev
uv run pytest
```

## Documentation
- [Implementation Status](IMPLEMENTATION_STATUS.md)
- [Engineering PRD](AuctionLab_PRD.md)
