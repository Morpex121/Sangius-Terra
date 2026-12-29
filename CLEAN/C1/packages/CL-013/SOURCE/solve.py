#!/usr/bin/env python3
"""CL-CL-013 solver -- central/1 contract.

Для упорядоченных цен вернуть число оплаченных действий до первого отказа. До восстановления тратить запрещено. Префикс никогда не повторяется.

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
    budget = _num(case.get("budget"), "budget")
    costs = case.get("costs")
    ready = case.get("ready")
    if not isinstance(costs, list) or not isinstance(ready, bool):
        raise ValueError("costs must be a list and ready a boolean")
    if budget < 0:
        raise ValueError("budget must be >= 0")
    if not ready:
        return 0
    paid = 0
    left = budget
    for c in costs:
        c = _num(c, "cost")
        if c < 0:
            raise ValueError("cost must be >= 0")
        if c > left:
            break
        left -= c
        paid += 1
    return paid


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
