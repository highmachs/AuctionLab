"""Unit tests for JSON schemas, calibration/regime metrics, Parquet export, TCN, and NSE L2."""

from __future__ import annotations

import gzip
import json
from pathlib import Path

import jsonschema
import numpy as np
import polars as pl
import yaml
from auctionlab.data.nse_adapter import (
    parse_nse_derivatives_l2,
    parse_nse_spot_l2_snapshot,
    verify_nse_preopen_equilibrium,
)
from auctionlab.datasets.builder import generate_synthetic_ml_dataset, regime_holdout_split
from auctionlab.engine import Simulation
from auctionlab.evaluation.metrics import (
    evaluate_by_regime,
    expected_calibration_error,
    precision_recall_auc,
    reliability_curve,
)
from auctionlab.features.extractor import FEATURE_NAMES
from auctionlab.inference.predictor import AuctionPredictor
from auctionlab.models.baseline.baselines import LastObservedDriftBaseline
from auctionlab.reports.visualizer import generate_auction_dashboard
from auctionlab.training.trainer import TrainConfig, train_tcn


def test_all_four_json_schemas() -> None:
    schemas_dir = Path("specifications/schemas")
    inst_schema = json.loads((schemas_dir / "instrument.schema.json").read_text(encoding="utf-8"))
    cfg_schema = json.loads(
        (schemas_dir / "simulation_config.schema.json").read_text(encoding="utf-8")
    )
    rule_schema = json.loads((schemas_dir / "ruleset.schema.json").read_text(encoding="utf-8"))
    event_schema = json.loads((schemas_dir / "event.schema.json").read_text(encoding="utf-8"))

    sim_cfg = yaml.safe_load(Path("configs/simulation/default.yaml").read_text(encoding="utf-8"))
    jsonschema.validate(sim_cfg, cfg_schema)
    for inst in sim_cfg["simulation"]["instruments"]:
        jsonschema.validate(inst, inst_schema)

    for rule_file in (
        "specifications/rules/nse_equity_preopen_v1.yaml",
        "specifications/rules/nse_equity_derivatives_preopen_v1.yaml",
    ):
        ruleset = yaml.safe_load(Path(rule_file).read_text(encoding="utf-8"))
        jsonschema.validate(ruleset, rule_schema)

    session_fixture = json.loads(
        Path("specifications/fixtures/sessions/full_session_lifecycle.json").read_text(encoding="utf-8")
    )
    for ev in session_fixture["events"]:
        jsonschema.validate(ev, event_schema)


def test_calibration_pr_auc_and_regime_metrics() -> None:
    y_true = np.array([0, 0, 1, 1, 0, 1, 0, 1], dtype=np.int64)
    y_prob = np.array([0.1, 0.2, 0.8, 0.9, 0.3, 0.7, 0.2, 0.85], dtype=np.float32)

    ece = expected_calibration_error(y_true, y_prob, n_bins=5)
    assert 0.0 <= ece <= 1.0
    rc = reliability_curve(y_true, y_prob, n_bins=5)
    assert len(rc["bin_centers"]) == 5
    pr = precision_recall_auc(y_true, y_prob)
    assert pr > 0.8

    X = np.zeros((4, len(FEATURE_NAMES)), dtype=np.float32)
    X[:, 3] = np.array([1.0, -2.0, 0.5, 3.0], dtype=np.float32)
    lo = LastObservedDriftBaseline().fit(X, X[:, 3])
    np.testing.assert_allclose(lo.predict(X), X[:, 3])

    by_reg = evaluate_by_regime(
        ["uniform", "uniform", "clustered_flow", "clustered_flow"],
        np.array([1.0, -1.0, 2.0, 3.0]),
        np.array([0.5, -1.5, 1.5, 3.5]),
    )
    assert set(by_reg.keys()) == {"clustered_flow", "uniform"}
    assert by_reg["uniform"]["count"] == 2.0


def test_parquet_artifact_export(tmp_path: Path) -> None:
    sim = Simulation.from_config("configs/simulation/default.yaml")
    sim.run()
    out_dir = tmp_path / "sim_out"
    sim.export(out_dir)

    required = [
        "metadata.json",
        "configuration.yaml",
        "ruleset.json",
        "events.jsonl",
        "orders_initial.parquet",
        "orders_final.parquet",
        "order_book_snapshots.parquet",
        "indicative_price_snapshots.parquet",
        "equilibrium.json",
        "trades.parquet",
        "transferred_orders.parquet",
        "metrics.json",
        "state_hash.txt",
        "report.md",
    ]
    for fname in required:
        assert (out_dir / fname).exists(), f"Missing artifact: {fname}"

    trades_df = pl.read_parquet(out_dir / "trades.parquet")
    assert len(trades_df) > 0

    dash_html = generate_auction_dashboard(out_dir)
    assert dash_html.exists()


