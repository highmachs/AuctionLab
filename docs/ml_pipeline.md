# Python ML Research Pipeline

The research pipeline (`python/auctionlab/`) predicts post-cutoff pre-open price drift and locked-market-order toxicity strictly from observations at or before `09:05:00` (`CUTOFF_0905_NS = 32700_000_000_000`).

## Data & Feature Engineering
- **Real C++ Simulation Dataset (`python/auctionlab/datasets/builder.py`)**: Runs `SimulationEngine` via `_auctionlab_core.run_synthetic_session()` across all 6 synthetic regimes (`uniform`, `normal_reference`, `directional_imbalance`, `volatility_regime`, `clustered_flow`, `cancellation_heavy`), extracting paired `indicative_snapshots` and `book_snapshots` strictly `<= 09:05:00`.
- **Leakage Guard (`python/auctionlab/features/extractor.py`)**: `extract_features()` raises `ValueError` if `snapshot_timestamp_ns > prediction_cutoff_ns`.
- **Chronological Split**: `chronological_session_split()` partitions by `session_date` (70/15/15 train/val/test) with zero cross-split session leakage.

## Models & Evaluation
- **Baselines (`python/auctionlab/models/baseline/baselines.py`)**: `ZeroDriftBaseline`, `LastObservedDriftBaseline`, `LinearDriftBaseline`, `LogisticDirectionBaseline`.
- **Sequence Models**: `AuctionGRU` (2-layer GRU) and `AuctionTCN` (causal 1D dilated convolutions) trained via `train_gru()` and `train_tcn()` with train-only `StandardScaler` normalization, AdamW, Huber + CrossEntropy + BCEWithLogits losses, and early stopping.
- **Metrics (`python/auctionlab/evaluation/metrics.py`)**: MAE, RMSE, Median AE, Directional Accuracy, ROC-AUC, PR-AUC, Brier Score, Expected Calibration Error (ECE), reliability curves, and per-regime breakdown (`evaluate_by_regime()`).
- **Experiment Tracking**: `research_report.py` logs all runs to `sqlite:///mlflow.db` and generates a 3-panel Plotly HTML report.
