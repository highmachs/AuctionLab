"""Interactive Plotly HTML visualizer for AuctionLab simulation artifacts."""

from __future__ import annotations

import argparse
import json
from pathlib import Path

import plotly.graph_objects as go
import polars as pl
from plotly.subplots import make_subplots


def generate_auction_dashboard(
    sim_dir: str | Path,
    output_html: str | Path | None = None,
) -> Path:
    """Build a 4-panel interactive Plotly HTML dashboard from a simulation artifact directory."""
    sdir = Path(sim_dir)
    eq = json.loads((sdir / "equilibrium.json").read_text(encoding="utf-8"))
    metrics = json.loads((sdir / "metrics.json").read_text(encoding="utf-8"))
    meta = json.loads((sdir / "metadata.json").read_text(encoding="utf-8"))

    ind_df = (
        pl.read_parquet(sdir / "indicative_price_snapshots.parquet")
        if (sdir / "indicative_price_snapshots.parquet").exists()
        else pl.DataFrame()
    )
    book_df = (
        pl.read_parquet(sdir / "order_book_snapshots.parquet")
        if (sdir / "order_book_snapshots.parquet").exists()
        else pl.DataFrame()
    )

    fig = make_subplots(
        rows=2,
        cols=2,
        subplot_titles=(
            "Demand D(P) vs Supply S(P) & Executable Volume",
            "Indicative Price Trajectory",
            "Top-of-Book Bid / Ask Evolution",
            "Three-Stage Matching Breakdown",
        ),
    )

    candidates = eq.get("candidates", [])
    if candidates:
        prices = [c["price_ticks"] for c in candidates]
        demand = [c["demand"] for c in candidates]
        supply = [c["supply"] for c in candidates]
        exec_vol = [c["executable_volume"] for c in candidates]
        fig.add_trace(
            go.Scatter(x=prices, y=demand, mode="lines", name="Demand D(P)"),
            row=1,
            col=1,
        )
        fig.add_trace(
            go.Scatter(x=prices, y=supply, mode="lines", name="Supply S(P)"),
            row=1,
            col=1,
        )
        fig.add_trace(
            go.Bar(x=prices, y=exec_vol, name="Executable V(P)", opacity=0.45),
            row=1,
            col=1,
        )
        if eq.get("price_discovered"):
            p_star = eq["price_ticks"]
            fig.add_vline(
                x=p_star,
                line_dash="dash",
                line_color="#00e5ff",
                annotation_text=f"P*={p_star}",
                row=1,
                col=1,
            )

    if len(ind_df) > 0:
        disc = ind_df.filter(pl.col("price_discovered"))
        if len(disc) > 0:
            fig.add_trace(
                go.Scatter(
                    x=disc["sequence"].to_list(),
                    y=disc["price_ticks"].to_list(),
                    mode="lines+markers",
                    name="Indicative P*",
                ),
                row=1,
                col=2,
            )

    if len(book_df) > 0:
        valid_b = book_df.filter(pl.col("best_bid_ticks") > 0)
        valid_a = book_df.filter(pl.col("best_ask_ticks") > 0)
        if len(valid_b) > 0:
            fig.add_trace(
                go.Scatter(
                    x=valid_b["sequence"].to_list(),
                    y=valid_b["best_bid_ticks"].to_list(),
                    mode="lines",
                    name="Best Bid",
                ),
                row=2,
                col=1,
            )
        if len(valid_a) > 0:
            fig.add_trace(
                go.Scatter(
                    x=valid_a["sequence"].to_list(),
                    y=valid_a["best_ask_ticks"].to_list(),
                    mode="lines",
                    name="Best Ask",
                ),
                row=2,
                col=1,
            )

    fig.add_trace(
        go.Bar(
            x=["Stage 1 (Mkt-Mkt)", "Stage 2 (Mkt-Lim)", "Stage 3 (Lim-Lim)"],
            y=[
                metrics.get("stage1_qty", 0),
                metrics.get("stage2_qty", 0),
                metrics.get("stage3_qty", 0),
            ],
            name="Matched Qty",
            marker_color=["#00e5ff", "#7c4dff", "#00e676"],
        ),
        row=2,
        col=2,
    )

    fig.update_layout(
        template="plotly_dark",
        title=(
            f"AuctionLab Dashboard — {meta.get('name', 'simulation')} "
            f"(Equilibrium={eq.get('price_ticks', 0)} ticks, "
            f"Trades={metrics.get('trade_count', 0)})"
        ),
        height=760,
    )

    target = Path(output_html) if output_html is not None else (sdir / "auction_dashboard.html")
    target.parent.mkdir(parents=True, exist_ok=True)
    fig.write_html(str(target))
    return target


def main() -> None:
    parser = argparse.ArgumentParser(description="Generate AuctionLab Plotly HTML dashboard")
    parser.add_argument("--sim-dir", required=True, help="Simulation artifact directory")
    parser.add_argument("--output", default=None, help="Output HTML path")
    args = parser.parse_args()
    out = generate_auction_dashboard(args.sim_dir, args.output)
    print(json.dumps({"status": "ok", "dashboard_html": str(out)}))


if __name__ == "__main__":
    main()
