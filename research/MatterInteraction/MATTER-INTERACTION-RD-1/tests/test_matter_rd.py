"""Independent unit tests for the offline MATTER-INTERACTION-RD-1 prototype."""

from __future__ import annotations

import json
import math
import sys
import unittest
from pathlib import Path

PKG = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(PKG / "src"))

from matter_rd.active import hot_grid
from matter_rd.coarse import closure_rel, coarsen, make_fine_chain, refine, totals
from matter_rd.common import Refused, max_abs_diff
from matter_rd.gas import GasChain, GasVolume
from matter_rd.reaction import Q_CH4, Reactor, element_totals, mass_kg
from matter_rd.thermal import EnthalpyMaterial, OpenThermalBoundary, PhaseCV, analytic_cosine, conduction_1d_cn
from matter_rd.mutants import mutant_negative_mass_accept, mutant_stale_event_apply
from matter_rd.order import ArchivedChain, NaiveInplaceChain, initial_temps, make_orders


class MatterRDTests(unittest.TestCase):
    def test_e1_cosine_convergence(self) -> None:
        alpha = 1.0 / (1000.0 * 1000.0)
        errs = []
        for n in (64, 256):
            v = conduction_1d_cn(n, 1.0, 1.0, 1000.0, 1000.0, 1.0,
                                 lambda x: 300.0 + 50.0 * math.cos(math.pi * x), 10000.0, 400)
            dx = 1.0 / n
            oracle = [analytic_cosine((i + 0.5) * dx, 1.0, 10000.0, alpha) for i in range(n)]
            errs.append(math.sqrt(sum((a - b) ** 2 for a, b in zip(v, oracle)) / n) / 50.0)
            self.assertAlmostEqual(sum(v) / n, 300.0, places=9)
        self.assertLess(errs[1], 1e-4)
        self.assertGreater(math.log(errs[0] / errs[1]) / math.log(4.0), 1.8)

    def test_e3_phase_cycle(self) -> None:
        mat = EnthalpyMaterial(2217.0, 4217.0, 2067.0, 273.15, 373.15, 350016.0, 2350080.0)
        h0 = mat.cp_s * 250.0
        cv = PhaseCV(1.0, mat, H_J=h0)
        for _ in range(3000):
            cv.add_heat(1200.0)
        self.assertAlmostEqual(cv.latent_fusion_J / 350016.0, 1.0, places=9)
        self.assertAlmostEqual(cv.latent_vapor_J / 2350080.0, 1.0, places=9)
        t_peak, _, _ = cv.state()
        self.assertGreater(t_peak, 373.15)
        for _ in range(3000):
            cv.add_heat(-1200.0)
        self.assertAlmostEqual(cv.state()[0], 250.0, places=9)
        self.assertEqual(cv.state()[1], "Solid")
        self.assertAlmostEqual(cv.H_J, h0, places=6)

    def test_e2_gas_conservation_and_rejections(self) -> None:
        chain = GasChain(["N2", "O2"], [GasVolume(1.0, {"N2": 2.0, "O2": 0.5}, 300.0),
                                         GasVolume(1.0, {"N2": 0.0, "O2": 0.0}, 300.0)], 1e-4)
        n0 = {s: chain.total_moles(s) for s in chain.species}
        chain.step(1200.0)
        for s in chain.species:
            self.assertAlmostEqual(chain.total_moles(s), n0[s], places=12)
        self.assertAlmostEqual(chain.pressure(0), chain.pressure(1), places=9)
        h = chain.state_hash()
        with self.assertRaises(Refused) as cm:
            chain.inject(0, "N2", -0.1, "neg", chain.generation)
        self.assertEqual(cm.exception.code, "NEGATIVE_MASS")
        self.assertEqual(chain.state_hash(), h)

    def test_e4_reaction(self) -> None:
        init = {"CH4": 1.0, "O2": 1.5, "CO2": 0.1, "H2O": 0.2, "N2": 5.0}
        r = Reactor(dict(init))
        e0 = element_totals(init)
        m0 = mass_kg(init)
        ext = sum(r.apply_methane(0.2, f"e{i}", r.generation) for i in range(10))
        self.assertAlmostEqual(ext, 0.75, places=12)
        e1 = element_totals(r.moles)
        for el in ("C", "H", "O"):
            self.assertLess(abs(e1[el] - e0[el]) / max(abs(e0[el]), 1e-30), 1e-12)
        self.assertLess(abs(mass_kg(r.moles) - m0) / m0, 1e-12)
        self.assertLess(abs(r.heat_total_J - Q_CH4 * 0.75) / (Q_CH4 * 0.75), 1e-12)
        h = r.state_hash()
        with self.assertRaises(Refused) as cm:
            r.apply_methane(0.2, "e0", r.generation)
        self.assertEqual(cm.exception.code, "DUPLICATE_EVENT")
        self.assertEqual(r.state_hash(), h)

    def test_e6_order(self) -> None:
        orders = make_orders(32)
        base = initial_temps(32, hot=(15, 16), hot_t=400.0)
        ref = ArchivedChain(list(base), 0.1).run(orders["forward"], 20)
        for o in orders.values():
            got = ArchivedChain(list(base), 0.1).run(o, 20)
            self.assertLessEqual(max_abs_diff(ref, got), 1e-12)
        naive_f = NaiveInplaceChain(list(base), 0.1).run(orders["forward"], 20)
        naive_r = NaiveInplaceChain(list(base), 0.1).run(orders["reverse"], 20)
        self.assertGreater(max_abs_diff(naive_f, naive_r), 1e-3)

    def test_e7_active_exact_and_mutation(self) -> None:
        full = hot_grid(64, 64, 8)
        act = hot_grid(64, 64, 8)
        fe = full.run_full(10)
        ae, frac = act.run_active(10, 8)
        self.assertLessEqual(max_abs_diff(full.temps, act.temps), 1e-12)
        self.assertGreater(fe / ae, 5.0)
        self.assertLessEqual(frac, 0.25)
        mut = hot_grid(64, 64, 8)
        mut.run_active(10, 8, drop_boundary_mutation=True)
        self.assertGreater(max_abs_diff(full.temps, mut.temps), 1e-12)

    def test_e8_coarse_closure(self) -> None:
        fine = make_fine_chain(64)
        before = totals(fine)
        coarse = coarsen(fine, 2)
        c = closure_rel(before, totals(coarse))
        for k in ("mass", "volume", "enthalpy"):
            self.assertLessEqual(c[k], 1e-12)
        for v in c["species"].values():
            self.assertLessEqual(v, 1e-12)
        refined = refine(coarse, 2)
        r = closure_rel(before, totals(refined))
        for k in ("mass", "enthalpy"):
            self.assertLessEqual(r[k], 1e-12)
        odd = make_fine_chain(65)
        mut = coarsen(odd, 2, drop_remainder=True)
        self.assertGreater(abs(totals(mut)["mass"] - totals(odd)["mass"]) / totals(odd)["mass"], 1e-12)

    def test_e9_open_boundary_and_nonfinite(self) -> None:
        b = OpenThermalBoundary(10000.0, 300.0, 400.0, 5.0)
        t0 = b.temperature_K
        for _ in range(1000):
            b.step(0.5)
        self.assertLess(abs(10000.0 * (b.temperature_K - t0) - b.boundary_energy_J) / b.boundary_energy_J, 1e-10)
        r = Reactor({"CH4": 1.0, "O2": 2.0})
        h = r.state_hash()
        with self.assertRaises(Refused) as cm:
            r.add_heat_direct(float("nan"), "nf", r.generation)
        self.assertEqual(cm.exception.code, "NONFINITE_INPUT")
        self.assertEqual(r.state_hash(), h)

    def test_actual_mutant_controls(self) -> None:
        neg = mutant_negative_mass_accept()
        stale = mutant_stale_event_apply()
        self.assertTrue(neg["detected"])
        self.assertFalse(neg["mutant_nonnegative_predicate"])
        self.assertTrue(stale["detected"])
        self.assertFalse(stale["mutant_state_hash_unchanged_predicate"])

    def test_spec_frozen_and_json_valid(self) -> None:
        spec = json.loads((PKG / "SPEC.json").read_text(encoding="utf-8"))
        self.assertEqual(spec["status"], "FROZEN")
        self.assertEqual(spec["gate"], "B")
        ids = [e["id"] for e in spec["experiments"]]
        self.assertEqual(ids, [f"E{i}" for i in range(1, 10)])
        self.assertIn("change_log", spec)


if __name__ == "__main__":
    unittest.main()
