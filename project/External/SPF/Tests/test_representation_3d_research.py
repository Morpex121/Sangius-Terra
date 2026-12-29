from __future__ import annotations

import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from spf.representation_3d import run_3d_research  # noqa: E402


class Representation3DResearchTests(unittest.TestCase):
    def test_research_model_passes_and_stays_scoped(self) -> None:
        res = run_3d_research()
        self.assertEqual(res["status"], "PASS", res["checks"])
        self.assertEqual(res["gate"], "SPF-REP-3D-RESEARCH")
        self.assertEqual(res["scope"], "RESEARCH_ONLY")
        self.assertIsNone(res["production_gate_cleared"])
        self.assertFalse(res["code_changes_to_cpp_prototype"])
        self.assertFalse(res["ue_chaos_verified"])
        self.assertTrue(all(res["checks"].values()))

    def test_3d_regions_dormant_visual_only_and_persistence(self) -> None:
        res = run_3d_research()
        plan = res["metrics"]["example_plan"]
        self.assertEqual(plan["required_count"], 2)
        self.assertEqual(plan["predictive_count"], 3)
        self.assertGreater(plan["visual_count"], 0)
        self.assertGreater(len(plan["per_body"]["B2_dormant"]["required_cells"]), 0)
        self.assertEqual(plan["per_body"]["B3_visual_only"]["required_cells"], [])
        self.assertTrue(res["checks"]["3d_plan_matches_independent_box_oracle"])
        self.assertTrue(res["checks"]["persistent_and_dormant_state_hash_stable"])

    def test_protected_mandatory_support_and_optional_aging_fairness(self) -> None:
        fair = run_3d_research()["metrics"]["fairness"]
        fifo, aging, over_cap = fair["fifo"], fair["aging"], fair["mandatory_over_cap"]
        # Mandatory support is admitted first every tick and is never aged/rotated.
        self.assertEqual(aging["budget"], 40)
        self.assertEqual(aging["mandatory_cells"], 20)
        self.assertEqual(aging["optional_cells"], 80)
        self.assertEqual(aging["admission_status"], "ADMITTED")
        self.assertTrue(aging["mandatory_stable_all_ticks"])
        self.assertTrue(fifo["mandatory_stable_all_ticks"])
        self.assertEqual(aging["ever_granted_required"], list(range(20)))
        self.assertEqual(fifo["ever_granted_required"], list(range(20)))
        # Aging only rotates optional/preload cells in the remaining 20 slots.
        self.assertEqual(aging["ever_granted_optional_cells"], 80)
        self.assertTrue(aging["optional_all_granted"])
        self.assertLessEqual(aging["optional_max_consecutive_ungranted_ticks"], 5)
        self.assertEqual(fifo["ever_granted_optional_cells"], 20)
        self.assertFalse(fifo["optional_all_granted"])
        self.assertGreater(fifo["optional_max_consecutive_ungranted_ticks"], aging["optional_max_consecutive_ungranted_ticks"])
        self.assertTrue(aging["no_transient_budget_overshoot"])
        self.assertTrue(fifo["no_transient_budget_overshoot"])
        self.assertTrue(aging["unsatisfied_explicit"])
        self.assertTrue(fifo["unsatisfied_explicit"])
        # Mandatory set over hard cap: explicit refusal, all 60 required unsatisfied, no optional admitted, no rotation.
        self.assertEqual(over_cap["admission_status"], "REFUSED")
        self.assertEqual(over_cap["reason"], "MANDATORY_REQUIRED_OVER_HARD_CAP")
        self.assertEqual(over_cap["unsatisfied_required_count"], 60)
        self.assertEqual(over_cap["unsatisfied_required"], list(range(60)))
        self.assertEqual(over_cap["ever_granted_optional_cells"], 0)
        self.assertEqual(over_cap["optional_admitted"], [])
        self.assertTrue(over_cap["no_transient_budget_overshoot"])
        # Optional-only legacy helper remains available and preserves optional fairness semantics.
        from spf.representation_3d import simulate_budget_fairness
        legacy = simulate_budget_fairness(cells=100, budget=40, ticks=50, policy="aging")
        self.assertEqual(legacy["mandatory_cells"], 0)
        self.assertEqual(legacy["ever_granted_cells"], 100)
        self.assertTrue(legacy["all_cells_granted"])


if __name__ == "__main__":
    unittest.main()
