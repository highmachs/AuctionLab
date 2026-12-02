$ErrorActionPreference = 'Stop'

cmake --preset windows-debug
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
cmake --build --preset windows-debug
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

cmake --preset windows-release
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
cmake --build --preset windows-release
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
