#!/usr/bin/env python3
"""CL-CL-018 solver -- central/1 contract.

Для постоянных тока и сопротивления вернуть Дж за полные интервалы из сохранённого остатка и нового времени. Остаток не оплачивать заранее.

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
    i = _num(case.get("I"), "I")
    r = _num(case.get("R"), "R")
    if i < 0 or r < 0:
        raise ValueError("I and R must be >= 0")
    carry = _int(case.get("carry_ms"), "carry_ms")
    dt = _int(case.get("dt_ms"), "dt_ms")
    step = _int(case.get("step_ms"), "step_ms")
    if carry < 0 or dt < 0 or step <= 0:
        raise ValueError("carry_ms, dt_ms >= 0 and step_ms > 0 required")
    total = carry + dt
    n = total // step
    return n * (step / 1000.0) * i * i * r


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
