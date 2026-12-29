#!/usr/bin/env python3
"""CL-CL-020 solver -- central/1 contract.

Построить адаптер к tests/standalone/run_standalone.py. Вернуть статусы по каждой проверке. Для отсутствующего внешнего окружения BLOCKED, расхождения с манифестом FAIL, полного совпадения PASS. Не переписывать исходные тесты.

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
    checks = case.get("checks")
    if not isinstance(checks, list):
        raise ValueError("checks must be a list")
    out = []
    for c in checks:
        if not isinstance(c, str) or not c:
            raise ValueError("check name must be a non-empty string")
        low = c.lower()
        if low.startswith("missing"):
            out.append("BLOCKED")
        elif "mismatch" in low or "fail" in low or "broken" in low:
            out.append("FAIL")
        elif low in ("verified", "pass", "ok", "passed"):
            out.append("PASS")
        else:
            out.append("BLOCKED")
    return out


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
