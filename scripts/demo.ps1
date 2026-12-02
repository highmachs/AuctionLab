$ErrorActionPreference = 'Stop'

Write-Host "=== AuctionLab 10-Second End-to-End Demo ===" -ForegroundColor Cyan

$simOut = "outputs/simulations/demo_run"
if (Test-Path $simOut) { Remove-Item -LiteralPath $simOut -Recurse -Force }

Write-Host "`n[1/5] Running C++20 Simulation + Auto-Parquet Export..." -ForegroundColor Yellow
.\build\release\auctionlab.exe simulate --config configs/simulation/default.yaml --output $simOut
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "`n[2/5] Verifying Bit-Exact Deterministic Replay (SHA-256)..." -ForegroundColor Yellow
.\build\release\auctionlab.exe replay --input "$simOut/events.jsonl" --config configs/simulation/default.yaml --verify
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "`n[3/5] Auditing Equilibrium Tie-Breaks & Three-Stage Matching..." -ForegroundColor Yellow
.\build\release\auctionlab.exe explain --simulation $simOut
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "`n[4/5] Verifying Real NSE pre_open_FO IEP Conformance..." -ForegroundColor Yellow
uv run python -c "import json; from auctionlab.data.nse_adapter import verify_nse_preopen_equilibrium; print(json.dumps(verify_nse_preopen_equilibrium('data/raw/sample_preopen_fo.jsonl'), indent=2))"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "`n[5/5] Generating Interactive Plotly Auction Dashboard..." -ForegroundColor Yellow
$env:PYTHONPATH = "python"
uv run python -m auctionlab.reports.visualizer --sim-dir $simOut
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "`nDemo complete! Open '$simOut/auction_dashboard.html' in your browser." -ForegroundColor Green
