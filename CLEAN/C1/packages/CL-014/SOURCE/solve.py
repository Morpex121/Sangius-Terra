#!/usr/bin/env python3
"""CL-CL-014 solver -- central/1 contract.

Проверить ключ кэша [порядок ID, версия геометрии, фаза]. Вернуть возможность повторного использования при точном совпадении.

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
    old = case.get("old")
    new = case.get("new")
    for name, k in (("old", old), ("new", new)):
        if not isinstance(k, list) or len(k) != 3:
            raise ValueError(f"{name} must be [order, geometry_version, phase]")
        if not isinstance(k[0], list) or not k[0]:
            raise ValueError(f"{name}[0] must be a non-empty id list")
        for x in k[0]:
            if isinstance(x, bool) or not isinstance(x, (int, str)):
                raise ValueError(f"{name}[0] contains a non-identifier")
        _int(k[1], f"{name}[1]")
        if isinstance(k[2], bool) or not isinstance(k[2], (int, str)):
            raise ValueError(f"{name}[2] must be an integer or string phase")
    return bool(old == new)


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
