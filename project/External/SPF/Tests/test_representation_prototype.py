from __future__ import annotations

import json
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from spf.experiments import run_allowlisted_test  # noqa: E402
from spf.representation import (  # noqa: E402
    run_prototype_raw,
    verify_representation_prototype,
)


class RepresentationPrototypeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.verify = verify_representation_prototype()

    def test_prototype_checks_and_independent_oracle_pass(self) -> None:
        v = self.verify
        self.assertEqual(v["status"], "PASS", v)
        self.assertTrue(v["pass"])
        self.assertEqual(v["prototype_id"], "SPF-REP-1")
        self.assertTrue(v["oracle"]["pass"], v["oracle"])
        for name, ok in v["invariants"].items():
            self.assertTrue(ok, name)
        checks = v["cpp_result"]["checks"]
        names = [c["name"] for c in checks]
        for required in [
            "stable_matter_identity_across_visual_lod_change",
            "matter_survives_visual_removal_and_thermal_mapping",
            "visual_lod_change_does_not_swap_physical_support_collider",
            "predictive_physical_region_uses_velocity_and_prep_time",
            "player_distance_only_baseline_misses_required_support",
            "persistent_material_region_survives_visual_exit",
            "budget_hard_cap_no_transient_overshoot_and_required_retained",
            "dirty_volume_localization_and_deterministic_propagation",
        ]:
            self.assertIn(required, names)
        self.assertTrue(all(c["pass"] for c in checks))

    def test_oracle_example_plan_exact_sets(self) -> None:
        oracle = self.verify["oracle"]
        expected = oracle["expected"]
        self.assertEqual(expected["required"], [[0, 0]])
        self.assertEqual(expected["predictive"], [[0, -1], [1, -1], [1, 0]])
        self.assertEqual(len(expected["visual"]), 16)
        self.assertEqual(expected, oracle["observed"])

    def test_metrics_invariants_and_scope(self) -> None:
        m = self.verify["cpp_result"]["metrics"]
        self.assertEqual(m["visual_change_collider_mutations"], 0)
        self.assertEqual(m["peak_observed_support_chunks"], 2)
        self.assertEqual(m["max_support_limit"], 2)
        self.assertGreaterEqual(m["predictive_preloads_created"], 1)
        self.assertGreaterEqual(m["predictive_preloads_used"], 1)
        self.assertEqual(m["persistent_reentry_hash_stable"], 1)
        self.assertEqual(m["dirty_cells_recomputed_single_tick"], 9)
        self.assertEqual(m["dirty_cells_recomputed_second_tick"], 0)
        self.assertGreaterEqual(m["over_budget_required_count"], 1)
        self.assertGreater(m["benchmark_residency_us_per_tick"], 0.0)
        self.assertGreater(m["benchmark_dirty_work_us_per_call"], 0.0)
        self.assertIn("not UE/Chaos runtime verification", self.verify["scope_note"])
        notes = " ".join(self.verify["cpp_result"]["notes"])
        self.assertIn("No SOFA/AGX code used", notes)
        self.assertIn("TerraLab project limits", notes)

    def test_cpp_prototype_test_binary_and_determinism(self) -> None:
        exe = ROOT / "Core" / "bin" / "spf_representation_tests.exe"
        proc = subprocess.run(
            [str(exe)], cwd=str(ROOT), capture_output=True, text=True, encoding="utf-8", timeout=60, check=False
        )
        self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)
        self.assertIn("ALL TESTS PASSED", proc.stdout)
        # Deterministic plan across repeated runs; timing metrics are allowed to vary.
        a = run_prototype_raw()
        b = run_prototype_raw()
        self.assertEqual(a["passed"], b["passed"])
        self.assertEqual(a["example_plan"], b["example_plan"])
        self.assertEqual(
            [(c["name"], c["pass"]) for c in a["checks"]],
            [(c["name"], c["pass"]) for c in b["checks"]],
        )
        self.assertEqual(a["metrics"]["peak_observed_support_chunks"], b["metrics"]["peak_observed_support_chunks"])

    def test_allowlisted_test_suite_entry(self) -> None:
        res = run_allowlisted_test("representation_prototype")
        self.assertTrue(res["passed"], res)
        self.assertEqual(res["suite"], "representation_prototype")


if __name__ == "__main__":
    unittest.main()
