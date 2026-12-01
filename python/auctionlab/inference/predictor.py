"""Structured inference with OOD detection and artifact version checks."""

from __future__ import annotations

import json
from pathlib import Path

import numpy as np
import torch
from auctionlab.features.extractor import FEATURE_VERSION
from auctionlab.models.gru.model import AuctionGRU


class AuctionPredictor:
    """Loads saved AuctionGRU + normalizer and produces structured predictions."""

    def __init__(self, model_dir: str | Path, ood_z_threshold: float = 6.0) -> None:
        self.model_dir = Path(model_dir)
        meta_path = self.model_dir / "metadata.json"
        norm_path = self.model_dir / "normalizer.npz"
        weights_path = self.model_dir / "model.pt"

        if not (meta_path.exists() and norm_path.exists() and weights_path.exists()):
            raise FileNotFoundError(f"Missing model artifacts in {self.model_dir}")

        self.meta = json.loads(meta_path.read_text())
        if self.meta.get("feature_version") != FEATURE_VERSION:
            got = self.meta.get("feature_version")
            raise ValueError(f"Feature version mismatch: model={got} vs {FEATURE_VERSION}")

        norm = np.load(norm_path)
        self.mean = norm["mean"]
        self.std = norm["std"]
        self.ood_z_threshold = ood_z_threshold

        self.model = AuctionGRU(
            input_dim=int(self.meta["input_dim"]),
            hidden_size=int(self.meta["hidden_size"]),
            num_layers=int(self.meta["num_layers"]),
        )
        self.model.load_state_dict(torch.load(weights_path, weights_only=True))
        self.model.eval()

    def predict(
        self, seq: np.ndarray, prediction_timestamp: str, reference_price_ticks: float
    ) -> dict[str, object]:
        if seq.ndim != 2 or seq.shape[1] != int(self.meta["input_dim"]):
            raise ValueError(f"Expected shape (seq_len, {self.meta['input_dim']}), got {seq.shape}")

        x = seq[np.newaxis, :, :]
        z = (x - self.mean) / self.std
        is_ood = bool(np.max(np.abs(z)) > self.ood_z_threshold)

        with torch.no_grad():
            drift, dir_logits, tox_logits = self.model(torch.from_numpy(z.astype(np.float32)))
            probs = torch.softmax(dir_logits, dim=-1).squeeze(0).numpy()
            tox = float(torch.sigmoid(tox_logits).item())
            drift_ticks = float(drift.item())

        return {
            "model_id": self.meta["model_id"],
            "prediction_timestamp": prediction_timestamp,
            "predicted_drift_ticks": drift_ticks,
            "predicted_drift_pct": drift_ticks / max(1.0, reference_price_ticks),
            "probability_down": float(probs[0]),
            "probability_unchanged": float(probs[1]),
            "probability_up": float(probs[2]),
            "locked_order_toxicity": tox,
            "confidence": float(np.max(probs)),
            "is_out_of_distribution": is_ood,
        }
