"""Real NSE market data adapter for calibrating AuctionLab simulations."""

from __future__ import annotations

import gzip
import json
from pathlib import Path
from typing import Any

import polars as pl
import yaml


def _align_tick(price: float, tick_size: float) -> float:
    if tick_size <= 0:
        tick_size = 0.05
    return round(round(price / tick_size) * tick_size, 4)


def _extract_spot_instrument_record(
    rec: dict[str, Any],
    instrument_id: int = 1001,
) -> dict[str, Any]:
    symbol = str(rec.get("symbol", "UNKNOWN"))
    price_info = rec.get("priceInfo", {}) or {}
    order_book = rec.get("orderBook", {}) or {}
    meta_data = rec.get("metaData", {}) or {}

    tick_size = float(price_info.get("tickSize", 0.05) or 0.05)
    raw_close = float(
        price_info.get("previousClose")
        or meta_data.get("previousClose")
        or order_book.get("lastPrice")
        or price_info.get("lastPrice")
        or 1000.0
    )
    prev_close = _align_tick(raw_close, tick_size)
    lower_band = _align_tick(prev_close * 0.90, tick_size)
    upper_band = _align_tick(prev_close * 1.10, tick_size)

    return {
        "id": instrument_id,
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


def parse_nse_spot_l2_snapshot(
    jsonl_gz_path: str | Path,
    instrument_id: int = 1001,
    base_timestamp_ns: int = 9 * 3600 * 1_000_000_000,
) -> dict[str, Any]:
    """Parse orderBook (5-level), tradeInfo, and priceInfo from NSE_Central_Hub spot_equities."""
    selected_rec: dict[str, Any] | None = None
    with gzip.open(jsonl_gz_path, "rt", encoding="utf-8") as f:
        for line in f:
            if not line.strip():
                continue
            parsed = json.loads(line)
            data = parsed.get("data", parsed)
            if selected_rec is None:
                selected_rec = data
            ob = data.get("orderBook", {}) or {}
            if float(ob.get("buyPrice1", 0) or 0) > 0 or float(ob.get("sellPrice1", 0) or 0) > 0:
                selected_rec = data
                break

    if selected_rec is None:
        raise ValueError(f"Empty spot_equities file: {jsonl_gz_path}")

    inst = _extract_spot_instrument_record(selected_rec, instrument_id=instrument_id)
    tick_size = float(inst["tick_size"])
    ob = selected_rec.get("orderBook", {}) or {}
    trade_info = selected_rec.get("tradeInfo", {}) or {}
    price_info = selected_rec.get("priceInfo", {}) or {}

    events: list[dict[str, Any]] = []
    seq = 1
    oid = 1
    for lvl in range(1, 6):
        bp = float(ob.get(f"buyPrice{lvl}", 0) or 0)
        bq = int(ob.get(f"buyQuantity{lvl}", 0) or 0)
        if bp > 0 and bq > 0:
            ticks = max(1, round(bp / tick_size))
            events.append(
                {
                    "event_id": seq,
                    "timestamp_ns": base_timestamp_ns + seq * 1_000_000,
                    "sequence": seq,
                    "type": "ORDER_SUBMIT",
                    "instrument_id": instrument_id,
                    "source": "NSE_CENTRAL_HUB_SPOT_L2",
                    "payload": {
                        "order_id": oid,
                        "participant_id": 100 + lvl,
                        "side": "BUY",
                        "order_type": "LIMIT",
                        "limit_price_ticks": ticks,
                        "quantity": bq,
                    },
                }
            )
            seq += 1
            oid += 1

        sp = float(ob.get(f"sellPrice{lvl}", 0) or 0)
        sq = int(ob.get(f"sellQuantity{lvl}", 0) or 0)
        if sp > 0 and sq > 0:
            ticks = max(1, round(sp / tick_size))
            events.append(
                {
                    "event_id": seq,
                    "timestamp_ns": base_timestamp_ns + seq * 1_000_000,
                    "sequence": seq,
                    "type": "ORDER_SUBMIT",
                    "instrument_id": instrument_id,
                    "source": "NSE_CENTRAL_HUB_SPOT_L2",
                    "payload": {
                        "order_id": oid,
                        "participant_id": 200 + lvl,
                        "side": "SELL",
                        "order_type": "LIMIT",
                        "limit_price_ticks": ticks,
                        "quantity": sq,
                    },
                }
            )
            seq += 1
            oid += 1

    return {
        "instrument": inst,
        "price_info": price_info,
        "trade_info": trade_info,
        "order_book_raw": ob,
        "events": events,
    }


def parse_nse_derivatives_l2(
    jsonl_gz_path: str | Path,
    instrument_id: int = 2001,
    max_records: int = 100,
) -> list[dict[str, Any]]:
    """Parse derivatives_l2/*.jsonl.gz futures records from NSE_Central_Hub."""
    records: list[dict[str, Any]] = []
    with gzip.open(jsonl_gz_path, "rt", encoding="utf-8") as f:
        for i, line in enumerate(f):
            if i >= max_records:
                break
            if not line.strip():
                continue
            row = json.loads(line)
            resp = row.get("data", {}).get("derivateResponse", [])
            if isinstance(resp, list):
                for item in resp:
                    if isinstance(item, dict):
                        records.append(
                            {
                                "timestamp": row.get("timestamp"),
                                "instrument_id": instrument_id,
                                "identifier": item.get("identifier", ""),
                                "instrument_type": item.get("instrumentType", ""),
                                "expiry_date": item.get("expiryDate", ""),
                                "last_price": float(item.get("lastPrice", 0.0) or 0.0),
                                "open_interest": float(item.get("openInterest", 0.0) or 0.0),
                                "volume": float(item.get("numberOfContractsTraded", 0.0) or 0.0),
                            }
                        )
    return records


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
    prev_close = _align_tick(last_close, tick_size)
    lower_band = _align_tick(prev_close * 0.90, tick_size)
    upper_band = _align_tick(prev_close * 1.10, tick_size)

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
    parsed = parse_nse_spot_l2_snapshot(jsonl_gz_path, instrument_id=1001)
    inst = parsed["instrument"]
    symbol = str(inst["symbol"])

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
            "instruments": [inst],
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


def calibrate_multi_symbol_from_nse_central_hub(
    data_lake_dir: str | Path,
    symbols: list[str],
    output_yaml_path: str | Path,
    seed: int = 20261130,
) -> dict[str, object]:
    """Calibrate a multi-instrument SimulationConfig from NSE_Central_Hub spot_equities."""
    lake = Path(data_lake_dir)
    spot_dir = lake / "spot_equities"
    instruments: list[dict[str, Any]] = []
    for idx, sym in enumerate(symbols):
        matches = sorted(spot_dir.rglob(f"SPOT_{sym.upper()}.jsonl.gz"))
        if not matches:
            continue
        parsed = parse_nse_spot_l2_snapshot(matches[0], instrument_id=1001 + idx)
        instruments.append(parsed["instrument"])

    if not instruments:
        raise FileNotFoundError(f"No matching SPOT_<SYMBOL>.jsonl.gz found in {spot_dir}")

    cfg: dict[str, object] = {
        "simulation": {
            "name": "nse_multi_symbol_preopen",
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
            "instruments": instruments,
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
