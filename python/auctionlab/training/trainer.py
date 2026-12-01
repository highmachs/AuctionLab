"""Reproducible PyTorch training loop for AuctionGRU."""

from __future__ import annotations

import json
from dataclasses import dataclass
from pathlib import Path

import numpy as np
import torch
import torch.nn as nn
from auctionlab.features.extractor import FEATURE_VERSION
from auctionlab.models.gru.model import AuctionGRU


@dataclass
class TrainConfig:
    hidden_size: int = 128
    num_layers: int = 2
    dropout: float = 0.20
    epochs: int = 20
    batch_size: int = 32
    learning_rate: float = 1e-3
    weight_decay: float = 1e-4
    early_stop_patience: int = 5
    gradient_clip: float = 1.0
    seed: int = 42


def train_gru(
    X_train: np.ndarray,
    y_drift_train: np.ndarray,
    y_dir_train: np.ndarray,
    y_tox_train: np.ndarray,
    X_val: np.ndarray,
    y_drift_val: np.ndarray,
    output_dir: str | Path,
    cfg: TrainConfig | None = None,
) -> dict[str, float]:
    """Train AuctionGRU with train-only normalization and save checkpoint + normalizer."""
    cfg = cfg or TrainConfig()
    torch.manual_seed(cfg.seed)
    np.random.seed(cfg.seed)

    # Fit normalizer on training set ONLY
    mean = X_train.mean(axis=(0, 1), keepdims=True)
    std = np.where(
        X_train.std(axis=(0, 1), keepdims=True) < 1e-6, 1.0, X_train.std(axis=(0, 1), keepdims=True)
    )

    X_tr_n = ((X_train - mean) / std).astype(np.float32)
    X_va_n = ((X_val - mean) / std).astype(np.float32)

    model = AuctionGRU(
        input_dim=X_train.shape[-1],
        hidden_size=cfg.hidden_size,
        num_layers=cfg.num_layers,
        dropout=cfg.dropout,
    )
    opt = torch.optim.AdamW(model.parameters(), lr=cfg.learning_rate, weight_decay=cfg.weight_decay)
    huber = nn.HuberLoss()
    ce = nn.CrossEntropyLoss()
    bce = nn.BCEWithLogitsLoss()

    # Map direction {-1, 0, +1} -> {0, 1, 2}
    y_dir_idx = np.clip(y_dir_train + 1, 0, 2).astype(np.int64)

    best_val_loss = float("inf")
    patience_left = cfg.early_stop_patience
    out_path = Path(output_dir)
    out_path.mkdir(parents=True, exist_ok=True)

    for _epoch in range(cfg.epochs):
        model.train()
        opt.zero_grad()
        xb = torch.from_numpy(X_tr_n)
        drift_p, dir_p, tox_p = model(xb)
        loss = (
            huber(drift_p, torch.from_numpy(y_drift_train.astype(np.float32)))
            + 0.5 * ce(dir_p, torch.from_numpy(y_dir_idx))
            + 0.5 * bce(tox_p, torch.from_numpy(y_tox_train.astype(np.float32)))
        )
        loss.backward()
        nn.utils.clip_grad_norm_(model.parameters(), cfg.gradient_clip)
        opt.step()

        model.eval()
        with torch.no_grad():
            vd, _, _ = model(torch.from_numpy(X_va_n))
            val_loss = float(huber(vd, torch.from_numpy(y_drift_val.astype(np.float32))).item())

        if val_loss < best_val_loss:
            best_val_loss = val_loss
            patience_left = cfg.early_stop_patience
            torch.save(model.state_dict(), out_path / "model.pt")
        else:
            patience_left -= 1
            if patience_left <= 0:
                break

    np.savez(out_path / "normalizer.npz", mean=mean, std=std)
    (out_path / "metadata.json").write_text(
        json.dumps(
            {
                "model_id": "auctionlab_gru_v1",
                "feature_version": FEATURE_VERSION,
                "input_dim": int(X_train.shape[-1]),
                "hidden_size": cfg.hidden_size,
                "num_layers": cfg.num_layers,
                "best_val_huber": best_val_loss,
            },
            indent=2,
        )
    )
    return {"best_val_huber": best_val_loss}
