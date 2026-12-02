"""Local MLflow experiment tracking and Plotly HTML research report generator."""

from __future__ import annotations

import os
from pathlib import Path
from typing import Any

import mlflow
import numpy as np
import plotly.graph_objects as go
import polars as pl
from auctionlab.data.nse_adapter import (
    calibrate_multi_symbol_from_nse_central_hub,
    parse_nse_spot_l2_snapshot,
)
from auctionlab.datasets.builder import chronological_session_split
from auctionlab.engine import Simulation
from auctionlab.evaluation.metrics import (
    evaluate_by_regime,
    evaluate_classification,
    evaluate_regression,
    evaluate_toxicity,
    reliability_curve,
)
from auctionlab.features.extractor import FEATURE_NAMES
from auctionlab.inference.predictor import AuctionPredictor
from auctionlab.models.baseline.baselines import (
    GradientBoostingDriftBaseline,
    LastObservedDriftBaseline,
    LinearDriftBaseline,
    LogisticDirectionBaseline,
    ZeroDriftBaseline,
)
from auctionlab.training.trainer import TrainConfig, train_gru, train_tcn
from plotly.subplots import make_subplots


def _eval_sequence_predictor(
    predictor: AuctionPredictor,
    test_df: pl.DataFrame,
) -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray, list[str]]:
    sims = test_df.select("simulation_id").unique(maintain_order=True)["simulation_id"].to_list()
    y_true_d, y_pred_d, y_true_dir, y_pred_dir, y_true_t, y_prob_t, regimes = (
        [],
        [],
        [],
        [],
        [],
        [],
        [],
    )
    has_regime = "regime" in test_df.columns
    for sid in sims:
        sub = test_df.filter(pl.col("simulation_id") == sid).sort("step")
        seq = sub.select(FEATURE_NAMES).to_numpy().astype(np.float32)
        out = predictor.predict(seq, str(sub["session_date"][0]))
        y_true_d.append(float(sub["drift_ticks"][0]))
        y_pred_d.append(float(out["predicted_drift_ticks"]))
        y_true_dir.append(int(sub["direction"][0]))
        p_down = float(out["probability_down"])
        p_unch = float(out["probability_unchanged"])
        p_up = float(out["probability_up"])
        pred_cls = [-1, 0, 1][int(np.argmax([p_down, p_unch, p_up]))]
        y_pred_dir.append(pred_cls)
        y_true_t.append(int(sub["toxicity"][0]))
        y_prob_t.append(float(out["locked_order_toxicity"]))
        regimes.append(str(sub["regime"][0]) if has_regime else "unknown")
    return (
        np.array(y_true_d, dtype=np.float32),
        np.array(y_pred_d, dtype=np.float32),
        np.array(y_true_dir, dtype=np.int64),
        np.array(y_pred_dir, dtype=np.int64),
        np.array(y_true_t, dtype=np.int64),
        np.array(y_prob_t, dtype=np.float32),
        regimes,
    )


def evaluate_on_nse_central_hub(
    data_lake_dir: str | Path | None = None,
    symbols: list[str] | None = None,
    work_dir: str | Path = "outputs/simulations/nse_calibrated_eval",
) -> dict[str, Any]:
    """Run calibrated C++ SimulationEngine on real NSE_Central_Hub symbols (PRD Section 18)."""
    lake = Path(
        data_lake_dir or os.environ.get("NSE_DATA_LAKE_DIR", "data/raw/nse_data_lake")
    )
    if not lake.exists():
        return {"available": False, "reason": f"Data lake not found: {lake}"}

    target_symbols = symbols or ["RELIANCE", "ADANIENT", "ABB"]
    wdir = Path(work_dir)
    wdir.mkdir(parents=True, exist_ok=True)
    yaml_path = wdir / "nse_calibrated.yaml"

    calibrate_multi_symbol_from_nse_central_hub(lake, target_symbols, yaml_path)
    sim = Simulation.from_config(yaml_path)
    res = sim.run()

    spot_l2_counts: dict[str, int] = {}
    for sym in target_symbols:
        matches = sorted((lake / "spot_equities").rglob(f"SPOT_{sym.upper()}.jsonl.gz"))
        if matches:
            parsed = parse_nse_spot_l2_snapshot(matches[0])
            spot_l2_counts[sym] = len(parsed["events"])

    return {
        "available": True,
        "symbols": target_symbols,
        "spot_l2_events_parsed": spot_l2_counts,
        "equilibrium_price_ticks": int(res.equilibrium.price_ticks),
        "executable_quantity": int(res.equilibrium.executable_quantity),
        "trade_count": int(res.metrics.trade_count),
        "total_traded_qty": int(res.metrics.total_traded_qty),
        "state_hash": str(res.state_hash),
    }


