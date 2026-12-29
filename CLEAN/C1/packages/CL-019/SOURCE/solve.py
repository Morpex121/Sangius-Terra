#!/usr/bin/env python3
"""CL-CL-019 solver -- central/1 contract.

Вернуть выталкивающую силу сферы по сегменту V = πh²(R−h/3), h ограничена диаметром, F=ρgV. Сравнить с используемой формой.

Contract: solve(case: dict) -> JSON value; CLI reads one JSON object from stdin
and writes one JSON value to stdout; invalid (non-numeric / non-physical) state
is rejected with exit code 2 and a message on stderr.
"""
from __future__ import annotations

import json
import math
import sys


def _num(v, name):
    if isinstance(v, bool) or not isinstance(v, (int, float)):
        raise ValueError(f"{name}: expected a finite number")
    x = float(v)
    if not math.isfinite(x):
        raise ValueError(f"{name}: non-finite number")
    return x


def _int(v, name):
    if isinstance(v, bool):
        raise ValueError(f"{name}: expected an integer")
    if isinstance(v, int):
        return int(v)
    if isinstance(v, float) and math.isfinite(v) and v.is_integer():
        return int(v)
    raise ValueError(f"{name}: expected an integer")


def _vec3(v, name):
    if not isinstance(v, list) or len(v) != 3:
        raise ValueError(f"{name}: expected [x, y, z]")
    return [_num(x, name) for x in v]


def solve(case):
    if not isinstance(case, dict):
        raise ValueError("case must be an object")
    r = _num(case.get("R"), "R")
    h = _num(case.get("h"), "h")
    rho = _num(case.get("rho"), "rho")
    g = _num(case.get("g"), "g")
    if r <= 0:
        raise ValueError("R must be > 0")
    if rho < 0 or g < 0:
        raise ValueError("rho and g must be >= 0")
    h = min(max(h, 0.0), 2.0 * r)
    v = math.pi * h * h * (r - h / 3.0)
    return rho * g * v


def _main():
    try:
        case = json.loads(sys.stdin.read())
    except Exception as exc:  # noqa: BLE001
        print(f"invalid input: {exc}", file=sys.stderr)
        return 2
    try:
        value = solve(case)
    except (ValueError, KeyError, TypeError) as exc:
        print(f"invalid input: {exc}", file=sys.stderr)
        return 2
    print(json.dumps(value))
    return 0


if __name__ == "__main__":
    sys.exit(_main())
