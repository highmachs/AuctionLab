"""End-to-end integration test: C++ pybind11 engine -> dataset -> GRU train -> predict."""

from __future__ import annotations

from pathlib import Path

import numpy as np
from auctionlab.datasets.builder import chronological_session_split, generate_synthetic_ml_dataset
from auctionlab.engine import Simulation
from auctionlab.features.extractor import FEATURE_NAMES
from auctionlab.inference.predictor import AuctionPredictor
from auctionlab.training.trainer import TrainConfig, train_gru


def test_pybind11_simulation_and_ml_pipeline(tmp_path: Path) -> None:
    sim = Simulation.from_config("configs/simulation/default.yaml")
    res = sim.run()
    assert res.equilibrium.price_discovered
    assert res.metrics.trade_count > 0

    df = generate_synthetic_ml_dataset(n_sessions=12, seq_len=8, seed=42)
    tr, va, te = chronological_session_split(df)
    assert len(tr) > 0 and len(va) > 0 and len(te) > 0

    def to_seq(sub_df):
        sims = sub_df.select("simulation_id").unique()["simulation_id"].to_list()
        xs, yd, ydir, ytox = [], [], [], []
        for s in sims:
            g = sub_df.filter(sub_df["simulation_id"] == s).sort("step")
            xs.append(g.select(FEATURE_NAMES).to_numpy())
            yd.append(g["drift_ticks"][0])
            ydir.append(g["direction"][0])
            ytox.append(g["toxicity"][0])
        return (
            np.stack(xs).astype(np.float32),
            np.array(yd, dtype=np.float32),
            np.array(ydir, dtype=np.int64),
            np.array(ytox, dtype=np.float32),
        )

    X_tr, yd_tr, ydir_tr, ytox_tr = to_seq(tr)
    X_va, yd_va, _, _ = to_seq(va)
    X_te, _, _, _ = to_seq(te)

    model_dir = tmp_path / "gru_v1"
    metrics = train_gru(
        X_tr, yd_tr, ydir_tr, ytox_tr, X_va, yd_va, model_dir, TrainConfig(epochs=5, hidden_size=16)
    )
    assert np.isfinite(metrics["best_val_huber"])

    predictor = AuctionPredictor(model_dir)
    pred = predictor.predict(X_te[0], "2026-11-30T09:05:00+05:30", 30000.0)
    assert pred["model_id"] == "auctionlab_gru_v1"
    assert (
        abs(pred["probability_up"] + pred["probability_down"] + pred["probability_unchanged"] - 1.0)
        < 1e-4
    )

    # OOD check
    ood_pred = predictor.predict(X_te[0] * 100.0, "2026-11-30T09:05:00+05:30", 30000.0)
    assert ood_pred["is_out_of_distribution"] is True
