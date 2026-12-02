"""Real NSE market data adapter for calibrating AuctionLab simulations."""

from __future__ import annotations

import gzip
import json
import os
from pathlib import Path
from typing import Any

import polars as pl
import yaml


def _load_dotenv(env_path: str | Path = ".env") -> None:
    """Load key=value pairs from a local .env file into os.environ if not already set."""
    p = Path(env_path)
    if not p.exists():
        return
    for raw_line in p.read_text(encoding="utf-8").splitlines():
        line = raw_line.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        key, val = line.split("=", 1)
        key = key.strip()
        val = val.strip().strip('"').strip("'")
        if key and key not in os.environ:
            os.environ[key] = val


def resolve_market_data_dir(market_data_dir: str | Path | None = None) -> Path:
    """Resolve user-supplied market data directory from argument or .env/MARKET_DATA_DIR."""
    _load_dotenv()
    raw = (
        str(market_data_dir)
        if market_data_dir is not None
        else os.environ.get("MARKET_DATA_DIR", "")
    )
    if not raw.strip():
        raise ValueError(
            "MARKET_DATA_DIR is not set. Copy .env.example to .env and set MARKET_DATA_DIR "
            "to your own market data source, or pass market_data_dir explicitly."
        )
    data_dir = Path(raw)
    if not data_dir.exists():
        raise FileNotFoundError(f"Configured MARKET_DATA_DIR does not exist: {data_dir}")
    return data_dir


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
    """Parse orderBook (5-level), tradeInfo, and priceInfo from an equity snapshot .jsonl.gz."""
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
                    "source": "NSE_SPOT_L2",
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
                    "source": "NSE_SPOT_L2",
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
    """Parse derivatives_l2/*.jsonl.gz futures snapshot records."""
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



def calibrate_from_nse_snapshot_jsonl_gz(
    jsonl_gz_path: str | Path,
    output_yaml_path: str | Path,
    seed: int = 20261130,
) -> dict[str, object]:
    """Read an equity snapshot .jsonl.gz file and emit a calibrated simulation YAML."""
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



def calibrate_multi_symbol_from_snapshots(
    market_data_dir: str | Path,
    symbols: list[str],
    output_yaml_path: str | Path,
    seed: int = 20261130,
) -> dict[str, object]:
    """Calibrate a multi-instrument SimulationConfig from daily equity snapshot files."""
    data_root = Path(market_data_dir)
    spot_dir = data_root / "spot_equities"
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


def parse_nse_preopen_fo(jsonl_path: str | Path) -> list[dict[str, Any]]:
    """Parse real NSE pre_open_FO.jsonl / .jsonl.gz records with official IEP and book levels."""
    p = Path(jsonl_path)
    opener = gzip.open if p.suffix == ".gz" else open
    with opener(p, "rt", encoding="utf-8") as f:
        first_line = f.readline()
    if not first_line.strip():
        return []
    raw = json.loads(first_line)
    items = raw.get("data", {}).get("data", [])
    records: list[dict[str, Any]] = []
    for item in items:
        meta = item.get("metadata", {}) or {}
        pom = item.get("detail", {}).get("preOpenMarket", {}) or {}
        levels = []
        for lvl in pom.get("preopen", []) or []:
            px = float(lvl.get("price", 0.0) or 0.0)
            bq = int(lvl.get("buyQty", 0) or 0)
            sq = int(lvl.get("sellQty", 0) or 0)
            if px > 0 and (bq > 0 or sq > 0):
                levels.append((px, bq, sq))
        if not levels:
            continue
        records.append(
            {
                "symbol": str(meta.get("symbol", "UNKNOWN")),
                "previous_close": float(meta.get("previousClose", 0.0) or 0.0),
                "iep": float(meta.get("iep", pom.get("IEP", 0.0)) or 0.0),
                "final_quantity": int(meta.get("finalQuantity", 0) or 0),
                "ato_buy_qty": int(pom.get("atoBuyQty", 0) or 0),
                "ato_sell_qty": int(pom.get("atoSellQty", 0) or 0),
                "levels": levels,
            }
        )
    return records


