"""Clean, video-friendly CLI showcase for AuctionLab."""

from __future__ import annotations

import argparse
import shutil
import subprocess
import sys
import time
from pathlib import Path

from rich import box
from rich.console import Console
from rich.panel import Panel
from rich.rule import Rule
from rich.table import Table

ROOT = Path(__file__).resolve().parent.parent
console = Console()


def find_engine_binary() -> Path:
    """Locate the compiled C++20 auctionlab executable."""
    candidates = [
        ROOT / "build" / "release" / "auctionlab.exe",
        ROOT / "build" / "debug" / "auctionlab.exe",
        ROOT / "build" / "release" / "auctionlab",
        ROOT / "build" / "debug" / "auctionlab",
    ]
    for path in candidates:
        if path.exists():
            return path
    raise FileNotFoundError(
        "Compiled auctionlab binary not found. Run '.\\scripts\\build.ps1' first."
    )


def run_step(cmd: list[str], display_cmd: str, pause: float) -> str:
    """Print the exact command, execute it, and stream real output."""
    console.print(f"[bold cyan]$[/bold cyan] [white]{display_cmd}[/white]")
    proc = subprocess.run(
        cmd,
        cwd=ROOT,
        capture_output=True,
        text=True,
        check=False,
    )
    output = (proc.stdout or "").strip()
    if output:
        console.print(output, style="bright_black" if proc.returncode == 0 else "red")
    if proc.stderr and proc.stderr.strip():
        console.print(proc.stderr.strip(), style="yellow" if proc.returncode == 0 else "red")
    if proc.returncode != 0:
        raise RuntimeError(f"Command failed (exit {proc.returncode}): {display_cmd}")
    if pause > 0:
        time.sleep(pause)
    return output


def main() -> int:
    parser = argparse.ArgumentParser(description="AuctionLab full CLI showcase")
    parser.add_argument(
        "--pause",
        type=float,
        default=0.4,
        help="Seconds to pause between steps for video readability (default: 0.4)",
    )
    args = parser.parse_args()

    engine = find_engine_binary()
    rel_engine = str(engine.relative_to(ROOT))
    sim_dir = ROOT / "outputs" / "simulations" / "demo_video"
    if sim_dir.exists():
        shutil.rmtree(sim_dir)

    console.print(
        Panel.fit(
            "[bold white]AuctionLab[/bold white]  "
            "[cyan]C++20 NSE Pre-Open Call-Auction Simulator, SHA-256 Replay & Temporal ML[/cyan]\n"
            f"[dim]Engine binary: {rel_engine} | Python: {sys.version.split()[0]}[/dim]",
            border_style="cyan",
            padding=(0, 2),
        )
    )

    # 1. Simulation + Auto-Parquet Export
    console.print(
        Rule("[bold yellow]1. C++20 Call-Auction Simulation & Parquet Export[/bold yellow]")
    )
    sim_rel = "outputs/simulations/demo_video"
    run_step(
        [
            str(engine),
            "simulate",
            "--config",
            "configs/simulation/default.yaml",
            "--output",
            sim_rel,
        ],
        f"{rel_engine} simulate --config configs/simulation/default.yaml --output {sim_rel}",
        args.pause,
    )

    parquet_files = sorted(p.name for p in sim_dir.glob("*.parquet"))
    console.print(
        f"[green]Exported {len(parquet_files)} Parquet tables:[/green] {', '.join(parquet_files)}"
    )

    # 2. Deterministic SHA-256 Replay
    console.print(Rule("[bold yellow]2. Bit-Exact Deterministic Replay (SHA-256)[/bold yellow]"))
    run_step(
        [
            str(engine),
            "replay",
            "--input",
            f"{sim_rel}/events.jsonl",
            "--config",
            "configs/simulation/default.yaml",
            "--verify",
        ],
        (
            f"{rel_engine} replay --input {sim_rel}/events.jsonl "
            "--config configs/simulation/default.yaml --verify"
        ),
        args.pause,
    )

    # 3. Equilibrium Tie-Break Audit
    console.print(
        Rule("[bold yellow]3. Equilibrium Price Discovery & Tie-Break Audit[/bold yellow]")
    )
    run_step(
        [str(engine), "explain", "--simulation", sim_rel],
        f"{rel_engine} explain --simulation {sim_rel}",
        args.pause,
    )

    # 4. Real NSE pre_open_FO Conformance
    console.print(Rule("[bold yellow]4. Real NSE pre_open_FO IEP Conformance[/bold yellow]"))
    console.print(
        "[bold cyan]$[/bold cyan] "
        "[white]python -c \"verify_nse_preopen_equilibrium('data/raw/sample_preopen_fo.jsonl')\""
        "[/white]"
    )
    from auctionlab.data.nse_adapter import verify_nse_preopen_equilibrium

    nse_res = verify_nse_preopen_equilibrium(str(ROOT / "data" / "raw" / "sample_preopen_fo.jsonl"))
    table = Table(box=box.SIMPLE_HEAD, show_header=True, header_style="bold cyan")
    table.add_column("Symbol")
    table.add_column("NSE IEP (ticks)", justify="right")
    table.add_column("C++20 IEP (ticks)", justify="right")
    table.add_column("Tick Diff", justify="right")
    table.add_column("Status", justify="center")
    for s in nse_res["samples"]:
        status = (
            "[bold green]EXACT MATCH[/bold green]" if s["tick_diff"] == 0 else "[red]MISMATCH[/red]"
        )
        table.add_row(
            str(s["symbol"]),
            str(s["nse_iep_ticks"]),
            str(s["cpp_eq_ticks"]),
            str(s["tick_diff"]),
            status,
        )
    console.print(table)
    console.print(
        f"[green]Result:[/green] {nse_res['exact_iep_matches']}/{nse_res['discovered']} "
        f"exact IEP matches (mean_abs_tick_diff={nse_res['mean_abs_tick_diff']})"
    )
    if args.pause > 0:
        time.sleep(args.pause)

    # 5. Throughput Benchmark
    console.print(
        Rule("[bold yellow]5. C++20 Engine Throughput Benchmark (100k Orders)[/bold yellow]")
    )
    run_step(
        [str(engine), "benchmark", "--orders", "100000", "--seed", "42"],
        f"{rel_engine} benchmark --orders 100000 --seed 42",
        args.pause,
    )

    # 6. Interactive Dashboard
    console.print(Rule("[bold yellow]6. Interactive Plotly Auction Dashboard[/bold yellow]"))
    run_step(
        [sys.executable, "-m", "auctionlab.reports.visualizer", "--sim-dir", sim_rel],
        f"uv run python -m auctionlab.reports.visualizer --sim-dir {sim_rel}",
        args.pause,
    )

    summary = Table.grid(padding=(0, 2))
    summary.add_row(
        "[bold green]Simulation Artifacts:[/bold green]", str(sim_dir.relative_to(ROOT))
    )
    summary.add_row(
        "[bold green]Interactive Dashboard:[/bold green]", f"{sim_rel}/auction_dashboard.html"
    )
    summary.add_row(
        "[bold green]Unified CLI Commands:[/bold green]",
        "simulate | replay | explain | export-trades | benchmark | "
        "dataset | train | evaluate | predict",
    )
    console.print(
        Panel(summary, title="[bold green]Demo Complete[/bold green]", border_style="green")
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
