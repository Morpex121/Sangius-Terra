#!/usr/bin/env python3
"""CL-CL-012 solver -- central/1 contract.

Вернуть доступную кинетическую энергию в Дж после Gc·A и потерь, либо REJECT при дефиците. A задана в конвенции одной плоскости трещины.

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
    paid = _num(case.get("paid_J"), "paid_J")
    gc = _num(case.get("Gc"), "Gc")
    a = _num(case.get("A_m2"), "A_m2")
    loss = _num(case.get("loss_J"), "loss_J")
    if paid < 0 or gc < 0 or a < 0 or loss < 0:
        raise ValueError("paid_J, Gc, A_m2, loss_J must be >= 0")
    left = paid - gc * a - loss
    if left < -1e-12:
        return "REJECT"
    return max(0.0, left)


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
