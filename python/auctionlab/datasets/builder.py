"""Chronological dataset builder powered by real C++ SimulationEngine runs."""

from __future__ import annotations

from datetime import date, timedelta
from pathlib import Path

import numpy as np
import polars as pl
from auctionlab.engine import _auctionlab_core as _core
from auctionlab.features.extractor import (
    FEATURE_NAMES,
    FEATURE_VERSION,
    SnapshotInput,
    extract_features,
)

SYNTHETIC_REGIMES = [
    "uniform",
    "normal_reference",
    "directional_imbalance",
    "volatility_regime",
    "clustered_flow",
    "cancellation_heavy",
]

PHASE_1_START_NS = 9 * 3600 * 1_000_000_000
CUTOFF_0905_NS = (9 * 3600 + 5 * 60) * 1_000_000_000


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


def regime_holdout_split(
    df: pl.DataFrame,
    held_out_regime: str = "clustered_flow",
    val_ratio: float = 0.15,
) -> tuple[pl.DataFrame, pl.DataFrame, pl.DataFrame]:
    """Split dataset holding out an entire generator regime as unseen test set (PRD Section 16)."""
    if "regime" not in df.columns:
        raise ValueError("DataFrame must contain 'regime' column for regime_holdout_split")
    test_df = df.filter(pl.col("regime") == held_out_regime)
    rem_df = df.filter(pl.col("regime") != held_out_regime)
    dates = rem_df.select("session_date").unique().sort("session_date")["session_date"].to_list()
    if len(dates) < 2 or len(test_df) == 0:
        raise ValueError(f"Insufficient data to hold out regime '{held_out_regime}'")
    n_val = max(1, int(len(dates) * val_ratio))
    val_dates = set(dates[-n_val:])
    train_df = rem_df.filter(~pl.col("session_date").is_in(val_dates))
    val_df = rem_df.filter(pl.col("session_date").is_in(val_dates))
    return train_df, val_df, test_df


