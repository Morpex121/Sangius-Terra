#!/usr/bin/env python3
"""CL-001 test suite: CPU port of WaterSph FCore + no-slip wall fix.

Run:  python3 -B TESTS/test_cl001.py        (from the package root)
Uses only the package's own SOURCE/ (no mirror, no UE, no network).
"""
from __future__ import annotations

import csv
import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

PKG = Path(__file__).resolve().parent.parent
SRC = PKG / "SOURCE"
CASE = SRC / "case.json"
BIN_CACHE = Path(os.environ.get("CL001_CACHE", tempfile.gettempdir()))


def build() -> Path:
    import hashlib
    h = hashlib.sha256((SRC / "sph_core_port.cpp").read_bytes()).hexdigest()[:16]
    out = BIN_CACHE / f"cl001_test_port_{h}"
    if not out.exists():
        subprocess.run(["g++", "-std=c++17", "-O2", "-ffp-contract=off", "-fno-fast-math",
                        str(SRC / "sph_core_port.cpp"), "-o", str(out)], check=True)
    return out


BIN = build()


def run(case: dict | Path, mode: str = "fix", extra: list[str] | None = None, trace: bool = False):
    with tempfile.TemporaryDirectory() as td:
        td = Path(td)
        if isinstance(case, Path):
            cp = case
        else:
            cp = td / "case.json"
            cp.write_text(json.dumps(case), encoding="utf-8")
        outp = td / "out.json"
        cmd = [str(BIN), "--case", str(cp), "--mode", mode, "--out", str(outp)]
        tr = td / "trace.csv"
        if trace:
            cmd += ["--trace", str(tr)]
        if extra:
            cmd += extra
        p = subprocess.run(cmd, capture_output=True, text=True, timeout=180)
        assert p.returncode == 0, p.stderr
        d = json.loads(outp.read_text())
        if trace:
            d["_trace"] = list(csv.DictReader(tr.open()))
        return d


def sample() -> dict:
    return json.loads(CASE.read_text())


class ReproduceUE(unittest.TestCase):
    """The port must reproduce the published UE evidence for Game.Water.SphSleepFullPath."""

    def test_baseline_matches_ue_evidence(self):
        d = run(sample(), "baseline")
        self.assertEqual(d["residual"], 40)
        self.assertEqual(d["sleep_to_volume"], 472)
        self.assertEqual(d["first_sleep_frame"], 78)
        self.assertEqual(d["max_substeps"], 7)
        self.assertAlmostEqual(d["max_speed_cm_s"], 150.004, delta=0.01)
        self.assertAlmostEqual(d["sleep_mass_kg"], 3.776, delta=1e-6)
        self.assertEqual(d["residual_reasons"], {"speed_above_micro": 40})

    def test_baseline_residual_is_wall_contact(self):
        d = run(sample(), "baseline")
        for x in d["residual_detail"]:
            on_wall = abs(abs(x["pos"][0]) - 98.0) < 1e-6 or abs(abs(x["pos"][1]) - 98.0) < 1e-6
            self.assertTrue(on_wall, x)
            self.assertAlmostEqual(x["pos"][2], 2.0, delta=1e-9)   # bed contact
            self.assertAlmostEqual(x["vel"][2], 0.0, delta=1e-12)  # supported
            self.assertGreater(x["speed"], 1.0)
            self.assertLess(x["speed"], 1.3)


class Contract(unittest.TestCase):
    def test_sample_expected(self):
        p = subprocess.run([sys.executable, "-B", str(SRC / "solve.py")],
                           input=CASE.read_text(), capture_output=True, text=True, timeout=60)
        self.assertEqual(p.returncode, 0, p.stderr)
        self.assertEqual(json.loads(p.stdout), [0, 512])

    def test_fix_result(self):
        d = run(sample(), "fix")
        self.assertEqual([d["residual"], d["sleep_to_volume"]], [0, 512])
        self.assertEqual(d["first_sleep_frame"], 78)
        self.assertEqual(d["max_substeps"], 7)
        self.assertAlmostEqual(d["max_speed_cm_s"], 150.004, delta=0.01)
        self.assertEqual(d["refusals"], 0)


