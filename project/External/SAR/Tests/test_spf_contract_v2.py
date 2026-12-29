from __future__ import annotations

import copy
import json
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from sar import spf_contract_v2 as v2  # noqa: E402


class TestSpfContractV2ProvenanceAndSchema(unittest.TestCase):
    def test_vendored_snapshot_self_audit_and_migration_hashes(self):
        prov = v2.provenance_audit(cross_repo=False)
        self.assertEqual(prov["status"], "PASS", prov)
        self.assertEqual(prov["pinned_spf_commit"], v2.PINNED_SPF_COMMIT)
        self.assertEqual(prov["entries_checked"], 34)
        self.assertEqual(prov["hash_mismatches"], [])
        self.assertEqual(v2._sha256(v2.SCHEMA_PATH),
                         "3de6de13580f74fac2fe01988f0939669bb377032f975aa0e69560fe22e19563")
        packet = v2._load(v2.MIGRATION_PATH)
        self.assertEqual(packet["status"], "PARTIAL")
        self.assertFalse(packet["sar_schema_match"])
        self.assertFalse(packet["runtime_integration"])
        self.assertEqual(packet["actuator_grant"], "NONE_IN_THIS_GATE")
        self.assertFalse(packet["automatic_actuator"])
        mig = v2.migration_packet_audit()
        self.assertTrue(mig["pass"], mig)
        self.assertEqual(mig["incompatibility_ids"], [f"INC-{i:03d}" for i in range(1, 13)])
        self.assertEqual(len(packet["migration_actions_for_sar"]), 8)
        # Vendored copy really is the pinned artifact, not a hand-rewritten subset.
        schema = v2.load_schema()
        self.assertEqual(schema["properties"]["schema_version"]["const"], "2.0")
        self.assertEqual(schema["properties"]["contract_version"]["const"], "SPF-SAR-2.0")
        self.assertEqual(len(packet["spf_artifacts"]["v2_schema"]["sha256"]), 64)
        self.assertTrue(schema.get("allOf"))
        self.assertTrue(schema.get("$defs"))

    def test_cross_repo_snapshot_provenance_read_only(self):
        spf = Path("C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework")
        if not (spf / ".git").exists():
            self.skipTest("SPF checkout unavailable for read-only cross-repo audit")
        audit = v2.cross_repo_provenance_check()
        self.assertTrue(audit["checked"])
        self.assertEqual(audit["status"], "PASS", audit)
        self.assertEqual(audit["resolved_commit"], v2.PINNED_SPF_COMMIT)
        self.assertTrue(audit["commit_resolves_uniquely"])
        self.assertEqual(audit["entries_checked"], 34)
        self.assertEqual(audit["mismatches"], [])

    def test_schema_meta_validation_and_pinned_mit_validator(self):
        meta = v2.schema_meta_validation()
        self.assertEqual(meta["status"], "PASS", meta)
        self.assertEqual(meta["resolved_validator"], "Draft202012Validator")
        self.assertIn("2020-12", meta["declared_draft"])
        deps = v2.dependency_audit()
        self.assertEqual(deps["status"], "PASS", deps)
        self.assertTrue(deps["all_open_source_mit"])
        self.assertTrue(deps["requirements_match"])
        js = next(d for d in deps["dependencies"] if d["name"] == "jsonschema")
        self.assertEqual(js["installed_version"], "4.26.0")
        self.assertIn("MIT", js["license_metadata"].upper())
        # Real validator rejects a synthetic schema-invalid document.
        self.assertTrue(v2.validate_message({"schema_version": "2.0"}))

    def test_all_26_fixtures_expected_outcomes_and_diagnostics(self):
        corpus = v2.validate_fixture_corpus()
        self.assertEqual(corpus["status"], "PASS", corpus.get("fixtures"))
        self.assertEqual(corpus["fixture_count"], 26)
        self.assertEqual(corpus["declared_count"], 26)
        self.assertEqual(corpus["positive_count"], 10)
        self.assertEqual(corpus["negative_count"], 16)
        self.assertTrue(corpus["all_matched"])
        for fx in corpus["fixtures"]:
            self.assertTrue(fx["matched"], fx)
            if fx["expected_valid"]:
                self.assertTrue(fx["actual_valid"])
                self.assertEqual(fx["errors"], [])
            else:
                self.assertFalse(fx["actual_valid"])
                self.assertTrue(fx["diagnostic_match"], fx)
                self.assertTrue(fx["errors"])
                joined = " ".join(e["path"] for e in fx["errors"])
                self.assertIn(fx["expected_error_path_contains"], joined, fx["path"])
                if fx["expected_keyword_contains"]:
                    self.assertTrue(any(e["keyword"] == fx["expected_keyword_contains"]
                                        for e in fx["errors"]), fx["path"])

    def test_legacy_v1_fixture_defect_reproduced_not_mutated(self):
        legacy = v2.reproduce_legacy_v1_defect()
        self.assertEqual(legacy["status"], "REPRODUCED", legacy)
        self.assertEqual(legacy["error_count"], 2)
        self.assertEqual([e["path"] for e in legacy["errors"]],
                         ["physical_operations/1/measured_cost/status",
                          "safe_adaptation_options/0/measured_cost/status"])
        self.assertTrue(all("NOT_MEASURED_UE" in e["message"] for e in legacy["errors"]))
        packet = v2._load(v2.MIGRATION_PATH)
        self.assertEqual(legacy["legacy_schema_sha256"],
                         packet["spf_artifacts"]["legacy_v1_schema"]["sha256"])
        self.assertEqual(legacy["legacy_fixture_sha256"],
                         packet["spf_artifacts"]["legacy_v1_fixture"]["sha256"])
        mapping = legacy["mapping"]
        self.assertEqual(mapping["v2_status"], "NOT_MEASURED")
        self.assertEqual(mapping["v2_environment"], "UE_RUNTIME")
        self.assertIsNone(mapping["v2_value"])
        self.assertIsNone(mapping["v2_confidence"])
        self.assertIsNone(mapping["v2_sample_age_s"])
        fixture = v2._load(v2.LEGACY_FIXTURE_PATH)
        self.assertEqual(fixture["schema_version"], "1.0")
        statuses = {
            fixture["physical_operations"][1]["measured_cost"]["status"],
            fixture["safe_adaptation_options"][0]["measured_cost"]["status"],
        }
        self.assertEqual(statuses, {"NOT_MEASURED_UE"})

    def test_cross_repo_baseline_and_game_read_only_audit(self):
        script = ROOT / "Tools" / "audit_spf_adapter_v2_cross_repo.py"
        p = subprocess.run([sys.executable, str(script)], stdout=subprocess.PIPE,
                           stderr=subprocess.PIPE, text=True, encoding="utf-8", timeout=120)
        self.assertEqual(p.returncode, 0, p.stdout[-2000:] + p.stderr[-1000:])
        audit = json.loads(p.stdout)
        self.assertEqual(audit["status"], "PASS", audit)
        self.assertEqual(audit["spf_cross_repo"]["status"], "PASS")
        self.assertEqual(audit["spf_cross_repo"]["entries_checked"], 34)
        self.assertEqual(audit["sar_baseline"]["expected_base_commit"],
                         "bbed321a4012885e7138f7a50497f9ff4a917856")
        self.assertTrue(audit["sar_baseline"]["expected_base_is_ancestor_of_preflight"])
        self.assertEqual(audit["sar_baseline"]["status"], "PASS")
        self.assertEqual(len(audit["sar_baseline"]["pinned_baseline_blob_hashes"]), 10)
        self.assertEqual(audit["sar_baseline"]["pinned_baseline_hash_mismatches"], [])
        self.assertIn(audit["game_read_only_observation"]["status"],
                      {"OBSERVED_READ_ONLY", "NOT_INSPECTED"})


