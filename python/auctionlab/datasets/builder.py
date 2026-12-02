"""Chronological dataset builder powered by real C++ SimulationEngine runs."""

from __future__ import annotations

from datetime import date, timedelta
from pathlib import Path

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


def generate_synthetic_ml_dataset(
    n_sessions: int = 30,
    seq_len: int = 10,
    seed: int = 42,
    orders_per_session: int = 1200,
    config_path: str | Path = "configs/simulation/default.yaml",
    ruleset_path: str | Path = "specifications/rules/nse_equity_preopen_v1.yaml",
) -> pl.DataFrame:
    """Run real C++ SimulationEngine sessions across all 6 regimes and extract cutoff snapshots."""
    rows: list[dict[str, object]] = []
    base_date = date(2026, 9, 1)
    # Vary reference prices across sessions to simulate diverse instruments
    ref_prices_ticks = [20000, 25000, 30000, 35000, 42000, 15000]
    snap_interval = max(10, orders_per_session // (seq_len * 3))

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

        # Align paired snapshots and take the last `seq_len` steps up to cutoff
        paired_count = min(len(cutoff_ind), len(cutoff_book))
        cutoff_ind = cutoff_ind[:paired_count][-seq_len:]
        cutoff_book = cutoff_book[:paired_count][-seq_len:]

        # If fewer than seq_len snapshots before cutoff, left-pad with earliest available snapshot
        while len(cutoff_ind) < seq_len:
            cutoff_ind.insert(0, cutoff_ind[0])
            cutoff_book.insert(0, cutoff_book[0])

        last_ind = cutoff_ind[-1].equilibrium
        last_book = cutoff_book[-1].snapshot
        cutoff_px = last_ind.price_ticks if last_ind.price_discovered else prev_close_ticks
        final_px = res.equilibrium.price_ticks if res.equilibrium.price_discovered else cutoff_px

        drift_ticks = float(final_px - cutoff_px)
        drift_pct = drift_ticks / float(max(1, cutoff_px))
        direction = 1 if drift_ticks > 0.5 else (-1 if drift_ticks < -0.5 else 0)

        # Post-cutoff adverse-selection markout proxy on locked market orders
        mkt_imb = last_book.market_buy_qty - last_book.market_sell_qty
        if mkt_imb > 0:
            toxicity = int(drift_ticks >= 1.0)
        elif mkt_imb < 0:
            toxicity = int(drift_ticks <= -1.0)
        else:
            toxicity = int(abs(drift_ticks) >= 2.0)

        for step_idx, (ind_s, book_s) in enumerate(zip(cutoff_ind, cutoff_book, strict=True)):
            bs = book_s.snapshot
            eq = ind_s.equilibrium
            lim_buy_qty = sum(lvl.total_quantity for lvl in bs.bids)
            lim_sell_qty = sum(lvl.total_quantity for lvl in bs.asks)
            ind_px = eq.price_ticks if eq.price_discovered else prev_close_ticks
            elapsed_s = max(0.0, float(ind_s.timestamp_ns - PHASE_1_START_NS) / 1e9)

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
