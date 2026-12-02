"""Integration test for MLflow tracking and Plotly HTML research report."""

from __future__ import annotations

from pathlib import Path

from auctionlab.datasets.builder import generate_synthetic_ml_dataset
from auctionlab.reports.research_report import generate_research_report


def test_research_report_generation(tmp_path: Path) -> None:
    df = generate_synthetic_ml_dataset(n_sessions=18, seq_len=8, seed=42)
    model_dir = tmp_path / "gru_model"
    html_path = tmp_path / "report.html"
    results = generate_research_report(df, model_dir, html_path, epochs=3)
    assert html_path.exists()
    assert "last_observed_drift" in results
    assert "gru_regression" in results
    assert "gru_toxicity" in results
    assert "tcn_regression" in results
    assert "tcn_toxicity" in results
    assert "regime_breakdown" in results
