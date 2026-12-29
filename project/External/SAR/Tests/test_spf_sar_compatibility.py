from __future__ import annotations

import hashlib
import json
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from sar import core  # noqa: E402


class TestSpfSarCompatibility(unittest.TestCase):
    def test_versioned_spf_2169_snapshot_hashes_and_schema_validation(self):
        mpath = ROOT / "Reference" / "SPF-2169cdc" / "SNAPSHOT-MANIFEST.json"
        self.assertTrue(mpath.exists())
        m = json.loads(mpath.read_text(encoding="utf-8"))
        self.assertEqual(m["pinned_commit"], "2169cdc44c89dd0b88c5cf849ee80816cc571c1e")
        checked = 0
        for e in m["entries"]:
            if e.get("audit") == "SOURCE_MISSING":
                continue
            p = ROOT / e["target_path"]
            self.assertTrue(p.exists(), e["target_path"])
            self.assertEqual(hashlib.sha256(p.read_bytes()).hexdigest(), e["sha256"], e["target_path"])
            checked += 1
        self.assertEqual(checked, 15)
        # Base/older snapshots remain separate and untouched.
        self.assertTrue((ROOT / "Reference" / "SPF" / "SPF-STATUS.md").exists())
        self.assertTrue((ROOT / "Reference" / "SPF-14141044" / "SNAPSHOT-MANIFEST.json").exists())
        src = json.loads((ROOT / "SOURCE-MANIFEST.json").read_text(encoding="utf-8"))
        targets = [s.get("target") for s in src.get("versioned_snapshots", [])]
        self.assertIn("Reference/SPF-2169cdc", targets)
        self.assertIn("Reference/SPF-14141044", targets)
        # Validate SPF fixture against its schema 1.0. Audited committed SPF HEAD 2169cdc has
        # a real contract defect: fixture uses measured_cost.status='NOT_MEASURED_UE', but
        # schema enum allows ['SYNTHETIC_ESTIMATE','MEASURED_STANDALONE','MEASURED_UE',
        # 'NOT_MEASURED','NOT_APPLICABLE']. Recorded as SPF proposal; SPF not edited.
        schema = json.loads((ROOT / "Reference" / "SPF-2169cdc" / "Integration" / "SAR" / "spf-sar-interface.schema.json").read_text(encoding="utf-8"))
        fixture = json.loads((ROOT / "Reference" / "SPF-2169cdc" / "Integration" / "SAR" / "spf-sar-interface.fixture.json").read_text(encoding="utf-8"))
        import jsonschema
        errs = list(jsonschema.Draft202012Validator(schema).iter_errors(fixture))
        self.assertEqual(len(errs), 2, [e.message for e in errs])
        for e in errs:
            self.assertIn("NOT_MEASURED_UE", e.message)
            self.assertEqual(list(e.absolute_path)[-1], "status")
            self.assertIn("measured_cost", list(e.absolute_path))
        self.assertEqual(fixture["schema_version"], "1.0")
        self.assertEqual(fixture["authority"]["actuator_grant"], "NONE_IN_THIS_GATE")
        self.assertFalse(fixture["decision"]["physical_caps_modified"])
        self.assertFalse(fixture["decision"]["protected_support_released"])
        self.assertEqual(fixture["protected_support"]["aging_policy"], "OPTIONAL_PRELOAD_ONLY_NEVER_REQUIRED")
        for opt in fixture["safe_adaptation_options"]:
            self.assertFalse(opt["automatic_actuator"])
            self.assertIn("locality", opt)
            self.assertIn("measured_cost", opt)
            self.assertIn("estimated_cost", opt)

    def test_compatibility_assessment_is_honest_and_complete(self):
        comp = json.loads((ROOT / "Data" / "Knowledge" / "spf-sar-compatibility.json").read_text(encoding="utf-8"))
        self.assertIn("PARTIAL_SEMANTIC_MISMATCH", comp["verdict"])
        self.assertNotEqual(comp["verdict"], "CONTRACT_MATCH")
        self.assertFalse(comp["acceptance_status"]["SPF_SAR_SCHEMA_MATCH"])
        self.assertTrue(comp["acceptance_status"]["SPF_SAR_BEHAVIORAL_INVARIANTS_ALIGNED"])
        self.assertTrue(comp["acceptance_status"]["NOT_RUNTIME_INTEGRATION"])
        self.assertFalse(comp["acceptance_status"]["automatic_actuator"])
        aspects = {a["aspect"]: a for a in comp["aspects"]}
        required = ["authority_split", "units", "cost_measured_vs_estimated", "resource_vector",
                    "transition_peak", "locality", "preconditions", "validity_epoch",
                    "stale_generation_revision", "decision_enums", "ack_reconciliation", "expiry",
                    "cancellation", "protected_support", "physical_caps_and_actuator"]
        for r in required:
            self.assertIn(r, aspects)
        self.assertEqual(aspects["locality"]["status"], "MISSING_IN_SAR_MOCK")
        self.assertEqual(aspects["ack_reconciliation"]["status"], "SAR_EXTENSION_NOT_IN_SPF_SCHEMA")
        self.assertEqual(aspects["physical_caps_and_actuator"]["status"], "SEMANTIC_ALIGNED")
        self.assertGreaterEqual(len(comp["mismatches"]), 5)
        self.assertGreaterEqual(len(comp["proposals_for_spf_session_only"]), 3)
        self.assertIn("MANDATORY_REQUIRED_OVER_HARD_CAP", json.dumps(comp))

    def test_spf_discrepancy_packet_and_recheck(self):
        packet = json.loads((ROOT / "Data" / "Knowledge" / "spf-sar-discrepancy-packet.json").read_text(encoding="utf-8"))
        self.assertEqual(packet["verdict"], "PARTIAL_SEMANTIC_MISMATCH_CONTRACT_ONLY_NOT_RUNTIME_INTEGRATION")
        self.assertFalse(packet["acceptance"]["SPF_SAR_SCHEMA_MATCH"])
        self.assertTrue(packet["acceptance"]["NOT_RUNTIME_INTEGRATION"])
        self.assertFalse(packet["acceptance"]["automatic_actuator"])
        recheck = packet["latest_spf_head_recheck"]
        self.assertEqual(recheck["spf_head"], "9d61d195e8a7b412695775e8ee46477ab08d8b63")
        self.assertFalse(recheck["schema_changed_since_2169cdc"])
        self.assertFalse(recheck["fixture_changed_since_2169cdc"])
        self.assertEqual(packet["spf_fixture_validation_defect"]["error_count"], 2)
        self.assertEqual(packet["spf_fixture_validation_defect"]["code"], "SAR-INTERFACE-FIXTURE-ENUM-DEFECT")
        comp = json.loads((ROOT / "Data" / "Knowledge" / "spf-sar-compatibility.json").read_text(encoding="utf-8"))
        self.assertEqual(comp["latest_spf_recheck"]["spf_head"], "9d61d195e8a7b412695775e8ee46477ab08d8b63")
        self.assertFalse(comp["latest_spf_recheck"]["schema_match"])
        # Verify pinned 2169 snapshot blobs still match packet hashes.
        self.assertEqual(hashlib.sha256((ROOT / "Reference/SPF-2169cdc/Integration/SAR/spf-sar-interface.schema.json").read_bytes()).hexdigest(),
                         packet["spf_reference_snapshot"]["schema_sha256"])
        self.assertEqual(hashlib.sha256((ROOT / "Reference/SPF-2169cdc/Integration/SAR/spf-sar-interface.fixture.json").read_bytes()).hexdigest(),
                         packet["spf_reference_snapshot"]["fixture_sha256"])

    def test_sar_mock_behavioral_alignment(self):
        spf = core.scenario("spf")
        self.assertTrue(spf["checks_pass"])
        self.assertEqual(spf["status"], "MOCK_VERIFIED_NOT_RUNTIME_INTEGRATION")
        self.assertEqual(spf["actuator_grant"], "NONE_IN_THIS_GATE")
        self.assertFalse(spf["automatic_actuator"])
        checks = spf["checks"]
        for key in ("mandatory_not_cancelled", "mandatory_conflict_explicit",
                    "fairness_mandatory_first_optional_aged", "shrink_overcommitted_no_forced_dealloc",
                    "new_alloc_refused_while_overcommitted", "ack_separate_from_resource",
                    "reconcile_credited_once", "duplicate_reconcile_no_double_credit",
                    "stale_ack_rejected", "late_ack_rejected", "peak_within_budget"):
            self.assertTrue(checks.get(key), key)
        # SPF fixture protected support invariant and SAR behavioral invariant both state:
        # mandatory never rotated/released; aging only optional feasible; over-cap explicit.
        fixture = json.loads((ROOT / "Reference" / "SPF-2169cdc" / "Integration" / "SAR" / "spf-sar-interface.fixture.json").read_text(encoding="utf-8"))
        self.assertEqual(fixture["protected_support"]["aging_policy"], "OPTIONAL_PRELOAD_ONLY_NEVER_REQUIRED")
        self.assertLessEqual(fixture["protected_support"]["mandatory_required_count"], fixture["protected_support"]["hard_cap"])
        self.assertIn("REFUSE_EXPLICITLY_REPORT_ALL_REQUIRED_UNSATISFIED", json.dumps(fixture))
        self.assertEqual(spf["ledger"]["overcommitted"], False)
        self.assertLessEqual(spf["ledger"]["peak_committed_observed_mb"], 6144.0 + 1e-9)


if __name__ == "__main__":
    unittest.main()
