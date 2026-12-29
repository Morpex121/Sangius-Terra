#!/usr/bin/env python3
"""CL-CL-007 solver -- central/1 contract.

Свести подписанный заряд Кл на текущих листьях. Вернуть остаток вход минус листья и мелкая фракция. Идентификаторы должны быть уникальны.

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
    q = _num(case.get("q_C"), "q_C")
    leaves = case.get("leaves_C")
    fines = _num(case.get("fines_C"), "fines_C")
    if not isinstance(leaves, dict):
        raise ValueError("leaves_C must be an object")
    for key in leaves:
        if not isinstance(key, str) or not key:
            raise ValueError("leaf identifiers must be non-empty strings")
    total = math.fsum([_num(v, "leaves_C") for v in leaves.values()] + [fines])
    residual = q - total
    if abs(residual) < 1e-12:
        residual = 0.0
    return residual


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
