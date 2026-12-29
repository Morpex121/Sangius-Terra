from __future__ import annotations

import json
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from spf.sar_contract import (  # noqa: E402
    BEHAVIORAL_PATH,
    CONTRACT_VERSION,
    LEGACY_FIXTURE_PATH,
    LEGACY_SCHEMA_PATH,
    MANIFEST_PATH,
    MIGRATION_PATH,
    SCHEMA_PATH,
    load_schema,
    negotiate_version,
    reproduce_legacy_v1_defect,
    run_behavioral_scenarios,
    run_contract_gate,
    validate_fixture_corpus,
    validate_message,
    validate_migration_packet,
)
from spf.sar_contract_support import dependency_audit, sar_pinned_observation  # noqa: E402

SAR_PINNED_COMMIT = "bbed321a4012885e7138f7a50497f9ff4a917856"
REQUIREMENTS_PATH = ROOT / "Integration" / "SAR" / "requirements-contract.txt"


class SarContractSchemaTests(unittest.TestCase):
    def test_legacy_v1_defect_is_reproduced_with_real_validator(self) -> None:
        defect = reproduce_legacy_v1_defect()
        self.assertEqual(defect["status"], "REPRODUCED")
        self.assertEqual(defect["error_count"], 2)
        paths = [e["path"] for e in defect["errors"]]
        self.assertEqual(
            paths,
            [
                "physical_operations/1/measured_cost/status",
                "safe_adaptation_options/0/measured_cost/status",
            ],
        )
        for err in defect["errors"]:
            self.assertEqual(err["keyword"], "enum")
            self.assertIn("NOT_MEASURED_UE", err["message"])
        self.assertTrue(defect["legacy_files_untouched"])
        self.assertIn("never zero", defect["semantic_rule"])
        self.assertIn("never measured savings", defect["semantic_rule"])
        mapping = defect["mapping"]["NOT_MEASURED_UE"]
        self.assertEqual(mapping["v2_status"], "NOT_MEASURED")
        self.assertEqual(mapping["v2_environment"], "UE_RUNTIME")
        self.assertIsNone(mapping["v2_value"])
        self.assertTrue(LEGACY_SCHEMA_PATH.is_file())
        self.assertTrue(LEGACY_FIXTURE_PATH.is_file())

    def test_v2_schema_and_fixture_corpus_validated_by_real_jsonschema(self) -> None:
        import jsonschema

        schema = load_schema()
        self.assertEqual(schema["$schema"], "https://json-schema.org/draft/2020-12/schema")
        self.assertEqual(schema["properties"]["contract_version"]["const"], CONTRACT_VERSION)
        jsonschema.Draft202012Validator.check_schema(schema)
        report = validate_fixture_corpus()
        self.assertEqual(report["status"], "PASS", report)
        self.assertTrue(report["all_matched"])
        self.assertEqual(report["fixture_count"], 26)
        self.assertEqual(report["positive_count"], 10)
        self.assertEqual(report["negative_count"], 16)
        self.assertIn("jsonschema==4.26.0", report["validator"])
        self.assertIn("Draft202012Validator", report["validator"])
        manifest = json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
        self.assertEqual(manifest["fixture_count"], report["fixture_count"])
        # All committed fixture files are listed in the manifest.
        listed = {f["path"] for f in manifest["fixtures"]}
        committed = set()
        for subdir in ("positive", "negative"):
            for p in sorted((ROOT / "Integration" / "SAR" / "v2" / "fixtures" / subdir).glob("*.json")):
                committed.add(str(p.relative_to(ROOT)).replace("\\", "/"))
        self.assertEqual(listed, committed)
        for item in report["fixtures"]:
            self.assertTrue(item["matched"], item["path"])
            self.assertEqual(item["expected_valid"], item["actual_valid"], item["path"])
            if not item["expected_valid"]:
                self.assertTrue(item["errors"], item["path"])
        self.assertEqual(report["schema_sha256"], __import__("hashlib").sha256(SCHEMA_PATH.read_bytes()).hexdigest())

    def test_unknown_not_measured_semantics_are_null_not_zero(self) -> None:
        fixture = json.loads(
            (ROOT / "Integration/SAR/v2/fixtures/positive/offer_unknown_cost.json").read_text(encoding="utf-8")
        )
        self.assertEqual(validate_message(fixture), [])
        comps = fixture["resource_vector"]["estimated"]
        by_status = {c["status"]: c for c in comps}
        for status in ("UNKNOWN", "NOT_MEASURED", "NOT_APPLICABLE"):
            self.assertIn(status, by_status)
            self.assertIsNone(by_status[status]["value"])
            self.assertIsNone(by_status[status]["confidence"])
            self.assertIsNone(by_status[status]["sample_age_s"])
        self.assertEqual(by_status["NOT_MEASURED"]["environment"], "UE_RUNTIME")
        bad = json.loads(
            (ROOT / "Integration/SAR/v2/fixtures/negative/offer_unknown_cost_with_number.json").read_text(
                encoding="utf-8"
            )
        )
        errors = validate_message(bad)
        self.assertTrue(any("value" in e["path"] for e in errors), errors)
        bad_enum = json.loads(
            (ROOT / "Integration/SAR/v2/fixtures/negative/offer_wrong_cost_status_enum.json").read_text(
                encoding="utf-8"
            )
        )
        enum_errors = validate_message(bad_enum)
        self.assertTrue(any(e["keyword"] == "enum" and "NOT_MEASURED_UE" in e["message"] for e in enum_errors))

    def test_version_negotiation_explicit_reject(self) -> None:
        ok = negotiate_version("2.0", CONTRACT_VERSION)
        self.assertTrue(ok["accepted"])
        self.assertEqual(ok["status"], "NEGOTIATED")
        self.assertFalse(ok["silent_downgrade_allowed"])
        v1 = negotiate_version("1.0", "SPF-SAR-INTERFACE-1.0")
        self.assertFalse(v1["accepted"])
        self.assertEqual(v1["status"], "REJECTED_EXPLICIT")
        self.assertIn("UNSUPPORTED_CONTRACT_VERSION", v1["reason"])
        self.assertFalse(v1["silent_downgrade_allowed"])
        unknown = negotiate_version("9.9", "SPF-SAR-9.9")
        self.assertFalse(unknown["accepted"])
        self.assertEqual(unknown["status"], "REJECTED_EXPLICIT")

    def test_dependency_is_open_source_pinned_and_requirements_match(self) -> None:
        deps = dependency_audit()
        self.assertTrue(deps["all_present_open_source_mit_and_pinned"], deps)
        self.assertFalse(deps["vendor_code_copied"])
        self.assertFalse(deps["project_license_changed"])
        self.assertFalse(deps["paid_sdk_used"])
        self.assertTrue(REQUIREMENTS_PATH.is_file())
        lines = REQUIREMENTS_PATH.read_text(encoding="utf-8").splitlines()
        self.assertIn("jsonschema==4.26.0", lines)


