#!/usr/bin/env python3
"""CL-CL-010 solver -- central/1 contract.

Для свободно опёртой балки с центральной нагрузкой вернуть коэффициент σ/σдоп(T), σ = FL/(4W). Сопоставить с выбранной осью сечения.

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
    n = _num(case.get("N"), "N")
    l = _num(case.get("L_m"), "L_m")
    w = _num(case.get("W_m3"), "W_m3")
    allow = _num(case.get("allow_Pa"), "allow_Pa")
    if l <= 0 or w <= 0 or allow <= 0:
        raise ValueError("L_m, W_m3 and allow_Pa must be > 0")
    sigma = abs(n) * l / (4.0 * w)
    return sigma / allow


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
