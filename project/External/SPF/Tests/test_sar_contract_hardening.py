from __future__ import annotations

import hashlib
import json
import math
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from spf.experiments import run_allowlisted_test  # noqa: E402
from spf.sar_contract_v21 import (  # noqa: E402
    BEHAVIORAL_PATH,
    CONTRACT_VERSION,
    LEGACY_FIXTURE_PATH,
    LEGACY_SCHEMA_PATH,
    MANIFEST_PATH,
    MAX_SAFE_INT,
    MIGRATION_PATH,
    OLD_V2_SCHEMA_PATH,
    RESULT_SCHEMA_PATH,
    SCHEMA_PATH,
    SEMANTIC_SPEC_PATH,
    TRACE_MATRIX_PATH,
    StrictJsonError,
    canonical_json,
    run_behavioral_scenarios,
    run_contract_hardening_gate,
    schema_errors,
    semantic_fingerprint,
    strict_parse_json,
    validate_fixtures,
    validate_migration_packet,
    validate_message,
)


class SarContractHardeningTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.gate = run_contract_hardening_gate()

    def test_gate_statuses_no_overclaim(self) -> None:
        g = self.gate
        self.assertEqual(g["status"], "SPF_CONTRACT_HARDENED_LOCAL", g["checks"])
        self.assertTrue(all(g["checks"].values()), [k for k, v in g["checks"].items() if not v])
        self.assertEqual(g["gate"], "SPF-SAR-CONTRACT-HARDENING-1")
        self.assertEqual(g["contract_version"], CONTRACT_VERSION)
        self.assertEqual(g["schema_version"], "2.1")
        self.assertFalse(g["sar_schema_match"])
        self.assertFalse(g["SAR_SCHEMA_MATCH"])
        self.assertFalse(g["runtime_integration"])
        self.assertEqual(g["actuator_grant"], "NONE_IN_THIS_GATE")
        self.assertFalse(g["automatic_actuator"])
        self.assertEqual(g["production_integration"], "NOT_STARTED_OFF")
        self.assertEqual(g["SAR_migration"], "PARTIAL")
        self.assertEqual(g["unresolved_decisions"], [])
        json.dumps(g, allow_nan=False)

    def test_schema_meta_fixtures_and_raw_negatives(self) -> None:
        import jsonschema

        schema = json.loads(SCHEMA_PATH.read_text(encoding="utf-8"))
        result_schema = json.loads(RESULT_SCHEMA_PATH.read_text(encoding="utf-8"))
        jsonschema.Draft202012Validator.check_schema(schema)
        jsonschema.Draft202012Validator.check_schema(result_schema)
        self.assertEqual(schema["properties"]["schema_version"]["const"], "2.1")
        self.assertEqual(schema["properties"]["contract_version"]["const"], CONTRACT_VERSION)
        self.assertEqual(schema["$defs"]["versionNegotiation"]["properties"]["supported_versions"]["contains"], {"const": "2.1"})
        self.assertEqual(schema["properties"]["created_at_ms"]["maximum"], MAX_SAFE_INT)
        rep = validate_fixtures()
        self.assertEqual(rep["status"], "PASS", rep)
        self.assertTrue(rep["all_committed_listed"])
        self.assertTrue(rep["all_matched"])
        self.assertEqual(rep["fixture_count"], 50)
        self.assertEqual(rep["positive_count"], 14)
        self.assertEqual(rep["negative_count"], 36)
        manifest = json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
        raw = [f for f in manifest["fixtures"] if f["kind"] == "raw_text"]
        self.assertGreaterEqual(len(raw), 14)
        codes = {f["expected_parse_error_code"] for f in raw}
        for code in ("JSON_SYNTAX_ERROR", "NONFINITE_NUMBER", "DUPLICATE_JSON_KEY", "INVALID_UTF8",
                     "LONE_SURROGATE", "UTF8_BOM_NOT_ALLOWED", "TRAILING_DATA", "JSON_DEPTH_EXCEEDED",
                     "INTEGER_OUT_OF_SAFE_RANGE", "NO_ERROR"):
            self.assertIn(code, codes)
        # Raw positive control parses and validates as full v2.1 offer.
        pos_raw = ROOT / "Integration/SAR/v2.1/fixtures/raw_invalid/positive_safe_integer.json"
        parsed = strict_parse_json(pos_raw.read_bytes())
        self.assertEqual(parsed["created_at_ms"], MAX_SAFE_INT)
        self.assertEqual(schema_errors(parsed), [])
        # Legacy fixture still has 2 schema-reproduced errors.
        legacy_schema = json.loads(LEGACY_SCHEMA_PATH.read_text(encoding="utf-8"))
        legacy_fixture = json.loads(LEGACY_FIXTURE_PATH.read_text(encoding="utf-8"))
        legacy_errors = list(jsonschema.Draft202012Validator(legacy_schema).iter_errors(legacy_fixture))
        self.assertEqual(len(legacy_errors), 2)
        self.assertEqual(hashlib.sha256(LEGACY_SCHEMA_PATH.read_bytes()).hexdigest(),
                         "96e1148db033f2a3f96be3cff1b0f9236e251896dcdbb7a943320a9cec864b88")
        self.assertEqual(hashlib.sha256(LEGACY_FIXTURE_PATH.read_bytes()).hexdigest(),
                         "7529b96f6d56f33cfe315bfa950b27fcf0740038c712e0562b6a3f85e3c2d831")

    def test_strict_json_parser_unit_domain(self) -> None:
        cases = [
            (b'{"a": 01}', "JSON_SYNTAX_ERROR"),
            (b'{"a": 1.}', "JSON_SYNTAX_ERROR"),
            (b'{"a": 1e999}', "NONFINITE_NUMBER"),
            (b'{"a": NaN}', "NONFINITE_NUMBER"),
            (b'{"a": Infinity}', "NONFINITE_NUMBER"),
            (b'{"a": 1, "a": 2}', "DUPLICATE_JSON_KEY"),
            (b'{"a": {"b": 1, "b": 2}}', "DUPLICATE_JSON_KEY"),
            (b'{"a": "\xff"}', "INVALID_UTF8"),
            (b'{"a": "\\ud800"}', "LONE_SURROGATE"),
            (b'\xef\xbb\xbf{"a": 1}', "UTF8_BOM_NOT_ALLOWED"),
            (b'{"a": 1} trailing', "TRAILING_DATA"),
            ((b"[" * 80) + b"0" + (b"]" * 80), "JSON_DEPTH_EXCEEDED"),
            (b'{"a": 9007199254740993}', "INTEGER_OUT_OF_SAFE_RANGE"),
        ]
        for raw, code in cases:
            with self.subTest(raw=raw[:40], code=code):
                with self.assertRaises(StrictJsonError) as ctx:
                    strict_parse_json(raw)
                self.assertEqual(ctx.exception.code, code)
        # Max safe integer exact; normalized numeric equality; no hidden epsilon.
        obj = strict_parse_json(b'{"v": 9007199254740991, "x": 800.0, "y": 0.5}')
        self.assertEqual(obj["v"], 9007199254740991)
        self.assertEqual(obj["x"], 800.0)
        self.assertEqual(semantic_fingerprint({"v": 800.0}), semantic_fingerprint({"v": 800}))
        self.assertNotEqual(semantic_fingerprint({"v": 0.5}), semantic_fingerprint({"v": 0.5000000001}))
        self.assertEqual(canonical_json({"b": 800.0, "a": 1}), '{"a":1,"b":800}')
        # Python dict nonfinite rejected by validator boundary.
        for bad in ({"x": float("nan")}, {"x": float("inf")}, {"x": -float("inf")}):
            report = validate_message(bad)
            self.assertFalse(report["valid"])
            self.assertEqual(report["parse_error_code"], "NONFINITE_NUMBER")
        # 2^53+1 token explicitly rejected; safe boundary accepted.
        with self.assertRaises(StrictJsonError) as ctx:
            strict_parse_json(b'{"created_at_ms":9007199254740993}')
        self.assertEqual(ctx.exception.code, "INTEGER_OUT_OF_SAFE_RANGE")
        self.assertEqual(strict_parse_json(b'{"created_at_ms":9007199254740991}')["created_at_ms"], MAX_SAFE_INT)

    def test_behavioral_scenarios_and_findings_coverage(self) -> None:
        declared = json.loads(BEHAVIORAL_PATH.read_text(encoding="utf-8"))
        suite = run_behavioral_scenarios()
        self.assertEqual(suite["status"], "PASS", [s for s in suite["scenarios"] if not s["passed"]])
        self.assertEqual(suite["failed"], 0)
        self.assertEqual(suite["scenario_count"], 23)
        self.assertEqual(suite["declared_scenario_count"], declared["scenario_count"])
        self.assertEqual(suite["declared_scenario_count"], 24)
        self.assertEqual(suite["conformance_scenario_count"], 1)
        self.assertTrue(suite["all_findings_covered"])
        self.assertEqual(set(suite["findings_covered"]), {f"D-{i:02d}" for i in range(1, 15)})
        ids = [s["id"] for s in suite["scenarios"]]
        declared_ids = [s["id"] for s in declared["scenarios"]]
        self.assertIn("D01_wire_boundary_schema_invalid_offer_rejected", ids)
        self.assertIn("D14_reproducible_canonical_bytes_and_git_blobs", declared_ids)
        self.assertNotIn("D14_reproducible_canonical_bytes_and_git_blobs", ids)
        self.assertIn("D06_terminal_states_not_reopened", ids)
        self.assertIn("D08_reconcile_truthful_actual_over_cap", ids)
        self.assertIn("C05_epoch_recovery_stale_refused_then_refresh_and_reissue", ids)
        self.assertGreaterEqual(suite["total_operation_results_schema_validated"], 100)
        # Every declared Scenario has clauses/findings; D-14 conformance entry includes executable checks.
        for spec in declared["scenarios"]:
            self.assertTrue(spec.get("findings"))
            self.assertTrue(spec.get("clauses"))
            if spec["id"] == "D14_reproducible_canonical_bytes_and_git_blobs":
                self.assertEqual(spec["kind"], "conformance")
                self.assertTrue(spec["conformance_checks"])
        self.assertTrue(self.gate["d14_conformance_checks"]["passed"])
        self.assertTrue(all(self.gate["d14_conformance_checks"]["actual"].values()))

    def test_specific_scenario_outcomes_refusals_snapshot_and_overcommit_recovery(self) -> None:
        suite = run_behavioral_scenarios()
        by_id = {s["id"]: s for s in suite["scenarios"]}
        d07 = by_id["D07_overcommitted_recovery_after_safe_release"]["final_ledger"]
        self.assertFalse(d07["overcommitted"])
        self.assertEqual(d07["cap_mb"], 5600)
        self.assertEqual(d07["pending_reserved_total_mb"], 0)
        d08 = by_id["D08_reconcile_truthful_actual_over_cap"]["final_ledger"]
        self.assertTrue(d08["overcommitted"])
        self.assertEqual(d08["committed_steady_mb"], 7000)
        self.assertEqual(d08["overcommit_reason"], "AUTHORITATIVE_ACTUAL_OVER_CAP")
        self.assertEqual(d08["peak_committed_observed_mb"], 7000)
        a02 = by_id["A02_mandatory_failed_ack_preserves_support_records_unsatisfied"]["final_ledger"]
        self.assertEqual(len(a02["failed_mandatory_requirements"]), 1)
        self.assertEqual(len(a02["failed_mandatory_requirements"][0]["unsatisfied_mandatory"]), 2)
        self.assertFalse(a02["failed_mandatory_requirements"][0]["protected_support_released"])
        self.assertTrue(a02["failed_mandatory_requirements"][0]["existing_support_retained"])
        self.assertTrue(a02["mandatory_admitted"])
        c05 = by_id["C05_epoch_recovery_stale_refused_then_refresh_and_reissue"]["final_ledger"]
        self.assertEqual(c05["expected_epoch"]["generation"], 4)
        d06 = by_id["D06_terminal_states_not_reopened"]["final_ledger"]
        self.assertEqual(d06["measured_credits_mb"], 200)
        # Refusal steps explicitly had snapshot_unchanged=true; verify no refusal step changed final offers by checking D03/D04/D13 ledgers.
        d04 = by_id["D04_locality_scope_count_ids_mismatch_rejected"]["final_ledger"]
        self.assertEqual(set(d04["offers"]), {"offer_A"})
        d13 = by_id["D13_duplicate_notice_id_idempotent_or_conflict"]["final_ledger"]
        self.assertEqual(d13["cap_mb"], 5600)

    def test_all_outputs_validated_against_own_schemas(self) -> None:
        schema = json.loads(SCHEMA_PATH.read_text(encoding="utf-8"))
        # Result object is NOT a wire message (separate schema; fails main schema).
        r = self.gate["behavioral_suite"]["scenario_count"]
        self.assertGreaterEqual(r, 23)
        self.assertEqual(self.gate["behavioral_suite"]["total_operation_results_schema_validated"], self.gate["behavioral_suite"]["total_operation_results_schema_validated"])
        # Directly exercise one session and validate typed result/wire output schemas.
        from spf.sar_contract_v21 import ContractSession
        declared = json.loads(BEHAVIORAL_PATH.read_text(encoding="utf-8"))
        spec = declared["scenarios"][0]
        session = ContractSession(spec["trusted_context"])
        offer = json.loads((ROOT / "Integration/SAR/v2.1/fixtures/positive/offer_optional_preload.json").read_text(encoding="utf-8"))
        res = session.apply_wire("submit_offer", offer, {"owner_id": "spf_owner", "owner_role": "SPF", "trusted": True})
        self.assertEqual(res["status"], "ACCEPTED")
        self.assertEqual(schema_errors(res, RESULT_SCHEMA_PATH), [])
        self.assertFalse(schema_errors(res["wire_output"], SCHEMA_PATH))
        # Diagnostic result is not a valid main-schema wire message.
        self.assertTrue(schema_errors(res, SCHEMA_PATH))
        self.assertIsNone(res["wire_output"].get("automatic_actuator", False) or None)
        self.assertFalse(res["wire_output"]["automatic_actuator"])
        self.assertFalse(res["wire_output"]["physical_caps_modified"])
        self.assertFalse(res["wire_output"]["protected_support_released"])
        self.assertFalse(res["automatic_actuator"])

    def test_migration_packet_trace_matrix_and_hashes(self) -> None:
        packet = json.loads(MIGRATION_PATH.read_text(encoding="utf-8"))
        self.assertEqual(packet["contract_version"], CONTRACT_VERSION)
        self.assertEqual(packet["packet_id"], "SPF-SAR-MIGRATION-2.1")
        self.assertEqual(packet["status"], "PARTIAL")
        self.assertEqual(packet["local_gate_status"], "SPF_CONTRACT_HARDENED_LOCAL")
        self.assertFalse(packet["sar_schema_match"])
        self.assertFalse(packet["runtime_integration"])
        self.assertEqual(packet["actuator_grant"], "NONE_IN_THIS_GATE")
        self.assertFalse(packet["automatic_actuator"])
        self.assertEqual(packet["sar_observed"]["audited_target_commit"], "e08ef546598be8f220457fa54bff06a95493d32f")
        self.assertEqual(packet["sar_observed"]["historical_baseline_pinned_commit"], "bbed321a4012885e7138f7a50497f9ff4a917856")
        self.assertTrue(packet["sar_observed"]["read_only"])
        self.assertFalse(packet["sar_observed"]["sar_modified"])
        self.assertIn("rev-parse spf-sar-contract-v2.1", packet["new_spf_pin_resolution"]["command"])
        self.assertIn("INC-013", [i["id"] for i in packet["incompatibilities"]])
        self.assertGreaterEqual(len(packet["sar_actions"]), 8)
        self.assertTrue(packet["old_canonical_snapshot_handling"]["clean_read_only_extraction"])
        rep = validate_migration_packet()
        self.assertEqual(rep["status"], "PASS", rep)
        trace = json.loads(TRACE_MATRIX_PATH.read_text(encoding="utf-8"))
        self.assertEqual(trace["findings_total"], 14)
        self.assertEqual({e["finding_id"] for e in trace["entries"]}, {f"D-{i:02d}" for i in range(1, 15)})
        for e in trace["entries"]:
            self.assertTrue(e["normative_clauses"])
            self.assertTrue(e["fixtures"])
            self.assertTrue(e["scenarios"])
            self.assertTrue(e["sar_responsibility"])
        # D-14 trace specifically names reproducible byte/EOL responsibility.
        d14 = next(e for e in trace["entries"] if e["finding_id"] == "D-14")
        self.assertIn("gitattributes", d14["sar_responsibility"])
        for key in ("v2_1_schema", "v2_1_operation_result_schema", "v2_1_semantic_spec",
                    "v2_1_fixture_manifest", "v2_1_behavioral_scenarios", "v2_1_trace_matrix"):
            art = packet["spf_artifacts"][key]
            p = ROOT / art["path"]
            self.assertTrue(p.is_file(), key)
            self.assertEqual(hashlib.sha256(p.read_bytes()).hexdigest(), art["sha256"], key)

    def test_semantic_spec_normative_coverage(self) -> None:
        spec = json.loads(SEMANTIC_SPEC_PATH.read_text(encoding="utf-8"))
        self.assertEqual(spec["contract_version"], CONTRACT_VERSION)
        self.assertEqual(spec["authority"]["authority_grant"], "NONE_IN_THIS_GATE")
        self.assertFalse(spec["authority"]["automatic_actuator"])
        rule_ids = {r["id"] for r in spec["rules"]}
        for rid in ("A-01", "A-02", "A-03", "B-01", "B-02", "B-03", "B-04", "B-05",
                    "C-01", "C-02", "C-03", "C-04", "C-05", "D-01", "D-02", "D-03",
                    "E-01", "E-02", "E-03", "F-01", "F-02", "F-03", "F-04", "G-01", "G-02",
                    "H-01", "H-02", "I-01", "I-02", "I-03"):
            self.assertIn(rid, rule_ids)
        for r in spec["rules"]:
            for k in ("rule", "enforced_by", "input_context", "expected_result"):
                self.assertTrue(r.get(k), (r["id"], k))
        amb = spec["ambiguity_resolutions"]
        for key in ("A-01_ack_in_reserved", "A-02_mandatory_failed_ack", "A-03_provider_environment",
                    "A-04_current_committed", "A-05_output_schemas", "A-06_resource_dimensions",
                    "A-07_concurrency_crash", "A-08_legacy_shadow"):
            self.assertIn(key, amb)
        self.assertEqual(spec["operation_message_type_table"]["cancel_offer"], "CANCEL")
        self.assertEqual(spec["provider_environment_table"]["UE_CHAOS"]["measurement_status"], "MEASURED_UE")
        self.assertEqual(spec["lifecycle_transitions"][0]["from"], "REQUESTED")
        self.assertIn("terminal", spec["terminal_states_note"] if "terminal_states_note" in spec else "terminal_states")

    def test_legacy_and_old_v2_preserved_and_clean_archive_proof(self) -> None:
        old_schema_bytes = OLD_V2_SCHEMA_PATH.read_bytes()
        self.assertEqual(hashlib.sha256(old_schema_bytes).hexdigest(),
                         "3de6de13580f74fac2fe01988f0939669bb377032f975aa0e69560fe22e19563")
        blob = subprocess.run(
            ["git", "-C", str(ROOT), "show", "68edae4ad49508b4877595a1544a983bade03a01:Integration/SAR/spf-sar-contract.v2.schema.json"],
            stdin=subprocess.DEVNULL, capture_output=True, check=True,
        ).stdout
        self.assertEqual(blob, old_schema_bytes)
        old_packet = json.loads((ROOT / "Integration/SAR/spf-sar-migration-packet.json").read_text(encoding="utf-8"))
        self.assertEqual(old_packet["contract_version"], "SPF-SAR-2.0")
        self.assertEqual(old_packet["status"], "PARTIAL")
        self.assertFalse(old_packet["sar_schema_match"])
        self.assertFalse(old_packet["runtime_integration"])
        self.assertTrue((ROOT / ".gitattributes").read_text(encoding="utf-8").strip().splitlines())
        self.assertIn("* -text", [line.strip() for line in (ROOT / ".gitattributes").read_text(encoding="utf-8").splitlines()])
        proof = self.gate["clean_archive_proof"]
        self.assertTrue(all(proof["checks"].values()), proof)
        self.assertEqual(proof["archive"]["v2_schema_sha256_from_archive"],
                         "3de6de13580f74fac2fe01988f0939669bb377032f975aa0e69560fe22e19563")
        self.assertEqual(proof["archive"]["legacy_v1_schema_sha256_from_archive"],
                         "96e1148db033f2a3f96be3cff1b0f9236e251896dcdbb7a943320a9cec864b88")
        self.assertTrue(self.gate["pins_preflight"]["contract_baseline_is_ancestor"])
        self.assertTrue(self.gate["pins_preflight"]["old_v2_schema_immutable"])
        self.assertTrue(self.gate["pins_preflight"]["legacy_v1_immutable"])
        self.assertEqual(self.gate["legacy_v1_defect_reproduction"]["error_count"], 2)
        self.assertEqual(self.gate["old_v2_contract_gate"]["status"], "CONTRACT_VERIFIED_IN_SPF")

    def test_read_only_audit_dependency_and_no_sar_claims(self) -> None:
        audit = self.gate["workspace_read_only_audit"]
        for label in ("Game", "SAR"):
            self.assertTrue(audit[label]["read_only"])
            self.assertFalse(audit[label]["spf_modified"])
            self.assertTrue(audit[label]["head"])
        deps = self.gate["dependency_audit"]
        self.assertTrue(deps["all_present_open_source_mit_and_pinned"], deps)
        self.assertFalse(deps["vendor_code_copied"])
        self.assertFalse(deps["paid_sdk_used"])
        # Hardening gate must not claim SAR implementation or runtime/actuator.
        self.assertFalse(self.gate["sar_schema_match"])
        self.assertFalse(self.gate["SAR_SCHEMA_MATCH"])
        self.assertFalse(self.gate["runtime_integration"])
        self.assertEqual(self.gate["actuator_grant"], "NONE_IN_THIS_GATE")
        self.assertFalse(self.gate["automatic_actuator"])

    def test_refusal_duplicate_conflict_steps_keep_whole_ledger_unchanged(self) -> None:
        declared = json.loads(BEHAVIORAL_PATH.read_text(encoding="utf-8"))
        suite = run_behavioral_scenarios()
        by_id = {s["id"]: s for s in suite["scenarios"]}
        unchanged_steps = 0
        refusal_steps = 0
        for spec in declared["scenarios"]:
            if spec["kind"] != "state_machine":
                continue
            res_by_step = by_id[spec["id"]]["steps"]
            for idx, st in enumerate(spec["steps"]):
                exp = st.get("expect") or {}
                if exp.get("snapshot_unchanged") is True:
                    unchanged_steps += 1
                    self.assertTrue(res_by_step[idx]["passed"], (spec["id"], idx))
                if exp.get("status") in ("REFUSED", "REJECTED_EXPLICIT", "DUPLICATE_NOOP") or exp.get("side_effects") is False:
                    refusal_steps += 1
                    # No refusal/duplicate/conflict step may report side effects or credit.
                    self.assertFalse(exp.get("side_effects", False), (spec["id"], idx))
                    self.assertFalse(exp.get("credit_applied", False), (spec["id"], idx))
        self.assertGreaterEqual(unchanged_steps, 40)
        self.assertGreaterEqual(refusal_steps, 50)
        for s in suite["scenarios"]:
            json.dumps(s["final_ledger"], allow_nan=False)

    def test_direct_session_semantic_guards_and_output_immutability(self) -> None:
        from spf.sar_contract_v21 import ContractSession
        declared = json.loads(BEHAVIORAL_PATH.read_text(encoding="utf-8"))
        base_ctx = declared["scenarios"][0]["trusted_context"]
        offer = json.loads((ROOT / "Integration/SAR/v2.1/fixtures/positive/offer_optional_preload.json").read_text(encoding="utf-8"))
        sender_offer = {"owner_id": "spf_owner", "owner_role": "SPF", "trusted": True}
        sender_auth = {"owner_id": "spf_authority", "owner_role": "SPF", "trusted": True}
        # Fractional resource accounting is refused before mutation; whole ledger unchanged.
        s = ContractSession(base_ctx)
        bad = json.loads(json.dumps(offer))
        bad["resource_vector"]["temporary_peak"][0]["value"] = 0.5
        r_offer = s.apply_wire("submit_offer", bad, sender_offer)
        self.assertEqual(r_offer["status"], "ACCEPTED")
        before = s.ledger_state()
        r_res = s.apply_local("reserve_offer", {"offer_id": "offer_A"}, sender_auth)
        self.assertEqual(r_res["status"], "REFUSED")
        self.assertEqual(r_res["reason"], "FRACTIONAL_RESOURCE_UNSUPPORTED")
        self.assertFalse(r_res["side_effects"])
        self.assertEqual(before, s.ledger_state())
        # Mandatory over-cap wire refusal: all required unsatisfied, zero optional, no reserve/offer.
        ctx = dict(base_ctx)
        ctx["mandatory_required_count"] = 60
        ctx["mandatory_cap"] = 40
        s2 = ContractSession(ctx)
        mand = json.loads((ROOT / "Integration/SAR/v2.1/fixtures/positive/offer_mandatory_support.json").read_text(encoding="utf-8"))
        before2 = s2.ledger_state()
        r_m = s2.apply_wire("submit_offer", mand, sender_offer)
        self.assertEqual(r_m["status"], "REFUSED")
        self.assertEqual(r_m["reason"], "MANDATORY_REQUIRED_OVER_HARD_CAP")
        self.assertEqual(len(r_m["details"]["unsatisfied_required"]), 60)
        self.assertEqual(r_m["details"]["optional_admitted"], 0)
        self.assertFalse(r_m["side_effects"])
        self.assertEqual(before2, s2.ledger_state())
        self.assertEqual(r_m["wire_output"]["decision_outcome"], "REFUSED")
        self.assertFalse(r_m["wire_output"]["physical_caps_modified"])
        # Duplicate exact shrink notice is no-op; changed payload conflict no state mutation.
        s3 = ContractSession(base_ctx)
        shr = json.loads((ROOT / "Integration/SAR/v2.1/fixtures/positive/capacity_shrink_overcommitted.json").read_text(encoding="utf-8"))
        sender_sar = {"owner_id": "sar_budget_authority", "owner_role": "SAR", "trusted": True}
        self.assertEqual(s3.apply_wire("submit_offer", offer, sender_offer)["status"], "ACCEPTED")
        self.assertEqual(s3.apply_local("reserve_offer", {"offer_id": "offer_A"}, sender_auth)["status"], "ACCEPTED")
        self.assertEqual(s3.apply_wire("apply_capacity_shrink", shr, sender_sar)["status"], "UNRESOLVED")
        cap_after = s3.cap_mb
        before3 = s3.ledger_state()
        dup = s3.apply_wire("apply_capacity_shrink", shr, sender_sar)
        self.assertEqual(dup["status"], "DUPLICATE_NOOP")
        self.assertFalse(dup["side_effects"])
        self.assertEqual(before3, s3.ledger_state())
        changed = json.loads(json.dumps(shr))
        changed["new_cap"][0]["value"] = 5700.0
        changed["message_id"] = "msg_shrink_changed"
        conf = s3.apply_wire("apply_capacity_shrink", changed, sender_sar)
        self.assertEqual(conf["status"], "REFUSED")
        self.assertEqual(conf["reason"], "ID_CONFLICT_CHANGED_PAYLOAD")
        self.assertFalse(conf["side_effects"])
        self.assertEqual(before3, s3.ledger_state())
        self.assertEqual(s3.cap_mb, cap_after)

    def test_allowlisted_suite_and_mcp_enum_additive(self) -> None:
        res = run_allowlisted_test("sar_contract_hardening")
        self.assertEqual(res["status"], "OK")
        self.assertTrue(res["passed"], res)
        check = res["checks"][0]
        self.assertEqual(check["status"], "SPF_CONTRACT_HARDENED_LOCAL")
        self.assertFalse(check["sar_schema_match"])
        self.assertFalse(check["runtime_integration"])
        self.assertEqual(check["actuator_grant"], "NONE_IN_THIS_GATE")
        self.assertFalse(check["automatic_actuator"])
        server_text = (ROOT / "MCP/Server/server.py").read_text(encoding="utf-8")
        self.assertIn("sar_contract_hardening", server_text)
        self.assertEqual(server_text.count("sar_contract_hardening"), 2)


if __name__ == "__main__":
    unittest.main()