class Invariants(unittest.TestCase):
    def test_mass_ledger(self):
        d = run(sample(), "fix")
        self.assertAlmostEqual(d["sleep_mass_kg"], 4.096, delta=1e-6)
        self.assertAlmostEqual(d["volume_mass_kg"] - (4000.0 + d["sleep_mass_kg"]), 0.0, delta=1e-6)
        self.assertAlmostEqual(d["mass_start_kg"], 4.096, delta=1e-6)

    def test_residual_momentum_and_symmetry(self):
        d = run(sample(), "fix")
        for c in d["residual_momentum_Ns"]:
            self.assertAlmostEqual(c, 0.0, delta=1e-12)
        # horizontal wall impulse cancels by symmetry
        self.assertAlmostEqual(d["wall_impulse_Ns"][0], 0.0, delta=1e-4)
        self.assertAlmostEqual(d["wall_impulse_Ns"][1], 0.0, delta=1e-4)
        self.assertLess(d["wall_impulse_Ns"][2], 0.0)

    def test_fix_is_minimal(self):
        """Nothing changes before the first wall-contact event (frame 122)."""
        b = run(sample(), "baseline", trace=True)["_trace"]
        f = run(sample(), "fix", trace=True)["_trace"]
        for i in range(0, 122):
            self.assertEqual(b[i]["n"], f[i]["n"], f"frame {i}")
            self.assertEqual(b[i]["vmax_cm_s"], f[i]["vmax_cm_s"], f"frame {i}")
        self.assertNotEqual(b[122]["n"], f[122]["n"])

    def test_dissipated_energy_bounded_by_initial_potential(self):
        d = run(sample(), "fix")
        dissipated = d["bed_loss_J"] + d["wall_loss_J"] + d["sleep_loss_J"]
        self.assertGreater(dissipated, 0.0)
        self.assertLessEqual(dissipated, d["initial_potential_J"] + 1e-9)


class Robustness(unittest.TestCase):
    def test_order_independence(self):
        for seed in (1, 2, 3, 5, 8):
            d = run(sample(), "fix", ["--shuffle", str(seed)])
            self.assertEqual([d["residual"], d["sleep_to_volume"]], [0, 512], f"seed {seed}")
            self.assertAlmostEqual(d["sleep_mass_kg"], 4.096, delta=1e-6)

    def test_dt_independence(self):
        for dt in (1 / 30, 1 / 60, 1 / 120):
            frames = round(600 * (1 / 60) / dt)  # same 10 s of simulated time
            d = run(sample(), "fix", ["--dt", repr(dt), "--frames", str(frames)])
            self.assertEqual(d["residual"], 0, f"dt {dt}")
            self.assertEqual(d["sleep_to_volume"], 512, f"dt {dt}")

    def test_other_sizes(self):
        for side in (4, 6):
            case = dict(sample(), side=side)
            d = run(case, "fix")
            n = side ** 3
            self.assertEqual([d["residual"], d["sleep_to_volume"]], [0, n], f"side {side}")
            self.assertAlmostEqual(d["volume_mass_kg"], 4000.0 + n * 0.008, delta=1e-5)

    def test_smaller_basin(self):
        case = dict(sample(), basin_cm=[[-40, -40, 0], [40, 40, 60]])
        d = run(case, "fix")
        self.assertEqual(d["residual"], 0)
        self.assertEqual(d["sleep_to_volume"], 512)

    def test_negative_inputs_rejected(self):
        bad = [
            dict(sample(), side=0),
            dict(sample(), dx_cm=-1),
            dict(sample(), frames=0),
            dict(sample(), basin_cm=[[0, 0, 0], [-1, 1, 1]]),
            dict(sample(), micro_cm_s=0),
            dict(sample(), side="eight"),
            dict(sample(), volume_kg=None),
        ]
        for case in bad:
            p = subprocess.run([sys.executable, "-B", str(SRC / "solve.py")],
                               input=json.dumps(case), capture_output=True, text=True, timeout=60)
            self.assertEqual(p.returncode, 2, case)
            self.assertIn("invalid input", p.stderr)

    def test_non_numeric_float_rejected(self):
        txt = CASE.read_text().replace('"side": 8', '"side": NaN')
        p = subprocess.run([sys.executable, "-B", str(SRC / "solve.py")],
                           input=txt, capture_output=True, text=True, timeout=60)
        self.assertEqual(p.returncode, 2)


class Mutations(unittest.TestCase):
    """Mutations of the fix must be detected by this suite (not by the single sample)."""

    def test_m0_no_fix_detected(self):
        d = run(sample(), "baseline")
        self.assertNotEqual([d["residual"], d["sleep_to_volume"]], [0, 512])

    def test_m1_x_walls_only_detected(self):
        d = run(sample(), "variant2")
        self.assertNotEqual([d["residual"], d["sleep_to_volume"]], [0, 512])

    def test_m2_over_damped_detected_by_minimality(self):
        d = run(sample(), "variant3")
        self.assertEqual([d["residual"], d["sleep_to_volume"]], [0, 512])  # sample alone cannot see it
        b = run(sample(), "baseline", trace=True)["_trace"]
        v = run(sample(), "variant3", trace=True)["_trace"]
        diverged = next(i for i in range(600)
                        if b[i]["vmax_cm_s"] != v[i]["vmax_cm_s"] or b[i]["n"] != v[i]["n"])
        self.assertLess(diverged, 122)  # the minimality test catches it


if __name__ == "__main__":
    unittest.main(verbosity=2)
