"""Real NSE market data adapter for calibrating AuctionLab simulations."""

from __future__ import annotations

import gzip
import json
from pathlib import Path

import polars as pl
import yaml


def calibrate_config_from_ohlcv_csv(
    csv_path: str | Path,
    symbol: str,
    output_yaml_path: str | Path,
    seed: int = 20261130,
) -> dict[str, object]:
    """Read real NSE OHLCV CSV/Parquet and emit a calibrated AuctionLab simulation YAML."""
    p = Path(csv_path)
    df = pl.read_parquet(p) if p.suffix == ".parquet" else pl.read_csv(p)
    last_close = float(df["close"][-1])
    tick_size = 0.05
    prev_close = round(round(last_close / tick_size) * tick_size, 2)
    lower_band = round(round((prev_close * 0.90) / tick_size) * tick_size, 2)
    upper_band = round(round((prev_close * 1.10) / tick_size) * tick_size, 2)

    cfg = {
        "simulation": {
            "name": f"{symbol.lower()}_calibrated_preopen",
            "seed": seed,
            "timezone": "Asia/Kolkata",
            "session_date": "2026-11-30",
            "ruleset": {"id": "nse_equity_preopen", "version": "1.0.0"},
            "random_closure": {
                "enabled": True,
                "fixed_time": None,
                "earliest": "09:08:00",
                "latest": "09:10:00",
            },
            "engine": {
                "event_queue_capacity": 1000000,
                "record_event_journal": True,
                "record_book_snapshots": True,
                "snapshot_interval_events": 1000,
            },
            "instruments": [
                {
                    "id": 1001,
                    "symbol": symbol,
                    "segment": "EQUITY",
                    "instrument_type": "EQUITY",
                    "tick_size": tick_size,
                    "lot_size": 1,
                    "previous_close": prev_close,
                    "adjusted_base_price": prev_close,
                    "lower_price_band": lower_band,
                    "upper_price_band": upper_band,
                    "preopen_eligible": True,
                }
            ],
            "data_generator": {
                "enabled": True,
                "mode": "synthetic",
                "order_count": 10000,
                "arrival_distribution": "poisson",
                "market_order_ratio": 0.15,
                "buy_order_ratio": 0.50,
                "price_distribution": "normal_reference",
                "cancellation_ratio": 0.10,
                "modification_ratio": 0.10,
            },
        }
    }

    out = Path(output_yaml_path)
    out.parent.mkdir(parents=True, exist_ok=True)
    with open(out, "w", encoding="utf-8") as f:
        yaml.safe_dump(cfg, f, sort_keys=False)
    return cfg


def calibrate_from_nse_central_hub_jsonl_gz(
    jsonl_gz_path: str | Path,
    output_yaml_path: str | Path,
    seed: int = 20261130,
) -> dict[str, object]:
    """Read a real NSE_Central_Hub spot_equities .jsonl.gz file and emit a calibrated YAML."""
    with gzip.open(jsonl_gz_path, "rt", encoding="utf-8") as f:
        first_line = f.readline()
    rec = json.loads(first_line)["data"]
    symbol = str(rec.get("symbol", "UNKNOWN"))
    price_info = rec.get("priceInfo", {})
    raw_close = float(price_info.get("previousClose", price_info.get("lastPrice", 1000.0)))

    tick_size = 0.05
    prev_close = round(round(raw_close / tick_size) * tick_size, 2)
    lower_band = round(round((prev_close * 0.90) / tick_size) * tick_size, 2)
    upper_band = round(round((prev_close * 1.10) / tick_size) * tick_size, 2)

    cfg = {
        "simulation": {
            "name": f"{symbol.lower()}_real_nse_preopen",
            "seed": seed,
            "timezone": "Asia/Kolkata",
            "session_date": "2026-09-21",
            "ruleset": {"id": "nse_equity_preopen", "version": "1.0.0"},
            "random_closure": {
                "enabled": True,
                "fixed_time": None,
                "earliest": "09:08:00",
                "latest": "09:10:00",
            },
            "engine": {
                "event_queue_capacity": 1000000,
                "record_event_journal": True,
                "record_book_snapshots": True,
                "snapshot_interval_events": 1000,
            },
            "instruments": [
                {
                    "id": 1001,
                    "symbol": symbol,
                    "segment": "EQUITY",
                    "instrument_type": "EQUITY",
                    "tick_size": tick_size,
                    "lot_size": 1,
                    "previous_close": prev_close,
                    "adjusted_base_price": prev_close,
                    "lower_price_band": lower_band,
                    "upper_price_band": upper_band,
                    "preopen_eligible": True,
                }
            ],
            "data_generator": {
                "enabled": True,
                "mode": "synthetic",
                "order_count": 10000,
                "arrival_distribution": "poisson",
                "market_order_ratio": 0.15,
                "buy_order_ratio": 0.50,
                "price_distribution": "normal_reference",
                "cancellation_ratio": 0.10,
                "modification_ratio": 0.10,
            },
        }
    }

    out = Path(output_yaml_path)
    out.parent.mkdir(parents=True, exist_ok=True)
    with open(out, "w", encoding="utf-8") as f:
        yaml.safe_dump(cfg, f, sort_keys=False)
    return cfg
