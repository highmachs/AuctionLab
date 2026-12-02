"""Run full 120-session multi-regime research evaluation + real NSE_Central_Hub checks."""

from __future__ import annotations

import json
import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "python"))

from auctionlab.data.nse_adapter import (
    build_historical_nse_ml_dataset,
    verify_nse_preopen_equilibrium,
)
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

    lake = Path(os.environ.get("NSE_DATA_LAKE_DIR", "data/raw/nse_data_lake"))
    preopen_fo = lake / "pre_open" / "2026-12-02" / "pre_open_FO.jsonl"
    if not preopen_fo.exists():
        preopen_fo = Path("data/raw/sample_preopen_fo.jsonl")
    iep_check = (
        verify_nse_preopen_equilibrium(preopen_fo, max_symbols=50)
        if preopen_fo.exists()
        else {"available": False}
    )

    nse_45d_summary: dict[str, object] = {"available": False}
    if (lake / "spot_equities").exists():
        nse_df = build_historical_nse_ml_dataset(
            lake,
            symbols=["RELIANCE", "ADANIENT", "ABB"],
            seq_len=10,
            orders_per_session=800,
        )
        nse_rep = generate_research_report(
            nse_df,
            model_dir="outputs/models/gru_nse45d",
            report_html_path=out_dir / "research_report_nse45d.html",
            epochs=20,
        )
        nse_45d_summary = {
            "available": True,
            "rows": len(nse_df),
            "dates": nse_df["session_date"].n_unique(),
            "zero_drift": nse_rep["zero_drift"],
            "gbt_drift": nse_rep["gbt_drift"],
            "gru_regression": nse_rep["gru_regression"],
            "tcn_regression": nse_rep["tcn_regression"],
        }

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
        "nse_preopen_fo_iep_check": iep_check,
        "nse_45d_historical": nse_45d_summary,
    }
    print(json.dumps(summary, indent=2))


if __name__ == "__main__":
    main()
