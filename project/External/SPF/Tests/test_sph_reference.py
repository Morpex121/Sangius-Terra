from __future__ import annotations

import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from spf.experiments import run_allowlisted_test  # noqa: E402
from spf.sph_reference import load_reference_cases, run_sph_reference_suite  # noqa: E402


class SphReferenceTests(unittest.TestCase):
    def test_corpus_has_eight_declared_cases_and_oracles(self) -> None:
        corpus = load_reference_cases()
        self.assertEqual(corpus["gate"], "SPF-SPH-REFERENCE-1")
        self.assertEqual(corpus["production_sph_stepping"], "OFF")
        ids = [c["id"] for c in corpus["cases"]]
        self.assertEqual(
            ids,
            [
                "two_particle_interaction",
                "uniform_lattice",
                "compressed_lattice",
                "mixed_resolution_interface",
                "free_expansion",
                "hydrostatic_column",
                "dam_break",
                "solid_boundary_contact",
            ],
        )
        for case in corpus["cases"]:
            self.assertTrue(case["initial_state"], case["id"])
            self.assertTrue(case["oracle"], case["id"])
            self.assertTrue(case["acceptance"], case["id"])

    def test_all_eight_cases_pass_with_independent_oracles(self) -> None:
        ref = run_sph_reference_suite()
        self.assertEqual(ref["status"], "PASS", [c for c in ref["cases"] if c["status"] != "PASS"])
        self.assertEqual(ref["case_count"], 8)
        self.assertEqual(ref["passed"], 8)
        self.assertEqual(ref["failed"], 0)
        self.assertEqual(ref["production_sph_stepping"], "OFF")
        self.assertFalse(ref["code_changes_to_production_sph"])
        self.assertEqual(ref["clears_blockers"], [])
        self.assertIn("SPH-PRESSURE-SI-1", ref["blockers_preserved"])
        for case in ref["cases"]:
            self.assertEqual(case["status"], "PASS", case["id"])
            self.assertTrue(all(case["checks"].values()), case["id"])
            self.assertFalse(case["production_sph_stepping"])
            self.assertIn("scope", case)
            self.assertIn("oracle", case)

    def test_reference_highlights_are_measured_not_claimed(self) -> None:
        ref = run_sph_reference_suite()
        by_id = {c["id"]: c for c in ref["cases"]}
        two = by_id["two_particle_interaction"]["metrics"]
        self.assertGreater(two["convergence_ratio"], 2.0)
        self.assertLessEqual(two["max_momentum_kg_m_s"], 1e-12)
        lattice = by_id["uniform_lattice"]["metrics"]
        self.assertEqual(lattice["particle_count"], 64)
        self.assertLessEqual(lattice["max_net_force_N"], 1e-10)
        compressed = by_id["compressed_lattice"]["metrics"]
        self.assertLessEqual(compressed["max_energy_drift_by_dt_J"]["0.00025"], 1e-4)
        interface = by_id["mixed_resolution_interface"]["metrics"]
        self.assertLessEqual(interface["interface_density_jump_over_rho0"], 0.25)
        # The gamma=7 Tait amplification is reported honestly, not hidden.
        self.assertGreater(interface["interface_pressure_diff_over_scale"], 0.25)
        self.assertLessEqual(interface["interface_pressure_diff_over_scale"], 0.50)
        hydro = by_id["hydrostatic_column"]["metrics"]
        self.assertLessEqual(hydro["max_pressure_relative_residual"], 1e-12)
        dam = by_id["dam_break"]["metrics"]
        self.assertIn("NOT claimed", by_id["dam_break"]["scope"])
        self.assertTrue(all(v >= 0 for v in dam["min_z_by_dt_m"].values()))
        contact = by_id["solid_boundary_contact"]["metrics"]
        self.assertEqual(len(contact["cases"]), 2)
        self.assertTrue(all(c["pass"] for c in contact["cases"]))

    def test_mcp_allowlisted_suite_reports_pass_and_preserves_blockers(self) -> None:
        res = run_allowlisted_test("sph_reference")
        self.assertEqual(res["status"], "OK")
        self.assertTrue(res["passed"], res)
        check = res["checks"][0]
        self.assertEqual(check["case_count"], 8)
        self.assertEqual(check["passed_cases"], 8)
        self.assertEqual(check["production_sph_stepping"], "OFF")
        self.assertEqual(check["clears_blockers"], [])
        self.assertIn("SPH-PRESSURE-SI-1", check["blockers_preserved"])


if __name__ == "__main__":
    unittest.main()
