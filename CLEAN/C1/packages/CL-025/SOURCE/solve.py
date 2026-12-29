#!/usr/bin/env python3
"""CL-CL-025 solver -- central/1 contract.

Построить независимую оценку сходимости. При сетках h, h/2, h/4 вернуть порядок log2(abs((a−b)/(b−c))) для интеграла работы. При вырождении вернуть UNDEFINED.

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
    j = case.get("J")
    if not isinstance(j, list) or len(j) != 3:
        raise ValueError("J must be [h, h/2, h/4]")
    a = _num(j[0], "J")
    b = _num(j[1], "J")
    c = _num(j[2], "J")
    d1 = a - b
    d2 = b - c
    if d1 == 0.0 or d2 == 0.0:
        return "UNDEFINED"
    ratio = abs(d1) / abs(d2)
    if ratio <= 0.0:
        return "UNDEFINED"
    return math.log2(ratio)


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