class SarContractBehavioralTests(unittest.TestCase):
    def test_behavioral_corpus_is_covered_and_all_pass(self) -> None:
        declared = json.loads(BEHAVIORAL_PATH.read_text(encoding="utf-8"))
        self.assertEqual(declared["contract_version"], CONTRACT_VERSION)
        suite = run_behavioral_scenarios()
        self.assertEqual(suite["status"], "PASS", [s for s in suite["scenarios"] if not s["passed"]])
        self.assertEqual(suite["scenario_count"], declared["scenario_count"])
        self.assertEqual(suite["failed"], 0)
        self.assertTrue(suite["required_check_coverage_ok"])
        declared_ids = [s["id"] for s in declared["scenarios"]]
        result_ids = [s["id"] for s in suite["scenarios"]]
        self.assertEqual(declared_ids, result_ids)
        declared_map = {s["id"]: s["required_checks"] for s in declared["scenarios"]}
        for scenario in suite["scenarios"]:
            self.assertTrue(scenario["passed"], scenario["id"])
            self.assertTrue(all(scenario["checks"].values()), scenario["id"])
            for check in declared_map[scenario["id"]]:
                self.assertIn(check, scenario["checks"], (scenario["id"], check))
                self.assertTrue(scenario["checks"][check], (scenario["id"], check))
        required_ids = {
            "valid_offer_lifecycle_and_measured_credit",
            "duplicate_ids_idempotent_no_double_credit",
            "stale_epoch_and_missing_revision_refused",
            "unsupported_version_rejected",
            "locality_mismatch_rejected",
            "protected_support_release_denied",
            "mandatory_over_cap_explicit_refusal",
            "optional_aging_mandatory_first",
            "peak_overflow_and_mandatory_conflict",
            "owner_conflict_cancel_and_release",
            "late_ack_after_cancel_and_expiry_rejected",
            "failed_transition_no_credit",
            "capacity_shrink_overcommitted_no_new_allocations",
            "stale_ack_and_reconcile_state_guards",
        }
        self.assertEqual(set(result_ids), required_ids)


