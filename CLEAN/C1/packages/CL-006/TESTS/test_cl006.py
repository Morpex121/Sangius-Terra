#!/usr/bin/env python3
"""CL-CL-006 test suite: contract sample, edge cases, rejection, properties.

Run from the package root:  python3 -B TESTS/test_cl006.py
Uses only this package (no network, no UE).
"""
from __future__ import annotations

import importlib.util
import json
import math
import subprocess
import sys
import unittest
from pathlib import Path

PKG = Path(__file__).resolve().parent.parent
SOLVE = PKG / "SOURCE" / "solve.py"
EDGES = PKG / "TESTS" / "edges.json"


def _load():
    spec = importlib.util.spec_from_file_location(f"solve_006", SOLVE)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


SOLVER = _load()
SAMPLE = {'max_schema': 3, 'slots': [[8, 3, True], [9, 4, True]]}
EXPECTED = 'BLOCKED'
CASES = json.loads(EDGES.read_text(encoding="utf-8"))


def same(a, b):
    if isinstance(b, list):
        return isinstance(a, list) and len(a) == len(b) and all(same(x, y) for x, y in zip(a, b))
    if isinstance(b, bool):
        return isinstance(a, bool) and a == b
    if isinstance(b, (int, float)):
        return isinstance(a, (int, float)) and not isinstance(a, bool) and math.isclose(a, b, abs_tol=1e-9, rel_tol=1e-9)
    return type(a) is type(b) and a == b


def _cli(case):
    return subprocess.run([sys.executable, "-B", str(SOLVE)], input=json.dumps(case),
                          capture_output=True, text=True, timeout=30)


class Contract(unittest.TestCase):
    def test_sample_expected(self):
        p = _cli(SAMPLE)
        self.assertEqual(p.returncode, 0, p.stderr)
        self.assertTrue(same(json.loads(p.stdout), EXPECTED), p.stdout)

    def test_cli_matches_solve(self):
        for c in CASES:
            if c.get("expect_error"):
                continue
            p = _cli(c["case"])
            self.assertEqual(p.returncode, 0, (c["name"], p.stderr))
            self.assertTrue(same(json.loads(p.stdout), SOLVER.solve(c["case"])), c["name"])

    def test_deterministic(self):
        a = _cli(SAMPLE).stdout
        b = _cli(SAMPLE).stdout
        self.assertEqual(a, b)

    def test_input_not_mutated(self):
        import copy
        c = copy.deepcopy(CASES[0]["case"])
        before = json.dumps(c, sort_keys=True)
        SOLVER.solve(c)
        self.assertEqual(before, json.dumps(c, sort_keys=True))


class Edges(unittest.TestCase):
    def test_edges(self):
        for c in CASES:
            if c.get("expect_error"):
                continue
            with self.subTest(c["name"]):
                got = SOLVER.solve(c["case"])
                self.assertTrue(same(got, c["expect"]), f"{c['name']}: got {got!r} want {c['expect']!r}")


class Rejection(unittest.TestCase):
    def test_invalid_inputs(self):
        for c in CASES:
            if not c.get("expect_error"):
                continue
            with self.subTest(c["name"]):
                with self.assertRaises((ValueError, KeyError, TypeError)):
                    SOLVER.solve(c["case"])
                p = _cli(c["case"])
                self.assertEqual(p.returncode, 2, f"{c['name']}: rc={p.returncode}")
                self.assertTrue(p.stderr.strip(), c["name"])

    def test_non_object_rejected(self):
        for bad in ([], 3, "x", None):
            with self.assertRaises((ValueError, TypeError)):
                SOLVER.solve(bad)


class Properties(unittest.TestCase):
        def test_never_returns_future_schema(self):
            import random
            rnd = random.Random(13)
            for _ in range(50):
                ms = rnd.randint(0, 5)
                slots = [[rnd.randint(0, 20), rnd.randint(0, 8), rnd.random() < 0.7] for _ in range(4)]
                out = SOLVER.solve({"max_schema": ms, "slots": slots})
                valid = [(r, v) for r, v, ok in slots if ok]
                if not valid:
                    self.assertEqual(out, "BLOCKED")
                else:
                    rev, ver = max(valid)
                    self.assertEqual(out, "BLOCKED" if ver > ms else rev)


if __name__ == "__main__":
    unittest.main(verbosity=1)
