ctest --preset windows-release --output-on-failure
uv run ruff check python tests/python
uv run pytest -v
