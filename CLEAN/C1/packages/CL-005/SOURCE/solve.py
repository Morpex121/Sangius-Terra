#!/usr/bin/env python3
"""CL-CL-005 solver -- central/1 contract.

Проверять ацикличный лес идентификаторов. Родитель списан однократно. Выходы плюс пыль равны входу в кг. Вернуть допустимость.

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
    roots = case.get("roots")
    cuts = case.get("cuts")
    if not isinstance(roots, dict) or not roots:
        raise ValueError("roots must be a non-empty object")
    if not isinstance(cuts, list):
        raise ValueError("cuts must be a list")
    mass = {}
    for name, kg in roots.items():
        if not isinstance(name, str) or not name:
            raise ValueError("identifiers must be non-empty strings")
        mass[name] = _num(kg, "roots")
        if mass[name] < 0:
            raise ValueError("root mass must be >= 0")
    used = set()
    for cut in cuts:
        if not isinstance(cut, list) or len(cut) != 3:
            raise ValueError("cut must be [parent, {child: kg}, dust_kg]")
        parent, children, dust = cut
        if not isinstance(parent, str) or not isinstance(children, dict):
            raise ValueError("cut has an invalid shape")
        dust = _num(dust, "dust")
        if parent not in mass or parent in used or dust < 0:
            return False
        used.add(parent)
        out = dust
        for child, kg in children.items():
            if not isinstance(child, str) or not child or child in mass:
                return False
            kg = _num(kg, "child")
            if kg < 0:
                return False
            mass[child] = kg
            out += kg
        tol = 1e-9 * max(1.0, abs(mass[parent]))
        if abs(out - mass[parent]) > tol:
            return False
    return True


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
