# Python ML Research Pipeline

The research pipeline (`python/auctionlab/`) predicts post-cutoff pre-open price drift and locked-market-order toxicity strictly from observations at or before `09:05:00` (`CUTOFF_0905_NS = 32700_000_000_000`).

## Data & Feature Engineering
- **Real C++ Simulation Dataset (`python/auctionlab/datasets/builder.py`)**: Runs `SimulationEngine` via `_auctionlab_core.run_synthetic_session()` across all 6 synthetic regimes (`uniform`, `normal_reference`, `directional_imbalance`, `volatility_regime`, `clustered_flow`, `cancellation_heavy`), aggregating 1s/5s/10s time-bucketed `indicative_snapshots` and `book_snapshots` strictly `<= 09:05:00` with explicit `is_missing_interval` flags.
- **24 Versioned Features (`FEATURE_VERSION = "1.1.0"`, `python/auctionlab/features/extractor.py`)**: Includes book imbalance, band distances, arrival/cancel/modify rates, recent drift, rolling indicative volatility, order-flow acceleration, and segment encoding. `extract_features()` raises `ValueError` if `snapshot_timestamp_ns > prediction_cutoff_ns`.
- **Splits**: `chronological_session_split()` partitions by `session_date` (70/15/15 train/val/test), and `regime_holdout_split()` holds out an unseen generator regime.

## Models & Evaluation
- **Baselines (`python/auctionlab/models/baseline/baselines.py`)**: `ZeroDriftBaseline`, `LastObservedDriftBaseline`, `LinearDriftBaseline`, `LogisticDirectionBaseline`, `GradientBoostingDriftBaseline` (`HistGradientBoostingRegressor`).
- **Sequence Models**: `AuctionGRU` (2-layer GRU) and `AuctionTCN` (causal 1D dilated convolutions) trained via `train_gru()` and `train_tcn()` with train-only `StandardScaler` normalization, AdamW, Huber + CrossEntropy + BCEWithLogits losses, and early stopping.
- **Metrics (`python/auctionlab/evaluation/metrics.py`)**: MAE, RMSE, Median AE, Directional Accuracy, precision/recall/F1, confusion matrix, ROC-AUC, PR-AUC, Brier Score, Expected Calibration Error (ECE), reliability curves, and per-regime breakdown (`evaluate_by_regime()`).
- **Experiment Tracking & Visualization**: `research_report.py` logs runs to `sqlite:///mlflow.db` and generates a 3-panel Plotly HTML report; `visualizer.py` generates a 4-panel interactive auction/order-book dashboard.
