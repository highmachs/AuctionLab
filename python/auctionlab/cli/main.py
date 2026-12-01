"""Python Typer CLI for AuctionLab ML pipeline (`auctionlab-py`)."""

from __future__ import annotations

import json
from pathlib import Path

import numpy as np
import polars as pl
import typer
from auctionlab.datasets.builder import chronological_session_split, generate_synthetic_ml_dataset
from auctionlab.evaluation.metrics import evaluate_regression, evaluate_toxicity
from auctionlab.features.extractor import FEATURE_NAMES
from auctionlab.inference.predictor import AuctionPredictor
from auctionlab.training.trainer import TrainConfig, train_gru

app = typer.Typer(help="AuctionLab Python ML Research CLI")


@app.command()
def dataset(
    output: Path = typer.Option(..., "--output", "-o", help="Output Parquet path"),
    sessions: int = typer.Option(30, "--sessions", help="Number of synthetic sessions"),
    seed: int = typer.Option(42, "--seed", help="PRNG seed"),
) -> None:
    """Generate synthetic ML dataset and save to Parquet."""
    df = generate_synthetic_ml_dataset(n_sessions=sessions, seq_len=10, seed=seed)
    output.parent.mkdir(parents=True, exist_ok=True)
    df.write_parquet(output)
    typer.echo(f"Wrote {len(df)} rows to {output}")


@app.command()
def train(
    dataset_path: Path = typer.Option(..., "--dataset", "-d", help="Input Parquet dataset"),
    output: Path = typer.Option(..., "--output", "-o", help="Model output directory"),
    epochs: int = typer.Option(20, "--epochs", help="Training epochs"),
) -> None:
    """Train AuctionGRU on chronological split."""
    df = pl.read_parquet(dataset_path)
    train_df, val_df, _ = chronological_session_split(df)
    stats = train_gru(train_df, val_df, output, TrainConfig(epochs=epochs))
    typer.echo(f"Training complete: best_val_loss={stats['best_val_loss']:.4f}")


@app.command()
def evaluate(
    model_dir: Path = typer.Option(..., "--model", "-m", help="Trained model directory"),
    dataset_path: Path = typer.Option(..., "--dataset", "-d", help="Input Parquet dataset"),
) -> None:
    """Evaluate trained AuctionGRU on chronological test split."""
    df = pl.read_parquet(dataset_path)
    _, _, test_df = chronological_session_split(df)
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

    report = {
        "regression": evaluate_regression(np.array(y_true_d), np.array(y_pred_d)),
        "toxicity": evaluate_toxicity(np.array(y_true_t), np.array(y_prob_t)),
    }
    typer.echo(json.dumps(report, indent=2))


@app.command()
def predict(
    model_dir: Path = typer.Option(..., "--model", "-m", help="Trained model directory"),
    input_parquet: Path = typer.Option(..., "--input", "-i", help="Input snapshot Parquet"),
    timestamp: str = typer.Option("2026-11-30T09:05:00+05:30", "--timestamp", "-t"),
) -> None:
    """Run inference on a snapshot sequence."""
    df = pl.read_parquet(input_parquet)
    seq = df.select(FEATURE_NAMES).to_numpy().astype(np.float32)
    predictor = AuctionPredictor(model_dir)
    out = predictor.predict(seq, timestamp)
    typer.echo(json.dumps(out, indent=2))


if __name__ == "__main__":
    app()
