"""End-to-end integration test for dataset, chronological split, GRU training, and inference."""

from __future__ import annotations

from pathlib import Path

import numpy as np
from auctionlab.datasets.builder import chronological_session_split, generate_synthetic_ml_dataset
from auctionlab.engine import Simulation
from auctionlab.features.extractor import FEATURE_NAMES
from auctionlab.inference.predictor import AuctionPredictor
from auctionlab.models.tcn.model import AuctionTCN
from auctionlab.training.trainer import TrainConfig, train_gru


def test_pybind11_simulation_integration() -> None:
    sim = Simulation.from_config("configs/simulation/default.yaml")
    res = sim.run()
    assert res.equilibrium.price_discovered
    assert res.metrics.trade_count > 0
    assert res.metrics.events_per_sec > 0


def test_end_to_end_dataset_train_and_predict(tmp_path: Path) -> None:
    df = generate_synthetic_ml_dataset(n_sessions=20, seq_len=8, seed=42)
    train_df, val_df, test_df = chronological_session_split(df)

    # Verify strict chronological isolation
    assert set(train_df["session_date"].to_list()).isdisjoint(val_df["session_date"].to_list())
    assert set(val_df["session_date"].to_list()).isdisjoint(test_df["session_date"].to_list())

    model_dir = tmp_path / "gru_v1"
    stats = train_gru(train_df, val_df, model_dir, TrainConfig(epochs=3, batch_size=8))
    assert np.isfinite(stats["best_val_loss"])

    predictor = AuctionPredictor(model_dir)
    sample_seq = (
        test_df.filter(test_df["simulation_id"] == test_df["simulation_id"][0])
        .sort("step")
        .select(FEATURE_NAMES)
        .to_numpy()
        .astype(np.float32)
    )
    out = predictor.predict(sample_seq, "2026-11-30T09:05:00+05:30")
    assert out["model_id"] == "auctionlab_gru_v1"
    assert 0.0 <= float(out["locked_order_toxicity"]) <= 1.0
    prob_sum = (
        float(out["probability_up"])
        + float(out["probability_down"])
        + float(out["probability_unchanged"])
    )
    assert abs(prob_sum - 1.0) < 1e-4

    # Verify TCN forward pass
    import torch

    tcn = AuctionTCN(input_dim=len(FEATURE_NAMES))
    d, dl, tl = tcn(torch.from_numpy(sample_seq).unsqueeze(0))
    assert d.shape == (1,)
    assert dl.shape == (1, 3)
    assert tl.shape == (1,)