class TestSpfContractV2BehavioralAndBoundary(unittest.TestCase):
    def test_14_canonical_behavioral_scenarios_through_real_sar_adapter(self):
        declared = v2._load(v2.BEHAVIORAL_PATH)
        suite = v2.run_behavioral_scenarios()
        self.assertEqual(suite["status"], "PASS", [s for s in suite["scenarios"] if not s["passed"]])
        self.assertEqual(suite["scenario_count"], 14)
        self.assertEqual(suite["declared_count"], 14)
        self.assertEqual(suite["passed"], 14)
        self.assertEqual(suite["failed"], 0)
        self.assertTrue(suite["required_check_coverage_ok"])
        self.assertEqual([s["id"] for s in suite["scenarios"]],
                         [s["id"] for s in declared["scenarios"]])
        for got, want in zip(suite["scenarios"], declared["scenarios"]):
            self.assertTrue(got["passed"], got)
            self.assertEqual(got["failed_checks"], [])
            for req in want["required_checks"]:
                self.assertTrue(got["checks"][req], (got["id"], req))

    def test_additional_sar_regressions_and_no_actuator_boundary(self):
        extra = v2.run_additional_regressions()
        self.assertEqual(extra["status"], "PASS", extra)
        self.assertEqual(extra["passed"], extra["case_count"])
        self.assertGreaterEqual(extra["case_count"], 6)
        for case in extra["cases"]:
            self.assertTrue(case["passed"], case)
        # No physical actuator path exists in the canonical adapter implementation.
        src = (ROOT / "Core" / "src" / "SpfContractV2.cpp").read_text(encoding="utf-8")
        hdr = (ROOT / "Core" / "include" / "sar" / "SpfContractV2.h").read_text(encoding="utf-8")
        combined = src + "\n" + hdr
        for forbidden in ("ActuatorRegistry", "MockActuator", "AdaptiveController",
                          "Dispatch(", "CreatePhysics", "SetCVar", "Unreal"):
            self.assertNotIn(forbidden, combined)
        self.assertIn('"automatic_actuator", false', src)
        self.assertIn('"protected_support_released", false', src)
        self.assertIn('"physical_caps_modified", false', src)

    def test_real_wire_boundary_messages_decoded_and_generated_decisions_valid(self):
        boundary = v2.validated_boundary_messages()
        self.assertEqual(boundary["status"], "PASS", boundary)
        self.assertEqual(len(boundary["messages"]), 10)
        notice = boundary["generated_sar_capacity_shrink_notice"]
        self.assertEqual(notice["status"], "PASS")
        self.assertEqual(notice["message_type"], "CAPACITY_SHRINK")
        self.assertEqual(notice["owner_role"], "SAR")
        self.assertTrue(notice["schema_valid"])
        self.assertTrue(notice["canonical_roundtrip_preserves_fields"])
        self.assertFalse(notice["forced_deallocation_allowed"])
        self.assertFalse(notice["new_allocations_allowed_when_overcommitted"])
        checked_outputs = [m for m in boundary["messages"] if m["output_checked"]]
        self.assertGreaterEqual(len(checked_outputs), 3)
        for m in checked_outputs:
            self.assertTrue(m["output_passed"], m)
        all_negative = [x for x in boundary["negative_fixtures_rejected"]]
        self.assertEqual(len(all_negative), 16)
        self.assertTrue(all(x["rejected_schema"] for x in all_negative))

        offer = v2.load_fixture("Integration/SAR/v2/fixtures/positive/offer_optional_preload.json")
        with v2.BridgeSession() as m:
            r = m.wire_apply("submit_offer", offer)
            self.assertTrue(r["ok"], r)
            self.assertTrue(r["schema_valid"])
            self.assertTrue(r["output_validation"]["checked"])
            self.assertTrue(r["output_validation"]["passed"])
            decision = r["result"]["sar_decision"]
            self.assertEqual(decision["message_type"], "DECISION")
            self.assertEqual(decision["owner"]["owner_role"], "SAR")
            self.assertEqual(decision["authority"]["authority_grant"], "NONE_IN_THIS_GATE")
            self.assertFalse(decision["automatic_actuator"])
            self.assertFalse(decision["physical_caps_modified"])
            self.assertFalse(decision["protected_support_released"])
            encoded = v2.encode_message(decision)
            self.assertEqual(v2.decode_message(encoded), decision)
            self.assertEqual(v2.decode_message(v2.encode_message(offer)), offer)
            # Negative schema fixture is rejected at the boundary before any ledger change.
            bad = v2.load_fixture("Integration/SAR/v2/fixtures/negative/offer_missing_units.json")
            r_bad = m.wire_apply("submit_offer", bad)
            self.assertFalse(r_bad["ok"])
            self.assertEqual(r_bad["code"], "SCHEMA_VALIDATION_FAILED")
            self.assertEqual(len(m.state()["offers"]), 1)

    def test_unsupported_version_explicit_reject_no_silent_downgrade(self):
        offer = v2.load_fixture("Integration/SAR/v2/fixtures/positive/offer_optional_preload.json")
        for schema_v, contract_v, reason_part in (
            ("1.0", "SPF-SAR-INTERFACE-1.0", "V1"),
            ("2.0", "SPF-SAR-9.9", "UNSUPPORTED_CONTRACT_VERSION"),
        ):
            neg = v2.negotiate_version(schema_v, contract_v)
            self.assertFalse(neg["accepted"])
            self.assertEqual(neg["status"], "REJECTED_EXPLICIT")
            self.assertIn(reason_part, neg["reason"])
            self.assertFalse(neg["silent_downgrade_allowed"])
        bad = copy.deepcopy(offer)
        bad["schema_version"] = "1.0"
        bad["contract_version"] = "SPF-SAR-INTERFACE-1.0"
        with v2.BridgeSession() as m:
            r = m.wire_apply("submit_offer", bad)
            self.assertTrue(r["ok"])
            self.assertEqual(r["result"]["status"], "REJECTED_EXPLICIT")
            self.assertIn("V1", r["result"]["reason"])
            self.assertFalse(r["result"]["downgraded"])
            self.assertEqual(m.state()["offers"], {})

    def test_full_gate_status_and_scope_flags(self):
        gate = v2.run_contract_gate(cross_repo=False)
        self.assertEqual(gate["status"], "SAR_ADAPTER_V2_VERIFIED", gate["checks"])
        self.assertTrue(all(gate["checks"].values()), gate["checks"])
        flags = gate["local_flags"]
        self.assertTrue(flags["SAR_V2_SCHEMA_VALIDATED"])
        self.assertFalse(flags["SAR_SCHEMA_MATCH"])
        self.assertFalse(flags["SAR_SCHEMA_MATCH_claimed"])
        self.assertFalse(flags["runtime_integration"])
        self.assertEqual(flags["actuator_grant"], "NONE_IN_THIS_GATE")
        self.assertFalse(flags["automatic_actuator"])


if __name__ == "__main__":
    unittest.main()
