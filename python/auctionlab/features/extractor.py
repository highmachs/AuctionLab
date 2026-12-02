"""Versioned feature extraction with strict temporal leakage prevention."""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np

FEATURE_VERSION = "1.1.0"

FEATURE_NAMES = [
    "elapsed_seconds",
    "previous_close_ticks",
    "indicative_price_ticks",
    "indicative_change_ticks",
    "indicative_change_pct",
    "executable_qty",
    "market_buy_qty",
    "market_sell_qty",
    "market_imbalance",
    "limit_buy_qty",
    "limit_sell_qty",
    "limit_imbalance",
    "total_imbalance",
    "market_to_limit_ratio",
    "buy_to_sell_ratio",
    "upper_band_distance_ticks",
    "lower_band_distance_ticks",
    "arrival_rate",
    "cancellation_rate",
    "modification_rate",
    "recent_drift_ticks",
    "rolling_indicative_vol",
    "order_flow_acceleration",
    "segment_code",
]


@dataclass(frozen=True)
class SnapshotInput:
    snapshot_timestamp_ns: int
    prediction_cutoff_ns: int
    elapsed_seconds: float
    previous_close_ticks: int
    indicative_price_ticks: int
    executable_qty: int
    market_buy_qty: int
    market_sell_qty: int
    limit_buy_qty: int
    limit_sell_qty: int
    upper_band_ticks: int
    lower_band_ticks: int
    arrival_rate: float = 0.0
    cancellation_rate: float = 0.0
    modification_rate: float = 0.0
    recent_drift_ticks: float = 0.0
    rolling_indicative_vol: float = 0.0
    order_flow_acceleration: float = 0.0
    segment_code: float = 0.0


def extract_features(snap: SnapshotInput) -> np.ndarray:
    """Extract feature vector strictly from observations <= prediction_cutoff_ns."""
    if snap.snapshot_timestamp_ns > snap.prediction_cutoff_ns:
        raise ValueError(
            f"Temporal leakage detected: snapshot_timestamp_ns ({snap.snapshot_timestamp_ns}) "
            f"> prediction_cutoff_ns ({snap.prediction_cutoff_ns})"
        )

    prev = float(max(1, snap.previous_close_ticks))
    ind = float(snap.indicative_price_ticks)
    chg = ind - prev
    chg_pct = chg / prev

    mkt_imb = float(snap.market_buy_qty - snap.market_sell_qty)
    lim_imb = float(snap.limit_buy_qty - snap.limit_sell_qty)
    tot_imb = mkt_imb + lim_imb

    tot_mkt = float(snap.market_buy_qty + snap.market_sell_qty)
    tot_lim = float(max(1, snap.limit_buy_qty + snap.limit_sell_qty))
    tot_buy = float(snap.market_buy_qty + snap.limit_buy_qty)
    tot_sell = float(max(1, snap.market_sell_qty + snap.limit_sell_qty))

    return np.array(
        [
            snap.elapsed_seconds,
            prev,
            ind,
            chg,
            chg_pct,
            float(snap.executable_qty),
            float(snap.market_buy_qty),
            float(snap.market_sell_qty),
            mkt_imb,
            float(snap.limit_buy_qty),
            float(snap.limit_sell_qty),
            lim_imb,
            tot_imb,
            tot_mkt / tot_lim,
            tot_buy / tot_sell,
            float(snap.upper_band_ticks - snap.indicative_price_ticks),
            float(snap.indicative_price_ticks - snap.lower_band_ticks),
            float(snap.arrival_rate),
            float(snap.cancellation_rate),
            float(snap.modification_rate),
            float(snap.recent_drift_ticks),
            float(snap.rolling_indicative_vol),
            float(snap.order_flow_acceleration),
            float(snap.segment_code),
        ],
        dtype=np.float32,
    )
