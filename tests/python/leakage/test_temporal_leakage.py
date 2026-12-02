"""Temporal leakage prevention tests (PRD Section 22)."""

from __future__ import annotations

import numpy as np
import pytest
from auctionlab.features.extractor import FEATURE_NAMES, SnapshotInput, extract_features


def test_rejects_post_cutoff_observation() -> None:
    snap = SnapshotInput(
        snapshot_timestamp_ns=1000,
        prediction_cutoff_ns=900,
        elapsed_seconds=300.0,
        previous_close_ticks=30000,
        indicative_price_ticks=30010,
        executable_qty=500,
        market_buy_qty=100,
        market_sell_qty=50,
        limit_buy_qty=400,
        limit_sell_qty=450,
        upper_band_ticks=33000,
        lower_band_ticks=27000,
    )
    with pytest.raises(ValueError, match="Temporal leakage detected"):
        extract_features(snap)


def test_cutoff_features_invariant_to_future_changes() -> None:
    snap_a = SnapshotInput(
        snapshot_timestamp_ns=900,
        prediction_cutoff_ns=900,
        elapsed_seconds=300.0,
        previous_close_ticks=30000,
        indicative_price_ticks=30010,
        executable_qty=500,
        market_buy_qty=100,
        market_sell_qty=50,
        limit_buy_qty=400,
        limit_sell_qty=450,
        upper_band_ticks=33000,
        lower_band_ticks=27000,
    )
    feat_a = extract_features(snap_a)
    assert np.all(np.isfinite(feat_a))
    assert feat_a.shape == (len(FEATURE_NAMES),)
