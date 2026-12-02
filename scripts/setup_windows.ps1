$ErrorActionPreference = 'Stop'

Write-Host "=== AuctionLab Windows Setup ===" -ForegroundColor Cyan

foreach ($tool in @("cmake", "ninja", "g++", "uv")) {
    $cmd = Get-Command $tool -ErrorAction SilentlyContinue
    if (-not $cmd) {
        Write-Error "Required tool '$tool' not found on PATH. Install it and re-run."
        exit 1
    }
    Write-Host "  [OK] $tool -> $($cmd.Source)"
}

Write-Host "`n[1/3] Installing Python environment (uv sync --extra dev)..." -ForegroundColor Yellow
uv sync --extra dev
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "`n[2/3] Configuring & building C++20 Release + pybind11..." -ForegroundColor Yellow
cmake --preset windows-release
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
cmake --build --preset windows-release
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "`n[3/3] Configuring & building C++20 Debug..." -ForegroundColor Yellow
cmake --preset windows-debug
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
cmake --build --preset windows-debug
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "`nSetup complete! Run '.\scripts\demo.ps1' or '.\scripts\test.ps1'." -ForegroundColor Green
