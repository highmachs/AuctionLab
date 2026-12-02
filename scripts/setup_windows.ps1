$ErrorActionPreference = 'Stop'

Write-Host "=== AuctionLab Windows Bootstrap ==="

$required = @("cmake", "ninja", "g++", "uv")
foreach ($tool in $required) {
    $cmd = Get-Command $tool -ErrorAction SilentlyContinue
    if (-not $cmd) {
        Write-Error "Required tool '$tool' was not found on PATH."
        exit 1
    }
    Write-Host "[OK] $tool -> $($cmd.Source)"
}

Write-Host "Installing Python dependencies via uv sync --extra dev..."
uv sync --extra dev
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "Configuring CMake windows-debug..."
cmake --preset windows-debug
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "Configuring CMake windows-release..."
cmake --preset windows-release
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "Bootstrap complete. Run scripts/build.ps1 and scripts/test.ps1 next."
