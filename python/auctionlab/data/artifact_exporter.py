"""Convert AuctionLab simulation JSON artifacts into typed Parquet files (PRD Section 20)."""

from __future__ import annotations

import argparse
import json
from pathlib import Path
from typing import Any

import polars as pl

ORDER_SCHEMA: dict[str, pl.DataType] = {
    "order_id": pl.UInt64,
    "participant_id": pl.UInt64,
    "instrument_id": pl.UInt64,
    "arrival_sequence": pl.UInt64,
    "timestamp_ns": pl.Int64,
    "side": pl.String,
    "type": pl.String,
    "limit_price_ticks": pl.Int64,
    "original_quantity": pl.Int64,
    "remaining_quantity": pl.Int64,
    "state": pl.String,
    "original_timestamp_ns": pl.Int64,
    "original_sequence": pl.UInt64,
    "locked": pl.Boolean,
    "converted_from_market": pl.Boolean,
}

TRADE_SCHEMA: dict[str, pl.DataType] = {
    "trade_id": pl.UInt64,
    "instrument_id": pl.UInt64,
    "buy_order_id": pl.UInt64,
    "sell_order_id": pl.UInt64,
    "buyer_id": pl.UInt64,
    "seller_id": pl.UInt64,
    "execution_price_ticks": pl.Int64,
    "quantity": pl.Int64,
    "execution_timestamp_ns": pl.Int64,
    "stage": pl.Int64,
}

TRANSFERRED_SCHEMA: dict[str, pl.DataType] = {
    "order_id": pl.UInt64,
    "participant_id": pl.UInt64,
    "instrument_id": pl.UInt64,
    "side": pl.String,
    "limit_price_ticks": pl.Int64,
    "remaining_quantity": pl.Int64,
    "original_timestamp_ns": pl.Int64,
    "original_sequence": pl.UInt64,
    "converted_from_market": pl.Boolean,
}

INDICATIVE_SCHEMA: dict[str, pl.DataType] = {
    "timestamp_ns": pl.Int64,
    "sequence": pl.UInt64,
    "instrument_id": pl.UInt64,
    "price_discovered": pl.Boolean,
    "price_ticks": pl.Int64,
    "executable_quantity": pl.Int64,
    "demand": pl.Int64,
    "supply": pl.Int64,
    "unmatched_buy": pl.Int64,
    "unmatched_sell": pl.Int64,
    "signed_imbalance": pl.Int64,
    "abs_imbalance": pl.Int64,
    "selection_reason": pl.String,
}

BOOK_SNAPSHOT_SCHEMA: dict[str, pl.DataType] = {
    "timestamp_ns": pl.Int64,
    "sequence": pl.UInt64,
    "instrument_id": pl.UInt64,
    "market_buy_qty": pl.Int64,
    "market_sell_qty": pl.Int64,
    "market_buy_count": pl.UInt64,
    "market_sell_count": pl.UInt64,
    "best_bid_ticks": pl.Int64,
    "best_ask_ticks": pl.Int64,
    "top_bid_qty": pl.Int64,
    "top_ask_qty": pl.Int64,
    "bid_levels": pl.UInt64,
    "ask_levels": pl.UInt64,
}


def _load_json_list(path: Path) -> list[dict[str, Any]]:
    if not path.exists():
        return []
    data = json.loads(path.read_text(encoding="utf-8"))
    return data if isinstance(data, list) else []


def _write_typed_parquet(
    rows: list[dict[str, Any]],
    schema: dict[str, pl.DataType],
    out_path: Path,
) -> Path:
    df = pl.DataFrame(rows, schema=schema) if rows else pl.DataFrame(schema=schema)
    df.write_parquet(out_path)
    return out_path


def export_trades_parquet(sim_dir: str | Path, out_path: str | Path | None = None) -> Path:
    """Export `<sim_dir>/trades.json` to `trades.parquet`."""
    sdir = Path(sim_dir)
    rows = _load_json_list(sdir / "trades.json")
    target = Path(out_path) if out_path is not None else (sdir / "trades.parquet")
    return _write_typed_parquet(rows, TRADE_SCHEMA, target)