def _aggregate_time_buckets(
    cutoff_ind: list[object],
    cutoff_book: list[object],
    seq_len: int,
    bucket_seconds: int,
) -> tuple[list[tuple[object, object, bool]], float]:
    """Bucket snapshots into 1s/5s/10s intervals up to 09:05:00 with missing-interval flags."""
    paired = list(zip(cutoff_ind, cutoff_book, strict=False))
    if not paired:
        return [], 0.0

    bucket_ns = max(1, bucket_seconds) * 1_000_000_000
    buckets: dict[int, tuple[object, object]] = {}
    for ind_s, book_s in paired:
        b_idx = int((ind_s.timestamp_ns - PHASE_1_START_NS) // bucket_ns)
        buckets[b_idx] = (ind_s, book_s)

    max_b = max(buckets.keys())
    selected: list[tuple[object, object, bool]] = []
    last_known = paired[0]
    for b_idx in range(max(0, max_b - seq_len + 1), max_b + 1):
        if b_idx in buckets:
            last_known = buckets[b_idx]
            selected.append((last_known[0], last_known[1], False))
        else:
            selected.append((last_known[0], last_known[1], True))

    while len(selected) < seq_len:
        selected.insert(0, (selected[0][0], selected[0][1], True))

    return selected[-seq_len:], float(bucket_seconds)


def generate_synthetic_ml_dataset(
    n_sessions: int = 30,
    seq_len: int = 10,
    seed: int = 42,
    orders_per_session: int = 1200,
    bucket_seconds: int = 5,
    config_path: str | Path = "configs/simulation/default.yaml",
    ruleset_path: str | Path = "specifications/rules/nse_equity_preopen_v1.yaml",
) -> pl.DataFrame:
    """Run real C++ SimulationEngine sessions across all 6 regimes and extract cutoff snapshots."""
    rows: list[dict[str, object]] = []
    base_date = date(2026, 9, 1)
    ref_prices_ticks = [20000, 25000, 30000, 35000, 42000, 15000]
    snap_interval = max(10, orders_per_session // (seq_len * 4))

    for s in range(n_sessions):
        regime = SYNTHETIC_REGIMES[s % len(SYNTHETIC_REGIMES)]
        session_seed = seed + s * 131
        prev_close_ticks = ref_prices_ticks[s % len(ref_prices_ticks)] + (s % 5) * 100
        lower_band_ticks = max(1, (prev_close_ticks * 9) // 10)
        upper_band_ticks = (prev_close_ticks * 11) // 10
        session_date = (base_date + timedelta(days=s)).isoformat()

        res = _core.run_synthetic_session(
            str(config_path),
            str(ruleset_path),
            regime,
            session_seed,
            orders_per_session,
            snap_interval,
            prev_close_ticks,
        )

        # Filter snapshots strictly at or before 09:05:00 cutoff (zero future leakage)
        cutoff_ind = [
            snap for snap in res.indicative_snapshots if snap.timestamp_ns <= CUTOFF_0905_NS
        ]
        cutoff_book = [snap for snap in res.book_snapshots if snap.timestamp_ns <= CUTOFF_0905_NS]

        if not cutoff_ind or not cutoff_book:
            continue

        bucketed, eff_bucket_s = _aggregate_time_buckets(
            cutoff_ind, cutoff_book, seq_len=seq_len, bucket_seconds=bucket_seconds
        )
        if not bucketed:
            continue

        last_ind = bucketed[-1][0].equilibrium
        last_book = bucketed[-1][1].snapshot
        cutoff_px = last_ind.price_ticks if last_ind.price_discovered else prev_close_ticks
        final_px = res.equilibrium.price_ticks if res.equilibrium.price_discovered else cutoff_px

        drift_ticks = float(final_px - cutoff_px)
        drift_pct = drift_ticks / float(max(1, cutoff_px))
        direction = 1 if drift_ticks > 0.5 else (-1 if drift_ticks < -0.5 else 0)

        mkt_imb = last_book.market_buy_qty - last_book.market_sell_qty
        if mkt_imb > 0:
            toxicity = int(drift_ticks >= 1.0)
        elif mkt_imb < 0:
            toxicity = int(drift_ticks <= -1.0)
        else:
            toxicity = int(abs(drift_ticks) >= 2.0)

        # Track causal rolling statistics strictly up to each step
        px_history: list[float] = []
        prev_seq = 0
        prev_rate = 0.0
        cancel_ratio_est = 0.35 if regime == "cancellation_heavy" else 0.10
        modify_ratio_est = 0.20 if regime == "cancellation_heavy" else 0.10

        for step_idx, (ind_s, book_s, is_missing) in enumerate(bucketed):
            bs = book_s.snapshot
            eq = ind_s.equilibrium
            lim_buy_qty = sum(lvl.total_quantity for lvl in bs.bids)
            lim_sell_qty = sum(lvl.total_quantity for lvl in bs.asks)
            ind_px = eq.price_ticks if eq.price_discovered else prev_close_ticks
            elapsed_s = max(1.0, float(ind_s.timestamp_ns - PHASE_1_START_NS) / 1e9)

            delta_events = max(0, int(ind_s.sequence) - prev_seq)
            prev_seq = int(ind_s.sequence)
            arrival_rate = float(delta_events) / max(1.0, eff_bucket_s)
            flow_accel = arrival_rate - prev_rate
            prev_rate = arrival_rate

            recent_drift = float(ind_px - px_history[-1]) if px_history else 0.0
            px_history.append(float(ind_px))
            rolling_vol = float(np.std(px_history[-5:])) if len(px_history) > 1 else 0.0

            snap_input = SnapshotInput(
                snapshot_timestamp_ns=int(ind_s.timestamp_ns),
                prediction_cutoff_ns=CUTOFF_0905_NS,
                elapsed_seconds=elapsed_s,
                previous_close_ticks=prev_close_ticks,
                indicative_price_ticks=ind_px,
                executable_qty=int(eq.executable_quantity),
                market_buy_qty=int(bs.market_buy_qty),
                market_sell_qty=int(bs.market_sell_qty),
                limit_buy_qty=int(lim_buy_qty),
                limit_sell_qty=int(lim_sell_qty),
                upper_band_ticks=upper_band_ticks,
                lower_band_ticks=lower_band_ticks,
                arrival_rate=arrival_rate,
                cancellation_rate=arrival_rate * cancel_ratio_est,
                modification_rate=arrival_rate * modify_ratio_est,
                recent_drift_ticks=recent_drift,
                rolling_indicative_vol=rolling_vol,
                order_flow_acceleration=flow_accel,
                segment_code=0.0,
            )
            feats = extract_features(snap_input)

            row: dict[str, object] = {
                "simulation_id": f"sim_{s:03d}_{regime}",
                "session_date": session_date,
                "instrument_id": 1001 + (s % len(ref_prices_ticks)),
                "regime": regime,
                "ruleset_version": "1.0.0",
                "generator_version": "1.0.0",
                "feature_version": FEATURE_VERSION,
                "prediction_cutoff_ns": CUTOFF_0905_NS,
                "snapshot_timestamp_ns": int(ind_s.timestamp_ns),
                "is_missing_interval": is_missing,
                "step": step_idx,
                "drift_ticks": drift_ticks,
                "drift_pct": drift_pct,
                "direction": direction,
                "toxicity": toxicity,
                "is_synthetic": True,
            }
            for i, name in enumerate(FEATURE_NAMES):
                row[name] = float(feats[i])
            rows.append(row)

    return pl.DataFrame(rows)
