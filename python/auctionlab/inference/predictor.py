"""Inference predictor with schema/version validation and OOD detection."""

from __future__ import annotations

import json
from pathlib import Path

import numpy as np
import torch
from auctionlab.features.extractor import FEATURE_NAMES, FEATURE_VERSION
from auctionlab.models.gru.model import AuctionGRU
from auctionlab.models.tcn.model import AuctionTCN


class AuctionPredictor:
    """Loads saved AuctionGRU/AuctionTCN checkpoint + train-only normalizer for inference."""

    def __init__(self, model_dir: str | Path, ood_z_threshold: float = 6.0) -> None:
        mpath = Path(model_dir)
        meta_file = mpath / "metadata.json"
        norm_file = mpath / "normalizer.npz"
        ckpt_file = mpath / "model.pt"

        if not (meta_file.exists() and norm_file.exists() and ckpt_file.exists()):
            raise FileNotFoundError(f"Missing required model artifacts in {mpath}")

        with open(meta_file, encoding="utf-8") as f:
            self.meta = json.load(f)

        if self.meta.get("feature_version") != FEATURE_VERSION:
            raise ValueError(
                f"Feature version mismatch: model={self.meta.get('feature_version')}, "
                f"runtime={FEATURE_VERSION}"
            )

        norm = np.load(norm_file)
        self.mean = norm["mean"].astype(np.float32)
        self.std = norm["std"].astype(np.float32)
        self.ood_z_threshold = ood_z_threshold

        arch = str(self.meta.get("architecture", "gru")).lower()
        if arch == "tcn":
            self.model: torch.nn.Module = AuctionTCN(
                input_dim=int(self.meta["input_dim"]),
                channels=int(self.meta.get("channels", 64)),
                kernel_size=int(self.meta.get("kernel_size", 3)),
            )
        else:
            self.model = AuctionGRU(
                input_dim=int(self.meta["input_dim"]),
                hidden_size=int(self.meta["hidden_size"]),
                num_layers=int(self.meta["num_layers"]),
                dropout=0.0,
            )
        self.model.load_state_dict(torch.load(ckpt_file, map_location="cpu", weights_only=True))
        self.model.eval()

    def predict(
        self,
        sequence: np.ndarray,
        prediction_timestamp: str,
        reference_price_ticks: float = 30000.0,
    ) -> dict[str, object]:
        if sequence.ndim != 2 or sequence.shape[1] != len(FEATURE_NAMES):
            raise ValueError(
                f"Expected shape (seq_len, {len(FEATURE_NAMES)}), got {sequence.shape}"
            )

        z = (sequence.astype(np.float32) - self.mean) / self.std
        is_ood = bool(np.max(np.abs(z)) > self.ood_z_threshold)

        with torch.no_grad():
            drift, dir_logits, tox_logits = self.model(torch.from_numpy(z).unsqueeze(0))
            probs = torch.softmax(dir_logits, dim=-1).squeeze(0).numpy()
            tox_prob = float(torch.sigmoid(tox_logits).item())
            drift_ticks = float(drift.item())

        return {
            "model_id": self.meta["model_id"],
            "prediction_timestamp": prediction_timestamp,
            "predicted_drift_ticks": drift_ticks,
            "predicted_drift_pct": drift_ticks / max(1.0, reference_price_ticks),
            "probability_down": float(probs[0]),
            "probability_unchanged": float(probs[1]),
            "probability_up": float(probs[2]),
            "locked_order_toxicity": tox_prob,
            "confidence": float(np.max(probs)),
            "is_out_of_distribution": is_ood,
        }