def export_simulation_parquets(sim_dir: str | Path) -> dict[str, Path]:
    """Export all PRD Section 20 Parquet files for a simulation artifact directory."""
    sdir = Path(sim_dir)
    written: dict[str, Path] = {}

    written["orders_initial"] = _write_typed_parquet(
        _load_json_list(sdir / "orders_initial.json"),
        ORDER_SCHEMA,
        sdir / "orders_initial.parquet",
    )
    written["orders_final"] = _write_typed_parquet(
        _load_json_list(sdir / "orders_final.json"),
        ORDER_SCHEMA,
        sdir / "orders_final.parquet",
    )
    written["trades"] = export_trades_parquet(sdir)
    written["transferred_orders"] = _write_typed_parquet(
        _load_json_list(sdir / "transferred_orders.json"),
        TRANSFERRED_SCHEMA,
        sdir / "transferred_orders.parquet",
    )

    ind_rows: list[dict[str, Any]] = []
    for item in _load_json_list(sdir / "indicative_price_snapshots.json"):
        eq = item.get("equilibrium", {})
        ind_rows.append(
            {
                "timestamp_ns": int(item.get("timestamp_ns", 0)),
                "sequence": int(item.get("sequence", 0)),
                "instrument_id": int(item.get("instrument_id", 0)),
                "price_discovered": bool(eq.get("price_discovered", False)),
                "price_ticks": int(eq.get("price_ticks", 0)),
                "executable_quantity": int(eq.get("executable_quantity", 0)),
                "demand": int(eq.get("demand", 0)),
                "supply": int(eq.get("supply", 0)),
                "unmatched_buy": int(eq.get("unmatched_buy", 0)),
                "unmatched_sell": int(eq.get("unmatched_sell", 0)),
                "signed_imbalance": int(eq.get("signed_imbalance", 0)),
                "abs_imbalance": int(eq.get("abs_imbalance", 0)),
                "selection_reason": str(eq.get("selection_reason", "")),
            }
        )
    written["indicative_price_snapshots"] = _write_typed_parquet(
        ind_rows, INDICATIVE_SCHEMA, sdir / "indicative_price_snapshots.parquet"
    )

    book_rows: list[dict[str, Any]] = []
    for item in _load_json_list(sdir / "order_book_snapshots.json"):
        bids = item.get("bids", [])
        asks = item.get("asks", [])
        book_rows.append(
            {
                "timestamp_ns": int(item.get("timestamp_ns", 0)),
                "sequence": int(item.get("sequence", 0)),
                "instrument_id": int(item.get("instrument_id", 0)),
                "market_buy_qty": int(item.get("market_buy_qty", 0)),
                "market_sell_qty": int(item.get("market_sell_qty", 0)),
                "market_buy_count": int(item.get("market_buy_count", 0)),
                "market_sell_count": int(item.get("market_sell_count", 0)),
                "best_bid_ticks": int(bids[0]["price_ticks"]) if bids else 0,
                "best_ask_ticks": int(asks[0]["price_ticks"]) if asks else 0,
                "top_bid_qty": int(bids[0]["total_quantity"]) if bids else 0,
                "top_ask_qty": int(asks[0]["total_quantity"]) if asks else 0,
                "bid_levels": len(bids),
                "ask_levels": len(asks),
            }
        )
    written["order_book_snapshots"] = _write_typed_parquet(
        book_rows, BOOK_SNAPSHOT_SCHEMA, sdir / "order_book_snapshots.parquet"
    )

    return written


def main() -> None:
    parser = argparse.ArgumentParser(
        description="Export AuctionLab simulation artifacts to Parquet"
    )
    parser.add_argument("--sim-dir", required=True, help="Simulation artifact directory")
    parser.add_argument("--trades-only", action="store_true", help="Export only trades.parquet")
    args = parser.parse_args()

    if args.trades_only:
        out = export_trades_parquet(args.sim_dir)
        print(json.dumps({"status": "ok", "trades": str(out)}))
    else:
        written = export_simulation_parquets(args.sim_dir)
        print(json.dumps({"status": "ok", "files": {k: str(v) for k, v in written.items()}}))


if __name__ == "__main__":
    main()
