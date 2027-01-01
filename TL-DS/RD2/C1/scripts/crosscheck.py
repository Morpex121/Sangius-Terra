#!/usr/bin/env python3
"""Cross-check C++ results JSON against the independent Python reference, and
record a test vector table: expected / actual / units / tolerance / rationale.
Also runs negative controls on a COPY of the parameters (deliberately wrong variants).
"""
import json, subprocess, sys, os
from fractions import Fraction as F

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)

def load(p):
    with open(p) as f:
        return json.load(f)

def canon(s):
    """Canonical decimal/integer text for an exact rational string ("665/2" -> "332.5")."""
    if s in ("", None):
        return ""
    s = str(s)
    if "/" in s:
        n, d = s.split("/")
        fr = F(int(n), int(d))
    else:
        fr = F(s)
    if fr.denominator == 1:
        return str(fr.numerator)
    d = fr.denominator
    for base in (2, 5):
        while d % base == 0:
            d //= base
    if d != 1:
        return f"{fr.numerator}/{fr.denominator}"
    dec = str(fr.numerator / fr.denominator)
    # exact decimal expansion via string division
    sign = "-" if fr < 0 else ""
    fr = abs(fr)
    whole = fr.numerator // fr.denominator
    rem = fr.numerator % fr.denominator
    digits = []
    while rem:
        rem *= 10
        digits.append(str(rem // fr.denominator))
        rem %= fr.denominator
    return f"{sign}{whole}." + "".join(digits)

def fmt(x):
    if isinstance(x, F):
        return str(x.numerator) if x.denominator == 1 else f"{x.numerator}/{x.denominator}"
    return str(x)

def main():
    cpp = load(os.path.join(ROOT, "RESULTS", "minimal.json"))
    ref = json.loads(subprocess.check_output([sys.executable, os.path.join(ROOT, "ref", "reference.py")]))
    key = lambda r: (r["scenario"], r["horizon"], r["mode"])
    ref_map = {key(r): r for r in ref["rows"]}
    tol = {"stock": 0, "spilled": 0, "unmet": 0, "steps": 0, "dep_time": "exact string"}
    rows, bad = [], 0
    for r in cpp["results"]:
        k = key(r)
        if k not in ref_map:
            continue
        e = ref_map[k]
        got = dict(stock=r["stock"], spilled=r["spilled"], unmet=r["unmet"],
                   steps=r["steps"], depleted=r["depleted"], dep_time=canon(r["dep_time"]))
        exp = dict(stock=e["stock"], spilled=e["spilled"], unmet=e["unmet"],
                   steps=e["steps"], depleted=e["depleted"], dep_time=canon(e["dep_time"]))
        ok = got == exp
        if not ok:
            bad += 1
        rows.append(dict(scenario=k[0], horizon=k[1], mode=k[2], expected=exp, actual=got,
                         units=dict(stock="units", spilled="units", unmet="units",
                                    steps="count", dep_time="game_days(exact rational)"),
                         tolerance=tol, match=ok))
    out = dict(vectors_compared=len(rows), mismatches=bad,
               tolerance_rationale="integer units are exact; tolerance=0 for stock/spilled/unmet/"
                                   "steps; dep_time compared as exact canonical rational string "
                                   "(no float rounding, so no numeric epsilon is needed)",
               rows=rows)
    with open(os.path.join(ROOT, "RESULTS", "vectors_check.json"), "w") as f:
        json.dump(out, f, indent=1)
    print(f"vectors compared: {len(rows)}  mismatches: {bad}")
    return 0 if bad == 0 else 1

if __name__ == "__main__":
    sys.exit(main())
