from __future__ import annotations

import json
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from spf.induction import simulate_induction  # noqa: E402
from spf import eddy_current as eddy  # noqa: E402


class Pack3RemediationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.path = ROOT / "Evidence/spf-em-pack3-remediation-diagnostic.json"
        cls.ev = json.loads(cls.path.read_text(encoding="utf-8")) if cls.path.exists() else {}

    def test_diagnostic_evidence_checks(self) -> None:
        e = self.ev
        self.assertEqual(e["gate"], "SPF-EM-PACK3-R1-REMEDIATION-DIAGNOSTIC")
        self.assertEqual(e["status"], "PASS")
        self.assertTrue(all(e["checks"].values()))
        self.assertEqual(e["P1_eddy_benchmark_diagnosis"]["classification"], "PYTHON_STAGES_NOT_NATIVE")
        self.assertIn("did NOT use identical L/R", e["P1_eddy_benchmark_diagnosis"]["inputs_compared"]["finding"])
        self.assertTrue(e["P2_exact_idle_wakeup_diagnosis"]["all_wakeup_checks_pass"])
        self.assertTrue(e["no_e1_default_change"])
        self.assertTrue(e["no_sar_schema_changes"])

    def test_p2_idle_and_wakeup_semantics(self) -> None:
        # exact idle static constant flux zero current: no heat, time advances
        p_idle = {"steps": 10, "dt_s": 0.002, "mode": "time_flux", "lambda_mode": "constant", "lambda0_Wb": 1.0}
        r = eddy.simulate_eddy_current({"L_H": 0.5, "R_coil_ohm": 0.2, "R_load_ohm": 0.0, "i0": 0.0, **p_idle})
        self.assertTrue(r["ok"])
        self.assertEqual(r["Q_coil_total_J"], 0.0)
        self.assertEqual(r["active_steps"], 0)
        self.assertEqual(r["idle_steps"], 10)
        # sinusoid with equal endpoint flux (one full period) must not be skipped
        omega = 2.0 * 3.141592653589793 / 0.04
        rp = eddy.simulate_eddy_current({"L_H": 0.5, "R_coil_ohm": 0.2, "steps": 20, "dt_s": 0.002,
                                         "mode": "time_flux", "lambda_mode": "sinusoid", "lambda0_Wb": 1.0,
                                         "lambda_amp_Wb": 0.5, "lambda_omega_rad_s": omega, "i0": 0.0})
        self.assertTrue(rp["ok"])
        self.assertGreater(rp["active_steps"], 0)
        self.assertGreater(rp["Q_coil_total_J"], 0.0)
        # static flux with nonzero current must decay and generate heat
        rs = eddy.simulate_eddy_current({"L_H": 0.5, "R_coil_ohm": 0.2, "steps": 20, "dt_s": 0.002,
                                         "mode": "time_flux", "lambda_mode": "constant", "lambda0_Wb": 1.0, "i0": 0.8})
        self.assertTrue(rs["ok"] and rs["Q_coil_total_J"] > 0.0 and rs["final_current_A"] < 0.8)

    def test_p3_e1_large_x_diagnosis_default_unchanged(self) -> None:
        r = simulate_induction({"L0": [[1.5]], "R_diag": [0.6], "i0": [2.0], "steps": 1, "dt_s": 6.0})
        self.assertTrue(r["ok"])
        self.assertLess(r["final_current_A"][0], 0.0)
        self.assertAlmostEqual(r["final_current_A"][0], 2.0 * (1.0 - 0.5 * 2.4) / (1.0 + 0.5 * 2.4), places=10)
        p3 = self.ev["P3_e1_stiff_decay_diagnosis"]
        self.assertEqual(p3["disposition"], "SAFE_DOMAIN_KNOWN_ISSUE_PUBLISHED_SCALAR_EXACT_CANDIDATE_DEMONSTRATED_NOT_DEFAULT")
        self.assertIn("R*dt/L_min <= 2", p3["supported_safe_domain_recommendation"])
        self.assertTrue(p3["e1_default_unchanged"])


if __name__ == "__main__":
    unittest.main()