def generate_research_report(
    df: pl.DataFrame,
    model_dir: str | Path,
    report_html_path: str | Path,
    epochs: int = 10,
) -> dict[str, Any]:
    """Train baselines + GRU + TCN, log to local MLflow, and write Plotly HTML report."""
    train_df, val_df, test_df = chronological_session_split(df)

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
    y_tr_dir = train_last["direction"].to_numpy().astype(np.int64)
    X_te = test_last.select(FEATURE_NAMES).to_numpy().astype(np.float32)
    y_te = test_last["drift_ticks"].to_numpy().astype(np.float32)
    y_te_dir = test_last["direction"].to_numpy().astype(np.int64)

    zd = ZeroDriftBaseline().fit(X_tr, y_tr)
    zd_metrics = evaluate_regression(y_te, zd.predict(X_te))

    lo = LastObservedDriftBaseline().fit(X_tr, y_tr)
    lo_metrics = evaluate_regression(y_te, lo.predict(X_te))

    lr = LinearDriftBaseline().fit(X_tr, y_tr)
    lr_metrics = evaluate_regression(y_te, lr.predict(X_te))

    gb = GradientBoostingDriftBaseline().fit(X_tr, y_tr)
    gb_metrics = evaluate_regression(y_te, gb.predict(X_te))

    if len(np.unique(y_tr_dir)) > 1:
        log_dir = LogisticDirectionBaseline().fit(X_tr, y_tr_dir)
        log_probs = log_dir.predict_proba(X_te)
        log_preds = log_dir.model.classes_[np.argmax(log_probs, axis=1)]
        log_cls_metrics = evaluate_classification(y_te_dir, log_preds)
    else:
        log_cls_metrics = {"accuracy": 0.0, "balanced_accuracy": 0.0}

    gru_dir = Path(model_dir)
    tcn_dir = gru_dir.parent / f"{gru_dir.name}_tcn"

    train_gru(train_df, val_df, gru_dir, TrainConfig(epochs=epochs))
    train_tcn(train_df, val_df, tcn_dir, TrainConfig(epochs=epochs))

    gru_pred = AuctionPredictor(gru_dir)
    tcn_pred = AuctionPredictor(tcn_dir)

    y_true_d, y_gru_d, y_true_dir, y_gru_dir, y_true_t, y_gru_t, regimes = _eval_sequence_predictor(
        gru_pred, test_df
    )
    _, y_tcn_d, _, y_tcn_dir, _, y_tcn_t, _ = _eval_sequence_predictor(tcn_pred, test_df)

    gru_reg = evaluate_regression(y_true_d, y_gru_d)
    gru_cls = evaluate_classification(y_true_dir, y_gru_dir)
    gru_tox = evaluate_toxicity(y_true_t, y_gru_t)

    tcn_reg = evaluate_regression(y_true_d, y_tcn_d)
    tcn_cls = evaluate_classification(y_true_dir, y_tcn_dir)
    tcn_tox = evaluate_toxicity(y_true_t, y_tcn_t)

    gru_rel = reliability_curve(y_true_t, y_gru_t, n_bins=10)
    tcn_rel = reliability_curve(y_true_t, y_tcn_t, n_bins=10)
    regime_breakdown = evaluate_by_regime(regimes, y_true_d, y_gru_d, y_true_t, y_gru_t)

    mlflow.set_tracking_uri("sqlite:///mlflow.db")
    mlflow.set_experiment("auctionlab_research")
    with mlflow.start_run(run_name="gru_vs_tcn_vs_baselines"):
        mlflow.log_params(
            {
                "epochs": epochs,
                "models": "ZeroDrift,LastObserved,Linear,HistGBT,Logistic,GRU,TCN",
            }
        )
        mlflow.log_metrics(
            {
                "zero_drift_rmse": zd_metrics["rmse"],
                "last_observed_rmse": lo_metrics["rmse"],
                "linear_drift_rmse": lr_metrics["rmse"],
                "gbt_drift_rmse": gb_metrics["rmse"],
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
            x=["ZeroDrift", "LastObs", "Linear", "HistGBT", "GRU", "TCN"],
            y=[
                zd_metrics["rmse"],
                lo_metrics["rmse"],
                lr_metrics["rmse"],
                gb_metrics["rmse"],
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
        "gbt_drift": gb_metrics,
        "logistic_direction": log_cls_metrics,
        "gru_regression": gru_reg,
        "gru_classification": gru_cls,
        "gru_toxicity": gru_tox,
        "tcn_regression": tcn_reg,
        "tcn_classification": tcn_cls,
        "tcn_toxicity": tcn_tox,
        "gru_reliability": gru_rel,
        "tcn_reliability": tcn_rel,
        "regime_breakdown": regime_breakdown,
    }
