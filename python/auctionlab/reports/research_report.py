"""Local MLflow experiment tracking and Plotly HTML research report generator."""

from __future__ import annotations

from pathlib import Path
from typing import Any

import mlflow
import numpy as np
import plotly.graph_objects as go
import polars as pl
from auctionlab.datasets.builder import chronological_session_split
from auctionlab.evaluation.metrics import (
    evaluate_by_regime,
    evaluate_regression,
    evaluate_toxicity,
    reliability_curve,
)
from auctionlab.features.extractor import FEATURE_NAMES
from auctionlab.inference.predictor import AuctionPredictor
from auctionlab.models.baseline.baselines import (
    LastObservedDriftBaseline,
    LinearDriftBaseline,
    ZeroDriftBaseline,
)
from auctionlab.training.trainer import TrainConfig, train_gru, train_tcn
from plotly.subplots import make_subplots


def _eval_sequence_predictor(
    predictor: AuctionPredictor,
    test_df: pl.DataFrame,
) -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray, list[str]]:
    sims = test_df.select("simulation_id").unique(maintain_order=True)["simulation_id"].to_list()
    y_true_d, y_pred_d, y_true_t, y_prob_t, regimes = [], [], [], [], []
    has_regime = "regime" in test_df.columns
    for sid in sims:
        sub = test_df.filter(pl.col("simulation_id") == sid).sort("step")
        seq = sub.select(FEATURE_NAMES).to_numpy().astype(np.float32)
        out = predictor.predict(seq, str(sub["session_date"][0]))
        y_true_d.append(float(sub["drift_ticks"][0]))
        y_pred_d.append(float(out["predicted_drift_ticks"]))
        y_true_t.append(int(sub["toxicity"][0]))
        y_prob_t.append(float(out["locked_order_toxicity"]))
        regimes.append(str(sub["regime"][0]) if has_regime else "unknown")
    return (
        np.array(y_true_d, dtype=np.float32),
        np.array(y_pred_d, dtype=np.float32),
        np.array(y_true_t, dtype=np.int64),
        np.array(y_prob_t, dtype=np.float32),
        regimes,
    )