def test_tcn_training_and_prediction(tmp_path: Path) -> None:
    df = generate_synthetic_ml_dataset(n_sessions=12, seq_len=8, seed=7, orders_per_session=400)
    assert set(df["regime"].unique().to_list()) == {
        "uniform",
        "normal_reference",
        "directional_imbalance",
        "volatility_regime",
        "clustered_flow",
        "cancellation_heavy",
    }
    tr_r, va_r, te_r = regime_holdout_split(df, held_out_regime="clustered_flow")
    assert set(te_r["regime"].unique().to_list()) == {"clustered_flow"}
    assert "clustered_flow" not in set(tr_r["regime"].unique().to_list())

    tcn_dir = tmp_path / "tcn_v1"
    stats = train_tcn(df, df, tcn_dir, TrainConfig(epochs=2, batch_size=4))
    assert np.isfinite(stats["best_val_loss"])

    pred = AuctionPredictor(tcn_dir)
    seq = (
        df.filter(pl.col("simulation_id") == df["simulation_id"][0])
        .sort("step")
        .select(FEATURE_NAMES)
        .to_numpy()
    )
    out = pred.predict(seq, "2026-11-30T09:05:00+05:30")
    assert out["model_id"] == "auctionlab_tcn_v1"


def test_nse_l2_and_derivatives_parsers(tmp_path: Path) -> None:
    spot_gz = tmp_path / "SPOT_RELIANCE.jsonl.gz"
    spot_rec = {
        "data": {
            "symbol": "RELIANCE",
            "priceInfo": {"previousClose": 1500.0, "tickSize": 0.05},
            "tradeInfo": {"totalTradedVolume": 10000},
            "orderBook": {
                "buyPrice1": 1499.5,
                "buyQuantity1": 100,
                "sellPrice1": 1500.5,
                "sellQuantity1": 120,
            },
        }
    }
    with gzip.open(spot_gz, "wt", encoding="utf-8") as f:
        f.write(json.dumps(spot_rec) + "\n")

    parsed_spot = parse_nse_spot_l2_snapshot(spot_gz)
    assert parsed_spot["instrument"]["symbol"] == "RELIANCE"
    assert len(parsed_spot["events"]) == 2

    deriv_gz = tmp_path / "L2_BANKNIFTY.jsonl.gz"
    deriv_rec = {
        "timestamp": "2026-09-21T09:15:00+05:30",
        "data": {
            "derivateResponse": [
                {
                    "identifier": "FUTIDXBANKNIFTY29SEP2026",
                    "instrumentType": "FUTIDX",
                    "expiryDate": "29-Sep-2026",
                    "lastPrice": 52100.0,
                    "openInterest": 150000,
                    "numberOfContractsTraded": 4500,
                }
            ]
        },
    }
    with gzip.open(deriv_gz, "wt", encoding="utf-8") as f:
        f.write(json.dumps(deriv_rec) + "\n")

    deriv_rows = parse_nse_derivatives_l2(deriv_gz)
    assert len(deriv_rows) == 1
    assert deriv_rows[0]["last_price"] == 52100.0

    preopen_path = tmp_path / "pre_open_FO.jsonl"
    preopen_rec = {
        "data": {
            "data": [
                {
                    "metadata": {"symbol": "RELIANCE", "previousClose": 1500.0, "iep": 1505.0},
                    "detail": {
                        "preOpenMarket": {
                            "atoBuyQty": 0,
                            "atoSellQty": 0,
                            "preopen": [
                                {"price": 1505.0, "buyQty": 500, "sellQty": 400},
                                {"price": 1500.0, "buyQty": 300, "sellQty": 100},
                            ],
                        }
                    },
                }
            ]
        }
    }
    preopen_path.write_text(json.dumps(preopen_rec) + "\n", encoding="utf-8")
    iep_res = verify_nse_preopen_equilibrium(preopen_path)
    assert iep_res["checked"] == 1
    assert iep_res["exact_iep_matches"] == 1
