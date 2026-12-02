"""Python interface to the AuctionLab C++20 simulation engine."""

from __future__ import annotations

import os
from pathlib import Path
from typing import Any

if os.name == "nt" and os.path.isdir(r"C:\mingw64\bin"):
    os.add_dll_directory(r"C:\mingw64\bin")

from auctionlab.data.artifact_exporter import export_simulation_parquets
from auctionlab.engine import _auctionlab_core as _core


class Simulation:
    """High-level wrapper around C++ SimulationEngine."""

    def __init__(self, engine: _core.SimulationEngine) -> None:
        self._engine = engine
        self._last_result: Any = None

    @classmethod
    def from_config(
        cls,
        config_path: str | Path,
        ruleset_path: str | Path = "specifications/rules/nse_equity_preopen_v1.yaml",
    ) -> Simulation:
        engine = _core.create_engine_from_config(str(config_path), str(ruleset_path))
        return cls(engine)

    def run(self) -> Any:
        self._last_result = self._engine.run_synthetic()
        return self._last_result

    def export(self, output_dir: str | Path) -> None:
        if self._last_result is None:
            raise RuntimeError("Call run() before export()")
        self._engine.export_artifacts(str(output_dir), self._last_result)
        export_simulation_parquets(output_dir)
