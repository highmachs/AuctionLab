# Benchmark Methodology

AuctionLab measures macro simulation throughput, 1M-event replay time & peak memory (RSS), and micro per-operation latency in Release builds (`-O3 -DNDEBUG`, C++20, no debugger attached).

## 1. End-to-End Throughput (`auctionlab.exe benchmark`)
```powershell
.\build\release\auctionlab.exe benchmark --orders 100000 --seed 42
```
- Disables disk journaling (`record_event_journal = false`) and periodic snapshots (`record_book_snapshots = false`) to isolate core engine throughput.
- Measures wall-clock duration from Phase 1 entry through 100,000 events, equilibrium discovery, three-stage matching, unmatched order transfer, and SHA-256 state hashing.

## 2. 1,000,000-Event Replay & Peak RSS (`auctionlab_benchmarks.exe`)
```powershell
.\build\release\auctionlab_benchmarks.exe
```
- `BM_SyntheticSimulation10k`: 10,000-order end-to-end synthetic simulation (10 iterations).
- `BM_Replay1MEvents`: Replays 1,000,000 pre-generated events through `SimulationEngine::run()` and reports `peak_rss_mb` via `K32GetProcessMemoryInfo`.

## 3. Micro-Latency Distribution (`auctionlab_latency.exe`)
```powershell
.\build\release\auctionlab_latency.exe
```
- Pre-allocates `OrderBook` slot pool (`OrderPool`) and open-addressed `FlatOrderIndex` (`cpp/include/auctionlab/book/order_pool.hpp`).
- Times `N = 50,000` `OrderBook::insert_order` and `OrderBook::cancel_order` calls individually using `std::chrono::steady_clock`.
- Reports `p50`, `p90`, `p99`, `p99.9`, and `max` nanoseconds to expose tail-latency spikes from heap allocations or hash collisions.
