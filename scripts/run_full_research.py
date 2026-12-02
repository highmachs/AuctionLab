"""Run full 120-session multi-regime research evaluation + NSE_Central_Hub check."""

from __future__ import annotations

import json
from pathlib import Path

from auctionlab.datasets.builder import generate_synthetic_ml_dataset, regime_holdout_split
from auctionlab.reports.research_report import (
    evaluate_on_nse_central_hub,
    generate_research_report,
)


def main() -> None:
    df = generate_synthetic_ml_dataset(
        n_sessions=120,
        seq_len=10,
        seed=42,
        orders_per_session=1200,
        bucket_seconds=5,
    )
    out_dir = Path("outputs/reports")
    out_dir.mkdir(parents=True, exist_ok=True)

    results = generate_research_report(
        df,
        model_dir="outputs/models/gru_120",
        report_html_path=out_dir / "research_report_120.html",
        epochs=30,
    )

    tr_r, va_r, te_r = regime_holdout_split(df, held_out_regime="clustered_flow")
    nse_res = evaluate_on_nse_central_hub()

    summary = {
        "sessions": 120,
        "rows": len(df),
        "regime_holdout_rows": {"train": len(tr_r), "val": len(va_r), "test": len(te_r)},
        "zero_drift": results["zero_drift"],
        "last_observed_drift": results["last_observed_drift"],
        "linear_drift": results["linear_drift"],
        "gbt_drift": results["gbt_drift"],
        "gru_regression": results["gru_regression"],
        "gru_toxicity": results["gru_toxicity"],
        "tcn_regression": results["tcn_regression"],
        "tcn_toxicity": results["tcn_toxicity"],
        "nse_central_hub": nse_res,
    }
    print(json.dumps(summary, indent=2))


if __name__ == "__main__":
    main()