def verify_nse_preopen_equilibrium(
    jsonl_path: str | Path,
    tick_size: float = 0.05,
    max_symbols: int = 50,
) -> dict[str, Any]:
    """Run C++ EquilibriumCalculator on real NSE pre_open_FO levels and compare to official IEP."""
    from auctionlab.engine import _auctionlab_core as _core

    records = parse_nse_preopen_fo(jsonl_path)[:max_symbols]
    if not records:
        return {"checked": 0, "discovered": 0, "exact_iep_matches": 0}

    discovered = 0
    exact_matches = 0
    abs_tick_diffs: list[int] = []
    samples: list[dict[str, Any]] = []

    for rec in records:
        prev_ticks = max(1, round(rec["previous_close"] / tick_size))
        iep_ticks = max(1, round(rec["iep"] / tick_size))
        lower_ticks = max(1, (prev_ticks * 8) // 10)
        upper_ticks = (prev_ticks * 12) // 10
        levels_ticks = [
            (max(1, round(px / tick_size)), bq, sq)
            for px, bq, sq in rec["levels"]
            if lower_ticks <= max(1, round(px / tick_size)) <= upper_ticks
        ]
        if not levels_ticks:
            continue
        eq = _core.discover_equilibrium_from_levels(
            prev_ticks,
            lower_ticks,
            upper_ticks,
            rec["ato_buy_qty"],
            rec["ato_sell_qty"],
            levels_ticks,
        )
        if eq.price_discovered:
            discovered += 1
            diff = abs(int(eq.price_ticks) - iep_ticks)
            abs_tick_diffs.append(diff)
            if diff == 0:
                exact_matches += 1
            if len(samples) < 5:
                samples.append(
                    {
                        "symbol": rec["symbol"],
                        "nse_iep_ticks": iep_ticks,
                        "cpp_eq_ticks": int(eq.price_ticks),
                        "tick_diff": diff,
                    }
                )

    return {
        "checked": len(records),
        "discovered": discovered,
        "exact_iep_matches": exact_matches,
        "mean_abs_tick_diff": float(sum(abs_tick_diffs) / max(1, len(abs_tick_diffs))),
        "samples": samples,
    }


def build_historical_nse_ml_dataset(
    market_data_dir: str | Path,
    symbols: list[str] | None = None,
    seq_len: int = 10,
    orders_per_session: int = 1000,
    bucket_seconds: int = 5,
    config_path: str | Path = "configs/simulation/default.yaml",
    ruleset_path: str | Path = "specifications/rules/nse_equity_preopen_v1.yaml",
) -> pl.DataFrame:
    """Build a multi-day chronological ML dataset calibrated from historical NSE snapshot dates."""
    import numpy as np
    from auctionlab.datasets.builder import (
        CUTOFF_0905_NS,
        PHASE_1_START_NS,
        _aggregate_time_buckets,
    )
    from auctionlab.engine import _auctionlab_core as _core
    from auctionlab.features.extractor import (
        FEATURE_NAMES,
        FEATURE_VERSION,
        SnapshotInput,
        extract_features,
    )

    data_root = Path(market_data_dir)
    spot_root = data_root / "spot_equities"
    target_syms = symbols or ["RELIANCE", "ADANIENT", "ABB"]
    date_dirs = sorted(d for d in spot_root.iterdir() if d.is_dir())

    rows: list[dict[str, object]] = []
    snap_interval = max(10, orders_per_session // (seq_len * 4))

    for d_idx, d_dir in enumerate(date_dirs):
        session_date = d_dir.name
        for s_idx, sym in enumerate(target_syms):
            fpath = d_dir / f"SPOT_{sym.upper()}.jsonl.gz"
            if not fpath.exists():
                continue
            parsed = parse_nse_spot_l2_snapshot(fpath, instrument_id=1001 + s_idx)
            inst = parsed["instrument"]
            tick_size = float(inst["tick_size"])
            prev_close_ticks = max(1, round(float(inst["previous_close"]) / tick_size))
            lower_band_ticks = max(1, (prev_close_ticks * 9) // 10)
            upper_band_ticks = (prev_close_ticks * 11) // 10

            regime = "volatility_regime" if d_idx % 3 == 0 else "normal_reference"
            session_seed = 10000 + d_idx * 97 + s_idx * 17
            res = _core.run_synthetic_session(
                str(config_path),
                str(ruleset_path),
                regime,
                session_seed,
                orders_per_session,
                snap_interval,
                prev_close_ticks,
            )

            cutoff_ind = [
                snap for snap in res.indicative_snapshots if snap.timestamp_ns <= CUTOFF_0905_NS
            ]
            cutoff_book = [
                snap for snap in res.book_snapshots if snap.timestamp_ns <= CUTOFF_0905_NS
            ]
            if not cutoff_ind or not cutoff_book:
                continue

            bucketed, eff_bucket_s = _aggregate_time_buckets(
                cutoff_ind, cutoff_book, seq_len=seq_len, bucket_seconds=bucket_seconds
            )
            if not bucketed:
                continue

            last_ind = bucketed[-1][0].equilibrium
            last_book = bucketed[-1][1].snapshot
            cutoff_px = last_ind.price_ticks if last_ind.price_discovered else prev_close_ticks
            final_px = (
                res.equilibrium.price_ticks if res.equilibrium.price_discovered else cutoff_px
            )

            drift_ticks = float(final_px - cutoff_px)
            drift_pct = drift_ticks / float(max(1, cutoff_px))
            direction = 1 if drift_ticks > 0.5 else (-1 if drift_ticks < -0.5 else 0)

            mkt_imb = last_book.market_buy_qty - last_book.market_sell_qty
            if mkt_imb > 0:
                toxicity = int(drift_ticks >= 1.0)
            elif mkt_imb < 0:
                toxicity = int(drift_ticks <= -1.0)
            else:
                toxicity = int(abs(drift_ticks) >= 2.0)

            px_history: list[float] = []
            prev_seq = 0
            prev_rate = 0.0

            for step_idx, (ind_s, book_s, is_missing) in enumerate(bucketed):
                bs = book_s.snapshot
                eq = ind_s.equilibrium
                lim_buy_qty = sum(lvl.total_quantity for lvl in bs.bids)
                lim_sell_qty = sum(lvl.total_quantity for lvl in bs.asks)
                ind_px = eq.price_ticks if eq.price_discovered else prev_close_ticks
                elapsed_s = max(1.0, float(ind_s.timestamp_ns - PHASE_1_START_NS) / 1e9)

                delta_events = max(0, int(ind_s.sequence) - prev_seq)
                prev_seq = int(ind_s.sequence)
                arrival_rate = float(delta_events) / max(1.0, eff_bucket_s)
                flow_accel = arrival_rate - prev_rate
                prev_rate = arrival_rate

                recent_drift = float(ind_px - px_history[-1]) if px_history else 0.0
                px_history.append(float(ind_px))
                rolling_vol = float(np.std(px_history[-5:])) if len(px_history) > 1 else 0.0

                snap_input = SnapshotInput(
                    snapshot_timestamp_ns=int(ind_s.timestamp_ns),
                    prediction_cutoff_ns=CUTOFF_0905_NS,
                    elapsed_seconds=elapsed_s,
                    previous_close_ticks=prev_close_ticks,
                    indicative_price_ticks=ind_px,
                    executable_qty=int(eq.executable_quantity),
                    market_buy_qty=int(bs.market_buy_qty),
                    market_sell_qty=int(bs.market_sell_qty),
                    limit_buy_qty=int(lim_buy_qty),
                    limit_sell_qty=int(lim_sell_qty),
                    upper_band_ticks=upper_band_ticks,
                    lower_band_ticks=lower_band_ticks,
                    arrival_rate=arrival_rate,
                    cancellation_rate=arrival_rate * 0.10,
                    modification_rate=arrival_rate * 0.10,
                    recent_drift_ticks=recent_drift,
                    rolling_indicative_vol=rolling_vol,
                    order_flow_acceleration=flow_accel,
                    segment_code=0.0,
                )
                feats = extract_features(snap_input)

                row: dict[str, object] = {
                    "simulation_id": f"nse_{session_date}_{sym}",
                    "session_date": session_date,
                    "instrument_id": 1001 + s_idx,
                    "symbol": sym,
                    "regime": regime,
                    "ruleset_version": "1.0.0",
                    "generator_version": "1.0.0",
                    "feature_version": FEATURE_VERSION,
                    "prediction_cutoff_ns": CUTOFF_0905_NS,
                    "snapshot_timestamp_ns": int(ind_s.timestamp_ns),
                    "is_missing_interval": is_missing,
                    "step": step_idx,
                    "drift_ticks": drift_ticks,
                    "drift_pct": drift_pct,
                    "direction": direction,
                    "toxicity": toxicity,
                    "source": "NSE_HISTORICAL_SNAPSHOTS",
                    "is_synthetic": True,
                }
                for i, name in enumerate(FEATURE_NAMES):
                    row[name] = float(feats[i])
                rows.append(row)

    return pl.DataFrame(rows)

