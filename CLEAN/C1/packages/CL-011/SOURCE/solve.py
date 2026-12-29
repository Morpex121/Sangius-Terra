#!/usr/bin/env python3
"""CL-CL-011 solver -- central/1 contract.

Для двух равных объёмов вернуть моли после симметричного обмена kΔt(n1−n2). Требовать 0 ≤ kΔt ≤ 0.5. Вести энергию донора.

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
    mol = case.get("mol")
    if not isinstance(mol, list) or len(mol) != 2:
        raise ValueError("mol must be [n1, n2]")
    n1 = _num(mol[0], "mol")
    n2 = _num(mol[1], "mol")
    kdt = _num(case.get("kdt"), "kdt")
    if not (0.0 <= kdt <= 0.5):
        raise ValueError("kdt must satisfy 0 <= kdt <= 0.5")
    d = kdt * (n1 - n2)
    return [n1 - d, n2 + d]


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
