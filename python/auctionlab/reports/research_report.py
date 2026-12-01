"""Local MLflow experiment tracking and Plotly HTML research report generator."""

from __future__ import annotations

from pathlib import Path

import mlflow
import numpy as np
import plotly.graph_objects as go
import polars as pl
from auctionlab.datasets.builder import chronological_session_split
from auctionlab.evaluation.metrics import evaluate_regression, evaluate_toxicity
from auctionlab.features.extractor import FEATURE_NAMES
from auctionlab.inference.predictor import AuctionPredictor
from auctionlab.models.baseline.baselines import LinearDriftBaseline, ZeroDriftBaseline
from auctionlab.training.trainer import TrainConfig, train_gru
from plotly.subplots import make_subplots


def generate_research_report(
    df: pl.DataFrame,
    model_dir: str | Path,
    report_html_path: str | Path,
    epochs: int = 10,
) -> dict[str, dict[str, float]]:
    """Train baselines + GRU, log to local MLflow, and write Plotly HTML report."""
    train_df, val_df, test_df = chronological_session_split(df)

    X_tr = train_df.select(FEATURE_NAMES).to_numpy().astype(np.float32)
    y_tr = train_df["drift_ticks"].to_numpy().astype(np.float32)
    X_te = test_df.select(FEATURE_NAMES).to_numpy().astype(np.float32)
    y_te = test_df["drift_ticks"].to_numpy().astype(np.float32)

    zd = ZeroDriftBaseline().fit(X_tr, y_tr)
    zd_metrics = evaluate_regression(y_te, zd.predict(X_te))

    lr = LinearDriftBaseline().fit(X_tr, y_tr)
    lr_metrics = evaluate_regression(y_te, lr.predict(X_te))

    train_gru(train_df, val_df, model_dir, TrainConfig(epochs=epochs))
    predictor = AuctionPredictor(model_dir)

    sims = test_df.select("simulation_id").unique(maintain_order=True)["simulation_id"].to_list()
    y_true_d, y_pred_d, y_true_t, y_prob_t = [], [], [], []
    for sid in sims:
        sub = test_df.filter(pl.col("simulation_id") == sid).sort("step")
        seq = sub.select(FEATURE_NAMES).to_numpy().astype(np.float32)
        out = predictor.predict(seq, str(sub["session_date"][0]))
        y_true_d.append(float(sub["drift_ticks"][0]))
        y_pred_d.append(float(out["predicted_drift_ticks"]))
        y_true_t.append(int(sub["toxicity"][0]))
        y_prob_t.append(float(out["locked_order_toxicity"]))

    gru_reg = evaluate_regression(np.array(y_true_d), np.array(y_pred_d))
    gru_tox = evaluate_toxicity(np.array(y_true_t), np.array(y_prob_t))

    mlflow.set_tracking_uri("sqlite:///mlflow.db")
    mlflow.set_experiment("auctionlab_research")
    with mlflow.start_run(run_name="gru_vs_baselines"):
        mlflow.log_params({"epochs": epochs, "model": "AuctionGRU"})
        mlflow.log_metrics(
            {
                "zero_drift_rmse": zd_metrics["rmse"],
                "linear_drift_rmse": lr_metrics["rmse"],
                "gru_rmse": gru_reg["rmse"],
                "gru_toxicity_auc": gru_tox["roc_auc"],
            }
        )

    fig = make_subplots(
        rows=1,
        cols=2,
        subplot_titles=("Model RMSE Comparison (Test Split)", "GRU Predicted vs Actual Drift"),
    )
    fig.add_trace(
        go.Bar(
            x=["ZeroDrift", "LinearDrift", "AuctionGRU"],
            y=[zd_metrics["rmse"], lr_metrics["rmse"], gru_reg["rmse"]],
            name="RMSE",
        ),
        row=1,
        col=1,
    )
    fig.add_trace(
        go.Scatter(x=y_true_d, y=y_pred_d, mode="markers", name="Sessions"),
        row=1,
        col=2,
    )
    fig.update_layout(title="AuctionLab Research Report (Synthetic Benchmark)", height=450)

    out_html = Path(report_html_path)
    out_html.parent.mkdir(parents=True, exist_ok=True)
    fig.write_html(str(out_html))

    return {
        "zero_drift": zd_metrics,
        "linear_drift": lr_metrics,
        "gru_regression": gru_reg,
        "gru_toxicity": gru_tox,
    }
