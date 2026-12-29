"""Tests for SPF-SAR-CONTRACT-NORMATIVE-REMEDIATION-2 (blocked owner-decision handoff)."""
from __future__ import annotations

import hashlib
import json
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SPEC = ROOT / "Data/Reference/sar_contract_normative_remediation_spec.json"
REGISTER = ROOT / "Integration/SAR/spf-sar-normative-decision-register-2.json"
EVIDENCE = ROOT / "Evidence/sar-contract-normative-remediation-2.json"


def sha(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


class SarNormativeRemediation2Tests(unittest.TestCase):
    def test_predeclared_spec_and_immutability(self):
        spec = json.loads(SPEC.read_text(encoding="utf-8"))
        self.assertTrue(spec["created_before_implementation"])
        self.assertEqual(spec["change_log"], [])
        self.assertEqual(spec["baseline"]["historical_contract_pin"], "433341086bc3736dafd903958c085bda9c60a774")
        for rel, expected in spec["immutable_inputs"].items():
            self.assertEqual(sha(ROOT / rel), expected, rel)
        self.assertFalse((ROOT / "Integration/SAR/spf-sar-contract.v2.2.schema.json").exists())
        self.assertFalse((ROOT / "Integration/SAR/spf-sar-semantic-spec.v2.2.json").exists())
        self.assertEqual((ROOT / ".gitattributes").read_text(encoding="utf-8").strip(), "* -text")

    def test_decision_register_complete_and_blocked(self):
        reg = json.loads(REGISTER.read_text(encoding="utf-8"))
        self.assertEqual(reg["status"], "BLOCKED_OWNER_DECISION")
        self.assertIsNone(reg["new_pin"])
        self.assertIsNone(reg["new_tag"])
        self.assertIsNone(reg["published_normative_version"])
        self.assertEqual([r["id"] for r in reg["f_findings"]], [f"F-{i:02d}" for i in range(1, 14)])
        self.assertEqual([r["id"] for r in reg["d_findings"]], [f"D-{i:02d}" for i in range(1, 15)])
        self.assertTrue({"F-02", "F-04", "F-05", "F-06", "F-07", "F-09", "F-10", "F-11", "F-12", "F-13"} <= set(reg["owner_decisions_required"]))
        for row in reg["f_findings"]:
            for field in ("observed_baseline", "expected_per_clause", "gap_classification", "proposed_resolution",
                          "alternatives", "recommended", "owning_repo", "owner_decision_needed", "breaking",
                          "impacted_fields", "tests"):
                self.assertIn(field, row, row["id"])
            self.assertTrue(row["alternatives"])

    def test_evidence_blocked_checks_and_audit(self):
        ev = json.loads(EVIDENCE.read_text(encoding="utf-8"))
        self.assertEqual(ev["status"], "BLOCKED_OWNER_DECISION")
        self.assertTrue(all(ev["checks"].values()), ev["checks_failed"])
        self.assertEqual(ev["new_spf_pin"], None)
        self.assertEqual(ev["new_spf_tag"], None)
        self.assertTrue(ev["no_normative_publication"])
        self.assertEqual(ev["audit_inputs"]["manifest_verification"]["status"], "VERIFIED")
        self.assertTrue(ev["audit_inputs"]["manifest_verification"]["all_match"])
        self.assertTrue(ev["historical_legacy_v1_reproduction"]["matches_historical_two_errors"])
        obs = ev["spf_reference_reproduction"]["observations"]
        self.assertEqual(obs["F-01"]["created_at_ms_out"], 100)
        self.assertTrue(obs["F-02"]["exceeds_safe_int"])
        self.assertEqual(obs["F-03"]["dict_status"], "ACCEPTED")
        self.assertEqual(obs["F-03"]["bytes_status"], "REFUSED")
        self.assertEqual(obs["F-07"]["available_mb_reported"], 0)
        self.assertLess(obs["F-07"]["formula_expected"], 0)
        self.assertEqual(obs["F-09"]["replay_old_cancel_status"], "DUPLICATE_NOOP")
        self.assertEqual(obs["F-10"]["measured_credits_mb"], 9999)
        self.assertEqual(ev["preserved_statuses"]["SAR_SCHEMA_MATCH"], False)
        self.assertEqual(ev["preserved_statuses"]["SAR_migration"], "PARTIAL")
        self.assertFalse(ev["preserved_statuses"]["runtime_integration"])
        self.assertIsNone(ev["owner_decision_handoff"]["new_spf_tag"])


if __name__ == "__main__":
    unittest.main()
