"""Unit tests for baselines, AuctionGRU, and evaluation metrics."""

from __future__ import annotations

import numpy as np
import torch
from auctionlab.evaluation.metrics import evaluate_regression, evaluate_toxicity
from auctionlab.models.baseline.baselines import LinearDriftBaseline, ZeroDriftBaseline
from auctionlab.models.gru.model import AuctionGRU


def test_baselines_and_gru_forward() -> None:
    rng = np.random.default_rng(42)
    X_train = rng.normal(size=(64, 17)).astype(np.float32)
    y_train = rng.normal(size=(64,)).astype(np.float32)

    zd = ZeroDriftBaseline().fit(X_train, y_train)
    assert np.all(zd.predict(X_train) == 0.0)

    lr = LinearDriftBaseline().fit(X_train, y_train)
    preds = lr.predict(X_train)
    reg_metrics = evaluate_regression(y_train, preds)
    assert "rmse" in reg_metrics

    tox_metrics = evaluate_toxicity(np.array([0, 1, 0, 1]), np.array([0.1, 0.9, 0.2, 0.8]))
    assert tox_metrics["roc_auc"] == 1.0

    model = AuctionGRU(input_dim=17, hidden_size=32, num_layers=2, dropout=0.2)
    seq = torch.randn(8, 10, 17)
    drift, dir_logits, tox_logits = model(seq)
    assert drift.shape == (8,)
    assert dir_logits.shape == (8, 3)
    assert tox_logits.shape == (8,)
