#!/usr/bin/env python3
"""CL-CL-006 solver -- central/1 contract.

Предложить выбор последней целой ревизии. Кортежи [ревизия, версия, валидность]. Для целой будущей версии вернуть BLOCKED без записи, иначе номер.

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
    max_schema = _int(case.get("max_schema"), "max_schema")
    if max_schema < 0:
        raise ValueError("max_schema must be >= 0")
    slots = case.get("slots")
    if not isinstance(slots, list):
        raise ValueError("slots must be a list")
    best = None
    for slot in slots:
        if not isinstance(slot, list) or len(slot) != 3:
            raise ValueError("slot must be [revision, version, valid]")
        rev = _int(slot[0], "revision")
        ver = _int(slot[1], "version")
        ok = slot[2]
        if not isinstance(ok, bool):
            raise ValueError("valid must be a boolean")
        if ok and (best is None or (rev, ver) > best):
            best = (rev, ver)
    if best is None:
        return "BLOCKED"
    rev, ver = best
    if ver > max_schema:
        return "BLOCKED"
    return rev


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