def generate_research_report(
    df: pl.DataFrame,
    model_dir: str | Path,
    report_html_path: str | Path,
    epochs: int = 10,
) -> dict[str, Any]:
    """Train baselines + GRU + TCN, log to local MLflow, and write Plotly HTML report."""
    train_df, val_df, test_df = chronological_session_split(df)

    # Evaluate baselines on the final cutoff step per session for fair session-level comparison
    test_last = (
        test_df.sort(["simulation_id", "step"])
        .group_by("simulation_id", maintain_order=True)
        .last()
    )
    train_last = (
        train_df.sort(["simulation_id", "step"])
        .group_by("simulation_id", maintain_order=True)
        .last()
    )

    X_tr = train_last.select(FEATURE_NAMES).to_numpy().astype(np.float32)
    y_tr = train_last["drift_ticks"].to_numpy().astype(np.float32)
    X_te = test_last.select(FEATURE_NAMES).to_numpy().astype(np.float32)
    y_te = test_last["drift_ticks"].to_numpy().astype(np.float32)

    zd = ZeroDriftBaseline().fit(X_tr, y_tr)
    zd_metrics = evaluate_regression(y_te, zd.predict(X_te))

    lo = LastObservedDriftBaseline().fit(X_tr, y_tr)
    lo_metrics = evaluate_regression(y_te, lo.predict(X_te))

    lr = LinearDriftBaseline().fit(X_tr, y_tr)
    lr_metrics = evaluate_regression(y_te, lr.predict(X_te))

    gru_dir = Path(model_dir)
    tcn_dir = gru_dir.parent / f"{gru_dir.name}_tcn"

    train_gru(train_df, val_df, gru_dir, TrainConfig(epochs=epochs))
    train_tcn(train_df, val_df, tcn_dir, TrainConfig(epochs=epochs))

    gru_pred = AuctionPredictor(gru_dir)
    tcn_pred = AuctionPredictor(tcn_dir)

    y_true_d, y_gru_d, y_true_t, y_gru_t, regimes = _eval_sequence_predictor(gru_pred, test_df)
    _, y_tcn_d, _, y_tcn_t, _ = _eval_sequence_predictor(tcn_pred, test_df)

    gru_reg = evaluate_regression(y_true_d, y_gru_d)
    gru_tox = evaluate_toxicity(y_true_t, y_gru_t)
    tcn_reg = evaluate_regression(y_true_d, y_tcn_d)
    tcn_tox = evaluate_toxicity(y_true_t, y_tcn_t)

    gru_rel = reliability_curve(y_true_t, y_gru_t, n_bins=10)
    tcn_rel = reliability_curve(y_true_t, y_tcn_t, n_bins=10)
    regime_breakdown = evaluate_by_regime(regimes, y_true_d, y_gru_d, y_true_t, y_gru_t)

    mlflow.set_tracking_uri("sqlite:///mlflow.db")
    mlflow.set_experiment("auctionlab_research")
    with mlflow.start_run(run_name="gru_vs_tcn_vs_baselines"):
        mlflow.log_params({"epochs": epochs, "models": "ZeroDrift,LastObserved,Linear,GRU,TCN"})
        mlflow.log_metrics(
            {
                "zero_drift_rmse": zd_metrics["rmse"],
                "last_observed_rmse": lo_metrics["rmse"],
                "linear_drift_rmse": lr_metrics["rmse"],
                "gru_rmse": gru_reg["rmse"],
                "tcn_rmse": tcn_reg["rmse"],
                "gru_toxicity_auc": gru_tox["roc_auc"],
                "gru_toxicity_pr_auc": gru_tox["pr_auc"],
                "gru_toxicity_ece": gru_tox["ece"],
                "tcn_toxicity_auc": tcn_tox["roc_auc"],
                "tcn_toxicity_pr_auc": tcn_tox["pr_auc"],
                "tcn_toxicity_ece": tcn_tox["ece"],
            }
        )

    fig = make_subplots(
        rows=1,
        cols=3,
        subplot_titles=(
            "Model RMSE Comparison (Test Split)",
            "Predicted vs Actual Drift (GRU & TCN)",
            "Toxicity Reliability Curve",
        ),
    )
    fig.add_trace(
        go.Bar(
            x=["ZeroDrift", "LastObserved", "LinearDrift", "AuctionGRU", "AuctionTCN"],
            y=[
                zd_metrics["rmse"],
                lo_metrics["rmse"],
                lr_metrics["rmse"],
                gru_reg["rmse"],
                tcn_reg["rmse"],
            ],
            name="RMSE",
        ),
        row=1,
        col=1,
    )
    fig.add_trace(
        go.Scatter(x=y_true_d, y=y_gru_d, mode="markers", name="GRU"),
        row=1,
        col=2,
    )
    fig.add_trace(
        go.Scatter(x=y_true_d, y=y_tcn_d, mode="markers", name="TCN"),
        row=1,
        col=2,
    )
    fig.add_trace(
        go.Scatter(
            x=gru_rel["mean_pred_prob"],
            y=gru_rel["empirical_freq"],
            mode="lines+markers",
            name="GRU Reliability",
        ),
        row=1,
        col=3,
    )
    fig.add_trace(
        go.Scatter(
            x=tcn_rel["mean_pred_prob"],
            y=tcn_rel["empirical_freq"],
            mode="lines+markers",
            name="TCN Reliability",
        ),
        row=1,
        col=3,
    )
    fig.add_trace(
        go.Scatter(x=[0, 1], y=[0, 1], mode="lines", name="Ideal", line=dict(dash="dash")),
        row=1,
        col=3,
    )
    fig.update_layout(
        title="AuctionLab Research Report (Real C++ Simulation Benchmark)",
        height=480,
    )

    out_html = Path(report_html_path)
    out_html.parent.mkdir(parents=True, exist_ok=True)
    fig.write_html(str(out_html))

    return {
        "zero_drift": zd_metrics,
        "last_observed_drift": lo_metrics,
        "linear_drift": lr_metrics,
        "gru_regression": gru_reg,
        "gru_toxicity": gru_tox,
        "tcn_regression": tcn_reg,
        "tcn_toxicity": tcn_tox,
        "gru_reliability": gru_rel,
        "tcn_reliability": tcn_rel,
        "regime_breakdown": regime_breakdown,
    }
