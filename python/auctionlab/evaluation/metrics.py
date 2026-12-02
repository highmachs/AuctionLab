"""Evaluation metrics for regression, classification, calibration, toxicity, and regimes."""

from __future__ import annotations

import numpy as np
import polars as pl
from sklearn.metrics import (
    accuracy_score,
    average_precision_score,
    balanced_accuracy_score,
    brier_score_loss,
    confusion_matrix,
    f1_score,
    mean_absolute_error,
    median_absolute_error,
    precision_score,
    recall_score,
    roc_auc_score,
    root_mean_squared_error,
)


def evaluate_regression(y_true: np.ndarray, y_pred: np.ndarray) -> dict[str, float]:
    return {
        "mae": float(mean_absolute_error(y_true, y_pred)),
        "rmse": float(root_mean_squared_error(y_true, y_pred)),
        "median_ae": float(median_absolute_error(y_true, y_pred)),
        "directional_accuracy": float(np.mean(np.sign(y_true) == np.sign(y_pred))),
    }


def evaluate_classification(
    y_true: np.ndarray,
    y_pred: np.ndarray,
    y_prob: np.ndarray | None = None,
) -> dict[str, object]:
    out: dict[str, object] = {
        "accuracy": float(accuracy_score(y_true, y_pred)),
        "balanced_accuracy": float(balanced_accuracy_score(y_true, y_pred)),
        "precision_macro": float(precision_score(y_true, y_pred, average="macro", zero_division=0)),
        "recall_macro": float(recall_score(y_true, y_pred, average="macro", zero_division=0)),
        "f1_macro": float(f1_score(y_true, y_pred, average="macro", zero_division=0)),
        "confusion_matrix": confusion_matrix(y_true, y_pred, labels=[-1, 0, 1]).tolist(),
    }
    if y_prob is not None and len(np.unique(y_true)) > 1:
        try:
            out["roc_auc_ovr"] = float(
                roc_auc_score(y_true, y_prob, multi_class="ovr", labels=[-1, 0, 1])
            )
        except ValueError:
            out["roc_auc_ovr"] = 0.5
    return out


def reliability_curve(
    y_true: np.ndarray,
    y_prob: np.ndarray,
    n_bins: int = 10,
) -> dict[str, list[float]]:
    """Compute binned reliability curve for binary probabilities."""
    y_true = np.asarray(y_true, dtype=np.float64)
    y_prob = np.clip(np.asarray(y_prob, dtype=np.float64), 0.0, 1.0)
    edges = np.linspace(0.0, 1.0, n_bins + 1)

    bin_centers: list[float] = []
    mean_pred: list[float] = []
    emp_freq: list[float] = []
    counts: list[float] = []

    for i in range(n_bins):
        lo, hi = edges[i], edges[i + 1]
        if i == n_bins - 1:
            mask = (y_prob >= lo) & (y_prob <= hi)
        else:
            mask = (y_prob >= lo) & (y_prob < hi)
        cnt = int(np.sum(mask))
        bin_centers.append(float((lo + hi) * 0.5))
        counts.append(float(cnt))
        if cnt > 0:
            mean_pred.append(float(np.mean(y_prob[mask])))
            emp_freq.append(float(np.mean(y_true[mask])))
        else:
            mean_pred.append(float((lo + hi) * 0.5))
            emp_freq.append(0.0)

    return {
        "bin_centers": bin_centers,
        "mean_pred_prob": mean_pred,
        "empirical_freq": emp_freq,
        "bin_counts": counts,
    }


def expected_calibration_error(
    y_true: np.ndarray,
    y_prob: np.ndarray,
    n_bins: int = 10,
) -> float:
    """Compute Expected Calibration Error (ECE) over probability bins."""
    n = len(y_true)
    if n == 0:
        return 0.0
    rc = reliability_curve(y_true, y_prob, n_bins=n_bins)
    ece = 0.0
    for mp, ef, cnt in zip(
        rc["mean_pred_prob"], rc["empirical_freq"], rc["bin_counts"], strict=True
    ):
        if cnt > 0:
            ece += (cnt / float(n)) * abs(ef - mp)
    return float(ece)


def precision_recall_auc(y_true: np.ndarray, y_prob: np.ndarray) -> float:
    """Compute Precision-Recall AUC (Average Precision) safely for binary targets."""
    y_true = np.asarray(y_true, dtype=np.int64)
    if len(np.unique(y_true)) < 2:
        return float(np.mean(y_true)) if len(y_true) > 0 else 0.0
    return float(average_precision_score(y_true, y_prob))


def evaluate_toxicity(y_true: np.ndarray, y_prob: np.ndarray) -> dict[str, float]:
    auc = float(roc_auc_score(y_true, y_prob)) if len(np.unique(y_true)) > 1 else 0.5
    pr_auc = precision_recall_auc(y_true, y_prob)
    brier = float(brier_score_loss(y_true, y_prob))
    ece = expected_calibration_error(y_true, y_prob, n_bins=10)
    return {"roc_auc": auc, "pr_auc": pr_auc, "brier_score": brier, "ece": ece}


def evaluate_by_regime(
    regimes: list[str] | pl.Series,
    y_true: np.ndarray,
    y_pred: np.ndarray,
    y_tox_true: np.ndarray | None = None,
    y_tox_prob: np.ndarray | None = None,
) -> dict[str, dict[str, float]]:
    """Evaluate regression and optional toxicity metrics broken down by synthetic regime."""
    reg_arr = np.asarray(list(regimes))
    out: dict[str, dict[str, float]] = {}
    for reg in sorted(set(reg_arr.tolist())):
        mask = reg_arr == reg
        metrics = evaluate_regression(y_true[mask], y_pred[mask])
        metrics["count"] = float(np.sum(mask))
        if y_tox_true is not None and y_tox_prob is not None:
            tox_m = evaluate_toxicity(y_tox_true[mask], y_tox_prob[mask])
            for k, v in tox_m.items():
                metrics[f"toxicity_{k}"] = v
        out[str(reg)] = metrics
    return out
