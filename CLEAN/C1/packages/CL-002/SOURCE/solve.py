#!/usr/bin/env python3
"""CL-CL-002 solver -- central/1 contract.

Воспроизвести переход резервуара в зёрна с лимитом мест. Одинаковый номер операции применяется один раз. Вернуть остаток кг.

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
    kg = _num(case.get("kg"), "kg")
    if kg < 0:
        raise ValueError("kg must be >= 0")
    ops = case.get("op_kg")
    if not isinstance(ops, list):
        raise ValueError("op_kg must be a list")
    seen = set()
    left = kg
    for item in ops:
        if not isinstance(item, list) or len(item) != 2:
            raise ValueError("op_kg entry must be [op_id, amount]")
        op_id, amount = item
        if isinstance(op_id, bool) or not isinstance(op_id, (int, str)):
            raise ValueError("op_id must be an integer or a string")
        if isinstance(op_id, str) and not op_id:
            raise ValueError("op_id must be non-empty")
        amount = _num(amount, "amount")
        if amount < 0:
            raise ValueError("amount must be >= 0")
        key = (type(op_id).__name__, op_id)
        if key in seen:
            continue
        seen.add(key)
        left = max(0.0, left - amount)
    return left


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