class SarContractMigrationAndEvidenceTests(unittest.TestCase):
    def test_migration_packet_mapping_and_incompatibilities(self) -> None:
        packet = json.loads(MIGRATION_PATH.read_text(encoding="utf-8"))
        self.assertEqual(packet["contract_version"], CONTRACT_VERSION)
        self.assertEqual(packet["status"], "PARTIAL")
        self.assertFalse(packet["sar_schema_match"])
        self.assertFalse(packet["runtime_integration"])
        self.assertEqual(packet["actuator_grant"], "NONE_IN_THIS_GATE")
        self.assertFalse(packet["automatic_actuator"])
        self.assertEqual(packet["sar_observed"]["pinned_commit"], SAR_PINNED_COMMIT)
        self.assertTrue(packet["sar_observed"]["read_only"])
        self.assertFalse(packet["sar_observed"]["sar_modified"])
        mapping = {m["concept"]: m for m in packet["field_mapping"]}
        for concept in (
            "authority",
            "contract_version_negotiation",
            "stable_ids_and_owner",
            "locality_representation",
            "cost_vector_units",
            "cost_status_semantics",
            "measured_vs_theoretical_savings",
            "validity_epoch",
            "predicates_protected_support_preconditions",
            "temporary_peak_reserve_before_allocate",
            "lifecycle_states_decision_enums",
            "ack_reconciliation_lifecycle",
            "idempotency_duplicates",
            "cancellation_expiry_owner_conflict",
            "protected_support_invariant",
            "overcommitted_capacity_shrink",
        ):
            self.assertIn(concept, mapping)
            for key in ("spf_v1", "spf_v2", "sar_mock", "migration"):
                self.assertTrue(mapping[concept].get(key), (concept, key))
        legacy_map = packet["enum_mappings"]["legacy_v1_fixture_cost_status_NOT_MEASURED_UE"]
        self.assertEqual(legacy_map["v2_status"], "NOT_MEASURED")
        self.assertEqual(legacy_map["v2_environment"], "UE_RUNTIME")
        self.assertIsNone(legacy_map["v2_value"])
        self.assertGreaterEqual(len(packet["incompatibilities"]), 8)
        self.assertIn("schema_match_not_claimed", json.dumps(packet["incompatibilities"]))
        validated = validate_migration_packet()
        self.assertEqual(validated["status"], "PASS", validated["checks"])
        self.assertTrue(all(validated["checks"].values()))
        self.assertIn("INC-001", validated["incompatibility_ids"])

    def test_sar_pinned_snapshot_hashes_match_without_modification(self) -> None:
        packet = json.loads(MIGRATION_PATH.read_text(encoding="utf-8"))
        obs = sar_pinned_observation(packet)
        self.assertTrue(obs["read_only"])
        self.assertFalse(obs["sar_modified_by_gate"])
        self.assertEqual(obs["pinned_commit"], SAR_PINNED_COMMIT)
        self.assertTrue(obs["all_pinned_blob_hashes_match"], obs["files"])
        self.assertGreaterEqual(len(obs["files"]), 8)
        self.assertEqual(packet["sar_observed"]["mock_contract_version"], "SAR-SPF-CONTRACT-MOCK-1.0")
        self.assertEqual(packet["sar_observed"]["mock_status"], "MOCK_VERIFIED_NOT_RUNTIME_INTEGRATION")
        self.assertIn("PARTIAL_SEMANTIC_MISMATCH", packet["sar_observed"]["compatibility_verdict"])

    def test_full_suite_reports_contract_verified_in_spf_without_overclaim(self) -> None:
        report = run_contract_gate()
        self.assertEqual(report["status"], "CONTRACT_VERIFIED_IN_SPF")
        self.assertEqual(report["gate"], "SPF-SAR-CONTRACT-1")
        self.assertEqual(report["contract_version"], CONTRACT_VERSION)
        self.assertEqual(report["schema_version"], "2.0")
        self.assertFalse(report["sar_schema_match"])
        self.assertFalse(report["runtime_integration"])
        self.assertEqual(report["actuator_grant"], "NONE_IN_THIS_GATE")
        self.assertFalse(report["automatic_actuator"])
        self.assertTrue(report["sar_untouched_read_only"])
        self.assertEqual(report["legacy_defect_reproduction"]["status"], "REPRODUCED")
        self.assertEqual(report["legacy_defect_reproduction"]["error_count"], 2)
        self.assertEqual(report["fixture_validation"]["status"], "PASS")
        self.assertEqual(report["behavioral_state_machine"]["status"], "PASS")
        self.assertEqual(report["migration_packet"]["status"], "PASS")
        json.dumps(report, allow_nan=False)


if __name__ == "__main__":
    unittest.main()
