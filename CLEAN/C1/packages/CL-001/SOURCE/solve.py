#!/usr/bin/env python3
"""CL-001 candidate: CPU port of WaterSph FCore + minimal no-slip wall fix.

Contract central/1:
    solve(case: dict) -> [residual, sleep_to_volume]
    CLI: reads one JSON object from stdin, writes one JSON value to stdout.

The simulation is the standalone C++ port in SOURCE/sph_core_port.cpp
(compiled on first use into a cache directory; g++ is part of the lab image).
"""
from __future__ import annotations

import hashlib
import json
import math
import os
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
PORT_SRC = HERE / "sph_core_port.cpp"
if not PORT_SRC.is_file():  # when solve.py is copied alone into tasks/review/CL-001
    for cand in (HERE / "SOURCE" / "sph_core_port.cpp",
                 HERE.parent / "SOURCE" / "sph_core_port.cpp"):
        if cand.is_file():
            PORT_SRC = cand
            break


def _is_num(v) -> bool:
    return isinstance(v, (int, float)) and not isinstance(v, bool) and math.isfinite(float(v))


def validate(case: dict) -> None:
    """Reject non-numeric / non-physical states (contract: Нечисловые физические состояния отвергать)."""
    if not isinstance(case, dict):
        raise ValueError("case must be a JSON object")
    for key in ("side", "dx_cm", "volume_kg", "frames", "micro_cm_s"):
        if key in case and not _is_num(case[key]):
            raise ValueError(f"{key} must be a finite number")
    if int(case.get("side", 8)) <= 0:
        raise ValueError("side must be positive")
    if float(case.get("dx_cm", 2.0)) <= 0:
        raise ValueError("dx_cm must be positive")
    if int(case.get("frames", 600)) <= 0:
        raise ValueError("frames must be positive")
    if float(case.get("volume_kg", 4000.0)) < 0:
        raise ValueError("volume_kg must be non-negative")
    if float(case.get("micro_cm_s", 1.0)) <= 0:
        raise ValueError("micro_cm_s must be positive")
    basin = case.get("basin_cm")
    if basin is not None:
        if (not isinstance(basin, list) or len(basin) != 2
                or any(not isinstance(p, list) or len(p) != 3 for p in basin)
                or any(not _is_num(x) for p in basin for x in p)):
            raise ValueError("basin_cm must be [[x0,y0,z0],[x1,y1,z1]]")
        for a, b in zip(basin[0], basin[1]):
            if float(a) >= float(b):
                raise ValueError("basin_cm min must be < max on every axis")


def _binary() -> Path:
    src_hash = hashlib.sha256(PORT_SRC.read_bytes()).hexdigest()[:16]
    cache = Path(os.environ.get("CL001_CACHE", tempfile.gettempdir())) / f"cl001_sph_core_port_{src_hash}"
    if cache.is_file() and os.access(cache, os.X_OK):
        return cache
    tmp = cache.with_suffix(".tmp")
    subprocess.run(["g++", "-std=c++17", "-O2", "-ffp-contract=off", "-fno-fast-math",
                    str(PORT_SRC), "-o", str(tmp)], check=True, capture_output=True, text=True)
    os.replace(tmp, cache)
    return cache


def solve(case: dict) -> list[int]:
    validate(case)
    with tempfile.TemporaryDirectory() as td:
        case_path = Path(td) / "case.json"
        out_path = Path(td) / "out.json"
        case_path.write_text(json.dumps(case), encoding="utf-8")
        p = subprocess.run([str(_binary()), "--case", str(case_path), "--mode", "fix",
                            "--out", str(out_path)], capture_output=True, text=True, timeout=120)
        if p.returncode != 0:
            raise RuntimeError(f"port failed rc={p.returncode}: {p.stderr[-400:]}")
        out = json.loads(out_path.read_text(encoding="utf-8"))
    return [int(out["residual"]), int(out["sleep_to_volume"])]


def main() -> int:
    try:
        case = json.loads(sys.stdin.read())
        value = solve(case)
    except (ValueError, KeyError, TypeError, json.JSONDecodeError) as exc:
        print(f"invalid input: {exc}", file=sys.stderr)
        return 2
    print(json.dumps(value))
    return 0


if __name__ == "__main__":
    sys.exit(main())
