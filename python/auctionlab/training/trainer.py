"""Reproducible training pipeline for AuctionGRU and AuctionTCN with train-only normalization."""

from __future__ import annotations

import json
from dataclasses import dataclass
from pathlib import Path

import numpy as np
import polars as pl
import torch
import torch.nn as nn
from auctionlab.features.extractor import FEATURE_NAMES, FEATURE_VERSION
from auctionlab.models.gru.model import AuctionGRU
from auctionlab.models.tcn.model import AuctionTCN
from torch.utils.data import DataLoader, TensorDataset


@dataclass
class TrainConfig:
    seed: int = 42
    hidden_size: int = 128
    num_layers: int = 2
    dropout: float = 0.20
    tcn_channels: int = 64
    tcn_kernel_size: int = 3
    epochs: int = 20
    batch_size: int = 32
    learning_rate: float = 0.001
    weight_decay: float = 0.0001
    early_stop_patience: int = 6
    gradient_clip: float = 1.0


def _to_sequences(df: pl.DataFrame) -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    sims = df.select("simulation_id").unique(maintain_order=True)["simulation_id"].to_list()
    xs, yd, ydir, ytox = [], [], [], []
    for sid in sims:
        sub = df.filter(pl.col("simulation_id") == sid).sort("step")
        xs.append(sub.select(FEATURE_NAMES).to_numpy().astype(np.float32))
        yd.append(float(sub["drift_ticks"][0]))
        ydir.append(int(sub["direction"][0]) + 1)  # map -1,0,1 -> 0,1,2
        ytox.append(float(sub["toxicity"][0]))
    return (
        np.stack(xs),
        np.array(yd, dtype=np.float32),
        np.array(ydir, dtype=np.int64),
        np.array(ytox, dtype=np.float32),
    )


def _train_sequence_model(
    model: nn.Module,
    architecture: str,
    model_id: str,
    train_df: pl.DataFrame,
    val_df: pl.DataFrame,
    output_dir: str | Path,
    cfg: TrainConfig,
    extra_meta: dict[str, object],
) -> dict[str, float]:
    torch.manual_seed(cfg.seed)
    np.random.seed(cfg.seed)

    X_tr, y_tr_d, y_tr_dir, y_tr_tox = _to_sequences(train_df)
    X_va, y_va_d, y_va_dir, y_va_tox = _to_sequences(val_df)

    # Train-only normalization
    mean = X_tr.mean(axis=(0, 1), keepdims=True)
    std = np.maximum(X_tr.std(axis=(0, 1), keepdims=True), 1e-6)
    X_tr = (X_tr - mean) / std
    X_va = (X_va - mean) / std

    opt = torch.optim.AdamW(model.parameters(), lr=cfg.learning_rate, weight_decay=cfg.weight_decay)
    huber = nn.HuberLoss()
    ce = nn.CrossEntropyLoss()
    bce = nn.BCEWithLogitsLoss()

    tr_loader = DataLoader(
        TensorDataset(
            torch.from_numpy(X_tr),
            torch.from_numpy(y_tr_d),
            torch.from_numpy(y_tr_dir),
            torch.from_numpy(y_tr_tox),
        ),
        batch_size=cfg.batch_size,
        shuffle=True,
    )

    best_val_loss = float("inf")
    patience = 0
    out_path = Path(output_dir)
    out_path.mkdir(parents=True, exist_ok=True)

    for _epoch in range(cfg.epochs):
        model.train()
        for bx, bd, bdir, btox in tr_loader:
            opt.zero_grad()
            pd, pdir, ptox = model(bx)
            loss = huber(pd, bd) + ce(pdir, bdir) + bce(ptox, btox)
            loss.backward()
            nn.utils.clip_grad_norm_(model.parameters(), cfg.gradient_clip)
            opt.step()

        model.eval()
        with torch.no_grad():
            vd, vdir, vtox = model(torch.from_numpy(X_va))
            val_loss = float(
                huber(vd, torch.from_numpy(y_va_d))
                + ce(vdir, torch.from_numpy(y_va_dir))
                + bce(vtox, torch.from_numpy(y_va_tox))
            )
        if val_loss < best_val_loss:
            best_val_loss = val_loss
            patience = 0
            torch.save(model.state_dict(), out_path / "model.pt")
        else:
            patience += 1
            if patience >= cfg.early_stop_patience:
                break

    np.savez(out_path / "normalizer.npz", mean=mean.squeeze(), std=std.squeeze())
    meta: dict[str, object] = {
        "model_id": model_id,
        "architecture": architecture,
        "feature_version": FEATURE_VERSION,
        "input_dim": len(FEATURE_NAMES),
        "best_val_loss": best_val_loss,
        **extra_meta,
    }
    with open(out_path / "metadata.json", "w", encoding="utf-8") as f:
        json.dump(meta, f, indent=2)

    return {"best_val_loss": best_val_loss}


def train_gru(
    train_df: pl.DataFrame,
    val_df: pl.DataFrame,
    output_dir: str | Path,
    cfg: TrainConfig | None = None,
) -> dict[str, float]:
    """Train AuctionGRU on chronological splits."""
    cfg = cfg or TrainConfig()
    model = AuctionGRU(
        input_dim=len(FEATURE_NAMES),
        hidden_size=cfg.hidden_size,
        num_layers=cfg.num_layers,
        dropout=cfg.dropout,
    )
    return _train_sequence_model(
        model=model,
        architecture="gru",
        model_id="auctionlab_gru_v1",
        train_df=train_df,
        val_df=val_df,
        output_dir=output_dir,
        cfg=cfg,
        extra_meta={"hidden_size": cfg.hidden_size, "num_layers": cfg.num_layers},
    )


def train_tcn(
    train_df: pl.DataFrame,
    val_df: pl.DataFrame,
    output_dir: str | Path,
    cfg: TrainConfig | None = None,
) -> dict[str, float]:
    """Train causal AuctionTCN on the exact same chronological splits."""
    cfg = cfg or TrainConfig()
    model = AuctionTCN(
        input_dim=len(FEATURE_NAMES),
        channels=cfg.tcn_channels,
        kernel_size=cfg.tcn_kernel_size,
    )
    return _train_sequence_model(
        model=model,
        architecture="tcn",
        model_id="auctionlab_tcn_v1",
        train_df=train_df,
        val_df=val_df,
        output_dir=output_dir,
        cfg=cfg,
        extra_meta={"channels": cfg.tcn_channels, "kernel_size": cfg.tcn_kernel_size},
    )
