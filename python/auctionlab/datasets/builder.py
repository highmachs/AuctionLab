"""Chronological dataset builder with strict session-date split."""

from __future__ import annotations

import numpy as np
import polars as pl
from auctionlab.features.extractor import FEATURE_NAMES, FEATURE_VERSION


def chronological_session_split(
    df: pl.DataFrame,
    train_ratio: float = 0.70,
    val_ratio: float = 0.15,
) -> tuple[pl.DataFrame, pl.DataFrame, pl.DataFrame]:
    """Split dataset chronologically by session_date so no session spans splits."""
    dates = df.select("session_date").unique().sort("session_date")["session_date"].to_list()
    n = len(dates)
    if n < 3:
        raise ValueError(f"Need at least 3 distinct session_dates for 3-way split, got {n}")
    n_train = max(1, int(n * train_ratio))
    n_val = max(1, int(n * val_ratio))
    train_dates = set(dates[:n_train])
    val_dates = set(dates[n_train : n_train + n_val])
    test_dates = set(dates[n_train + n_val :])

    return (
        df.filter(pl.col("session_date").is_in(train_dates)),
        df.filter(pl.col("session_date").is_in(val_dates)),
        df.filter(pl.col("session_date").is_in(test_dates)),
    )


def generate_synthetic_ml_dataset(
    n_sessions: int = 30, seq_len: int = 10, seed: int = 42
) -> pl.DataFrame:
    """Generate a synthetic session-level dataset for pipeline verification."""
    rng = np.random.default_rng(seed)
    rows = []
    for s in range(n_sessions):
        session_date = f"2026-11-{s + 1:02d}"
        base_drift = rng.normal(0.0, 2.0)
        tox = int(abs(base_drift) > 1.5)
        direction = 1 if base_drift > 0.2 else (-1 if base_drift < -0.2 else 0)
        for t in range(seq_len):
            feats = rng.normal(0.0, 1.0, size=len(FEATURE_NAMES)).astype(np.float32)
            row: dict[str, object] = {
                "simulation_id": f"sim_{s:03d}",
                "session_date": session_date,
                "instrument_id": 1001,
                "feature_version": FEATURE_VERSION,
                "step": t,
                "drift_ticks": float(base_drift),
                "direction": direction,
                "toxicity": tox,
                "is_synthetic": True,
            }
            for i, name in enumerate(FEATURE_NAMES):
                row[name] = float(feats[i])
            rows.append(row)
    return pl.DataFrame(rows)
