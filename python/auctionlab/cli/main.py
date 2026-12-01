"""Python Typer CLI for AuctionLab ML pipeline (`auctionlab-py`)."""

from __future__ import annotations

from pathlib import Path

import polars as pl
import typer

from auctionlab.datasets.builder import chronological_session_split, generate_synthetic_ml_dataset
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


if __name__ == "__main__":
    app()
