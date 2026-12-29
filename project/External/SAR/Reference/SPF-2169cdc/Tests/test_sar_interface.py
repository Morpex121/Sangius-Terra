from __future__ import annotations

import json
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from spf.representation_3d import simulate_support_admission  # noqa: E402


class SarInterfaceContractTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.schema = json.loads((ROOT / "Integration" / "SAR" / "spf-sar-interface.schema.json").read_text(encoding="utf-8"))
        cls.fixture = json.loads((ROOT / "Integration" / "SAR" / "spf-sar-interface.fixture.json").read_text(encoding="utf-8"))

    def test_schema_and_fixture_versioned_contract_only(self) -> None:
        self.assertEqual(self.schema["$schema"], "https://json-schema.org/draft/2020-12/schema")
        self.assertEqual(self.fixture["schema_version"], "1.0")
        self.assertEqual(self.fixture["authority"]["actuator_grant"], "NONE_IN_THIS_GATE")
        self.assertEqual(self.fixture["physical_operations"][0]["actuator_status"], "DIRECT_API_ONLY")
        for option in self.fixture["safe_adaptation_options"]:
            self.assertFalse(option["automatic_actuator"])
            self.assertTrue(option["predicates"])
            self.assertTrue(option["locality"])
            self.assertIn("unit", option["estimated_cost"])
            self.assertIn("status", option["estimated_cost"])
            self.assertIn("unit", option["temporary_peak"])
            self.assertTrue(option["validity_epoch"])
        self.assertFalse(self.fixture["decision"]["physical_caps_modified"])
        self.assertFalse(self.fixture["decision"]["protected_support_released"])
        self.assertTrue(self.fixture["protected_state"]["immune_to_sar_mutation"])
        self.assertEqual(self.fixture["protected_state"]["ownership"], "SPF_OR_SOLVER")

    def test_hard_caps_read_only_and_protected_support_admitted(self) -> None:
        for cap in self.fixture["hard_resource_caps"]:
            self.assertIn("read_only_physical_cap", cap)
            self.assertIn("unit", cap)
        ps = self.fixture["protected_support"]
        self.assertEqual(ps["aging_policy"], "OPTIONAL_PRELOAD_ONLY_NEVER_REQUIRED")
        self.assertEqual(ps["admission_status"], "ADMITTED")
        self.assertEqual(ps["unsatisfied_required"], [])
        self.assertLessEqual(ps["mandatory_required_count"], ps["hard_cap"])
        self.assertIn("protected_support_released", self.fixture["decision"])
        self.assertIn("transition_preconditions", self.fixture)

    def test_protected_support_invariant_regression_fixture(self) -> None:
        # Mandatory required support is never rotated; optional aging only.
        aging = simulate_support_admission(mandatory_cells=20, optional_cells=80, budget=40, ticks=50, policy="aging")
        fifo = simulate_support_admission(mandatory_cells=20, optional_cells=80, budget=40, ticks=50, policy="fifo")
        self.assertTrue(aging["mandatory_stable_all_ticks"])
        self.assertTrue(fifo["mandatory_stable_all_ticks"])
        self.assertEqual(aging["ever_granted_required"], list(range(20)))
        self.assertEqual(fifo["ever_granted_required"], list(range(20)))
        self.assertEqual(aging["ever_granted_optional_cells"], 80)
        self.assertEqual(fifo["ever_granted_optional_cells"], 20)
        self.assertLessEqual(aging["optional_max_consecutive_ungranted_ticks"], 5)
        self.assertGreater(fifo["optional_max_consecutive_ungranted_ticks"], aging["optional_max_consecutive_ungranted_ticks"])
        # Mandatory > hard cap must be explicit refusal, all required unsatisfied, zero optional, no silent release.
        refused = simulate_support_admission(mandatory_cells=60, optional_cells=20, budget=40, ticks=5, policy="aging")
        self.assertEqual(refused["admission_status"], "REFUSED")
        self.assertEqual(refused["reason"], "MANDATORY_REQUIRED_OVER_HARD_CAP")
        self.assertEqual(refused["unsatisfied_required"], list(range(60)))
        self.assertEqual(refused["unsatisfied_required_count"], 60)
        self.assertEqual(refused["ever_granted_optional_cells"], 0)
        self.assertTrue(refused["no_transient_budget_overshoot"])
        self.assertTrue(refused["unsatisfied_explicit"])


if __name__ == "__main__":
    unittest.main()
