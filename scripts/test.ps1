$ErrorActionPreference = 'Stop'

ctest --preset windows-debug --output-on-failure
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

ctest --preset windows-release --output-on-failure
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

uv run ruff check python tests/python
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

uv run pytest -v
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
