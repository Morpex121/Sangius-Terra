"""Golden-fixture and independent-reference tests for em_core (CPU only, Python).

Run:
  python -m unittest discover -s Game/docs/ELECTROMAGNETIC-MATTER-INTERACTION-RD-1/tests -v
"""
from __future__ import annotations

import sys
sys.dont_write_bytecode = True

import json
import math
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
PKG = HERE.parent
sys.path.insert(0, str(PKG / "scripts"))
import em_core as em  # noqa: E402

GOLDEN = json.loads((HERE / "fixtures" / "golden.json").read_text(encoding="utf-8"))


class GoldenFixtureTests(unittest.TestCase):
    def test_coulomb_golden(self):
        g = GOLDEN["coulomb"]
        E = em.coulomb_E(g["q_C"], [g["r_m"], 0.0, 0.0])
        self.assertLess(abs(E[0] - g["E_V_per_m"]) / g["E_V_per_m"], 1e-12)
        flux = em.gauss_flux(g["q_C"], 1.0)
        self.assertLess(abs(flux - g["flux_C_per_eps0"]) / g["flux_C_per_eps0"], 1e-8)

    def test_layered_resistance_golden(self):
        g = GOLDEN["layered"]
        res = em.exp_E02()
        self.assertLess(abs(res["metrics"]["I_num_A"] - g["I_A"]) / g["I_A"], 1e-10)

    def test_rc_golden(self):
        g = GOLDEN["rc_step"]
        c = em.MNACircuit(3)
        c.V(1, 0, g["Vs_V"]); c.R(1, 2, g["R_ohm"]); c.C(2, 0, g["C_F"])
        steps = 200
        dt = g["t_s"] / steps
        Vh = em.run_mna(c, dt, steps, method="trap")
        self.assertLess(abs(Vh[-1, 2] - g["Vc_V"]) / g["Vc_V"], 1e-3)

    def test_joule_rod_golden(self):
        g = GOLDEN["joule_rod"]
        res = em.exp_E04()
        self.assertLess(abs(res["metrics"]["dT_num"] - g["dT_K"]), 1e-10)

    def test_boris_golden(self):
        g = GOLDEN["boris"]
        res = em.exp_E06()
        self.assertLess(res["metrics"]["radius_rel"], 1e-2)
        self.assertLess(res["metrics"]["boris_energy_drift"], 1e-10)

    def test_mutual_golden(self):
        g = GOLDEN["mutual"]
        res = em.exp_E07()
        M = res["metrics"]["M12"]
        self.assertLess(abs(M - g["M_H"]) / g["M_H"], 1e-3)
        self.assertLess(res["metrics"]["reciprocity_rel"], 1e-10)

    def test_hartmann_golden(self):
        g = GOLDEN["hartmann"]
        res = em.exp_E11()
        self.assertLess(abs(res["metrics"]["Ha"] - g["Ha"]) / g["Ha"], 1e-12)

    def test_nernst_planck_flux_golden(self):
        g = GOLDEN["nernst_planck"]
        res = em.exp_E09()
        J = res["metrics"]["np_J_num"]
        self.assertLess(abs(J - g["J_mol_per_m2s"]) / abs(g["J_mol_per_m2s"]), 1e-3)


class FrozenCriteriaTests(unittest.TestCase):
    def _assert_exp_ok(self, eid):
        r = getattr(em, f"exp_{eid}")()
        bad = [c["name"] for c in r["checks"] if not c["ok"]]
        self.assertEqual(bad, [], f"{eid} failed checks: {bad}")

    def test_e01_to_e12(self):
        for n in range(1, 13):
            self._assert_exp_ok(f"E{n:02d}")

    def test_e14_e15(self):
        self._assert_exp_ok("E14")
        self._assert_exp_ok("E15")

    def test_e13_adaptive(self):
        self._assert_exp_ok("E13")

    def test_negative_controls_all_safe(self):
        r = em.exp_E15()
        self.assertGreaterEqual(len(r["controls"]), 10)
        for c in r["controls"]:
            self.assertTrue(c["ok"], c)
            self.assertTrue(c["state_unchanged"], c)

    def test_mutants_killed(self):
        self.assertGreaterEqual(len(em.MUTANTS), 12)
        for m in em.MUTANTS:
            r = getattr(em, f"exp_{m['exp']}")({m["flag"]: True})
            failed = [c["name"] for c in r["checks"] if not c["ok"]]
            self.assertGreater(len(failed), 0, f"mutant {m['id']} survived")


if __name__ == "__main__":
    unittest.main()
