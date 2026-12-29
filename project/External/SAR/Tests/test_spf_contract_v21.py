from __future__ import annotations

import base64
import json
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from sar import spf_contract_v2 as old_v2  # noqa: E402
from sar import spf_contract_v21 as v21  # noqa: E402
from sar import spf_contract_v21_checks as checks  # noqa: E402
from sar.paths import SAR_CORE_EXE  # noqa: E402


class TestV21ProvenanceAndSchema(unittest.TestCase):
    def test_v21_provenance_tag_pin_hashes_and_old_history(self):
        prov = v21.load_json(v21.PROVENANCE_PATH)
        self.assertEqual(prov["source_commit"], v21.PINNED_SPF_COMMIT)
        self.assertEqual(prov["source_tag"], v21.PINNED_SPF_TAG)
        self.assertEqual(prov["tag_resolved_commit"], v21.PINNED_SPF_COMMIT)
        self.assertTrue(prov["tag_resolves_exact_pin"])
        self.assertEqual(prov["entry_count"], 61)
        self.assertEqual(len(prov["entries"]), 61)
        for e in prov["entries"]:
            p = ROOT / e["target_path"]
            self.assertTrue(p.is_file(), e["target_path"])
            self.assertEqual(v21.sha256_file(p), e["sha256"], e["target_path"])
            self.assertEqual(p.stat().st_size, e["size_bytes"], e["target_path"])
        self.assertEqual(v21.sha256_file(v21.SCHEMA_PATH), v21.V21_SCHEMA_SHA)
        self.assertEqual(v21.sha256_file(v21.RESULT_SCHEMA_PATH), v21.V21_RESULT_SCHEMA_SHA)
        self.assertEqual(v21.sha256_file(v21.SEMANTIC_SPEC_PATH), v21.V21_SPEC_SHA)
        self.assertEqual(v21.sha256_file(v21.MANIFEST_PATH), v21.V21_MANIFEST_SHA)
        self.assertEqual(v21.sha256_file(v21.BEHAVIORAL_PATH), v21.V21_BEHAVIORAL_SHA)
        self.assertEqual(v21.sha256_file(v21.TRACE_MATRIX_PATH), v21.V21_TRACE_SHA)
        self.assertEqual(v21.sha256_file(v21.MIGRATION_PATH), v21.V21_MIGRATION_SHA)
        self.assertEqual(v21.sha256_file(v21.OLD_V2_SCHEMA_PATH), v21.OLD_V2_SCHEMA_SHA)
        self.assertEqual(v21.sha256_file(v21.OLD_V2_MIGRATION_PATH), v21.OLD_V2_MIGRATION_SHA)
        self.assertEqual(v21.sha256_file(v21.LEGACY_V1_SCHEMA_PATH), v21.LEGACY_V1_SCHEMA_SHA)
        self.assertEqual(v21.sha256_file(v21.LEGACY_V1_FIXTURE_PATH), v21.LEGACY_V1_FIXTURE_SHA)
        hist = prov["historical_sar_blob_defect_from_audit"]
        self.assertEqual(hist["sar_commit"], v21.AUDITED_SAR_COMMIT)
        self.assertEqual(hist["sar_git_blob_sha256"],
                         "c458366b4ddd3ee118ef03b8103e8b9699be84efee4a884aa27c811cc4ace112")
        self.assertEqual(hist["canonical_spf_blob_sha256"], v21.OLD_V2_SCHEMA_SHA)
        ga = (ROOT / ".gitattributes").read_text(encoding="utf-8")
        self.assertIn("Data/SPFContract/** -text", ga)

    def test_cross_repo_pinned_spf_objects_and_tag_resolution(self):
        spf = Path("C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework")
        if not (spf / ".git").exists():
            self.skipTest("SPF checkout unavailable for read-only cross-repo audit")
        def gitout(*args):
            return subprocess.check_output(["git", "-C", str(spf), *args], text=True).strip()
        self.assertEqual(gitout("rev-parse", f"refs/tags/{v21.PINNED_SPF_TAG}^{{commit}}"),
                         v21.PINNED_SPF_COMMIT)
        self.assertEqual(gitout("rev-parse", f"{v21.PINNED_SPF_COMMIT}^{{commit}}"),
                         v21.PINNED_SPF_COMMIT)
        self.assertEqual(gitout("cat-file", "-t", v21.PINNED_SPF_COMMIT), "commit")
        prov = v21.load_json(v21.PROVENANCE_PATH)
        mismatches = []
        for e in prov["entries"]:
            blob = subprocess.check_output(
                ["git", "-C", str(spf), "show", f"{v21.PINNED_SPF_COMMIT}:{e['source_path']}"])
            if v21.sha256_bytes(blob) != e["sha256"]:
                mismatches.append(e["source_path"])
        self.assertEqual(mismatches, [])
        # Old SPF pin blobs match retained old snapshot bytes and legacy files.
        for old_path, expected in [
            ("Integration/SAR/spf-sar-contract.v2.schema.json", v21.OLD_V2_SCHEMA_SHA),
            ("Integration/SAR/spf-sar-migration-packet.json", v21.OLD_V2_MIGRATION_SHA),
            ("Integration/SAR/spf-sar-interface.schema.json", v21.LEGACY_V1_SCHEMA_SHA),
            ("Integration/SAR/spf-sar-interface.fixture.json", v21.LEGACY_V1_FIXTURE_SHA),
        ]:
            blob = subprocess.check_output(
                ["git", "-C", str(spf), "show", f"{v21.OLD_SPF_PIN}:{old_path}"])
            self.assertEqual(v21.sha256_bytes(blob), expected, old_path)

    def test_schema_meta_result_schema_and_dependencies(self):
        meta = v21.schema_meta_validation()
        self.assertEqual(meta["status"], "PASS", meta)
        self.assertTrue(meta["checks"]["schema"]["meta_valid"])
        self.assertTrue(meta["checks"]["result_schema"]["meta_valid"])
        self.assertEqual(meta["checks"]["schema"]["sha256"], v21.V21_SCHEMA_SHA)
        deps = v21.dependency_audit()
        self.assertTrue(deps["all_present_open_source_mit_and_pinned"], deps)
        js = next(d for d in deps["dependencies"] if d["name"] == "jsonschema")
        self.assertEqual(js["installed"], "4.26.0")
        self.assertIn("MIT", js["license"].upper())

    def test_all_50_fixtures_exact_manifest_outcomes_and_raw_cases(self):
        report = v21.validate_v21_fixtures()
        self.assertEqual(report["status"], "PASS", [r for r in report["results"] if not r["matched"]][:5])
        self.assertEqual(report["fixture_count"], 50)
        self.assertEqual(report["positive_count"], 14)
        self.assertEqual(report["negative_count"], 36)
        self.assertEqual(report["parsed_json_count"], 36)
        self.assertEqual(report["raw_text_count"], 14)
        self.assertTrue(report["all_committed_listed"])
        self.assertTrue(report["all_matched"])
        for r in report["results"]:
            self.assertTrue(r["matched"], r)
            if r["kind"] == "raw_text":
                self.assertEqual(r["actual_parse_error_code"], r["expected_parse_error_code"])
                if r["manifest_sha256"]:
                    self.assertEqual(r["sha256"], r["manifest_sha256"])

    def test_legacy_v1_defect_still_reproduced_immutable(self):
        legacy = old_v2.reproduce_legacy_v1_defect()
        self.assertEqual(legacy["status"], "REPRODUCED")
        self.assertEqual(legacy["error_count"], 2)
        self.assertEqual([e["path"] for e in legacy["errors"]],
                         ["physical_operations/1/measured_cost/status",
                          "safe_adaptation_options/0/measured_cost/status"])
        self.assertEqual(legacy["legacy_schema_sha256"], v21.LEGACY_V1_SCHEMA_SHA)
        self.assertEqual(legacy["legacy_fixture_sha256"], v21.LEGACY_V1_FIXTURE_SHA)
        self.assertTrue(old_v2.HISTORICAL_V2_0)
        self.assertEqual(old_v2.CURRENT_CONTRACT_VERSION, "SPF-SAR-2.1")

    def test_migration_packet_trace_matrix_and_action_coverage(self):
        packet = v21.validate_v21_migration_packet()
        self.assertEqual(packet["status"], "PASS", packet["checks"])
        self.assertTrue(packet["checks"]["inc_013_present"])
        self.assertTrue(packet["checks"]["sar_actions_10"])
        trace = v21.load_json(v21.TRACE_MATRIX_PATH)
        self.assertEqual(trace["findings_total"], 14)
        self.assertEqual({e["finding_id"] for e in trace["entries"]},
                         {f"D-{i:02d}" for i in range(1, 15)})
        spec = v21.load_json(v21.SEMANTIC_SPEC_PATH)
        self.assertEqual(len(spec["rules"]), 30)
        self.assertEqual({r["id"] for r in spec["rules"]}, {
            "A-01", "A-02", "A-03", "B-01", "B-02", "B-03", "B-04", "B-05",
            "C-01", "C-02", "C-03", "C-04", "C-05",
            "D-01", "D-02", "D-03", "E-01", "E-02", "E-03",
            "F-01", "F-02", "F-03", "F-04", "G-01", "G-02",
            "H-01", "H-02", "I-01", "I-02", "I-03"})


class TestV21BehaviorAndBoundary(unittest.TestCase):
    def test_23_state_machine_scenarios_plus_d14_conformance(self):
        suite = v21.run_v21_behavioral_scenarios()
        self.assertEqual(suite["status"], "PASS", [s for s in suite["scenarios"] if not s["passed"]])
        self.assertEqual(suite["scenario_count"], 23)
        self.assertEqual(suite["declared_scenario_count"], 24)
        self.assertEqual(suite["conformance_scenario_count"], 1)
        self.assertEqual(suite["passed"], 23)
        self.assertEqual(suite["failed"], 0)
        self.assertTrue(suite["all_findings_covered"])
        self.assertEqual(suite["findings_covered"], [f"D-{i:02d}" for i in range(1, 15)])
        for s in suite["scenarios"]:
            self.assertTrue(s["passed"], s)
            self.assertTrue(s["final_ledger"]["accounted_dimensions"] == ["MEMORY/MB"])
        conf = v21.run_v21_conformance()
        self.assertEqual(conf["status"], "PASS", conf)
        self.assertEqual(len(conf["entries"]), 1)
        self.assertTrue(conf["entries"][0]["passed"])

    def test_d01_d14_remediation_regressions_after(self):
        result = checks.run_remediation_checks()
        self.assertEqual(result["status"], "PASS",
                         [f for f in result["findings"] if not f["passed"]])
        self.assertEqual(result["finding_count"], 14)
        self.assertEqual(result["passed"], 14)
        for f in result["findings"]:
            self.assertTrue(f["passed"], f)
            self.assertEqual(f["failed_checks"], [])

    def test_bounded_deterministic_random_sequences_and_invariants(self):
        a = checks.run_randomized_lifecycle_sequences(seed_count=4, steps_per_seed=20)
        b = checks.run_randomized_lifecycle_sequences(seed_count=4, steps_per_seed=20)
        self.assertEqual(a["status"], "PASS", [r for r in a["runs"] if not r["invariants_ok"]])
        self.assertEqual([r["final_ledger"] for r in a["runs"]],
                         [r["final_ledger"] for r in b["runs"]])

    def test_public_python_cli_v21_session_strict_boundary(self):
        scenario = json.loads(v21.BEHAVIORAL_PATH.read_text(encoding="utf-8"))
        ctx = scenario["scenarios"][0]["trusted_context"]
        offer_raw = checks.fixture_raw(checks.OFFER_REL)
        bad = json.loads(offer_raw.decode("utf-8"))
        bad.pop("physical_predicates", None)
        bad["extra_field"] = 1
        cmds = [
            {"op": "init", "trusted_context": ctx},
            {"op": "apply_wire", "operation": "submit_offer",
             "message_b64": base64.b64encode(offer_raw).decode("ascii"),
             "sender": checks.sender("SPF_OWNER")},
            {"op": "state"},
            {"op": "apply_wire", "operation": "submit_offer",
             "message": bad, "sender": checks.sender("SPF_OWNER")},
            {"op": "apply_wire", "operation": "expire_offer",
             "message": json.loads((v21.FIXTURES_ROOT / checks.CANCEL_REL).read_text(encoding="utf-8")),
             "sender": checks.sender("SPF_AUTHORITY")},
            {"op": "state"},
        ]
        payload = ("\n".join(json.dumps(c, separators=(",", ":")) for c in cmds) + "\n").encode()
        p = subprocess.run([sys.executable, str(ROOT / "CLI" / "sar.py"), "--compact",
                            "spf-v21-session"], input=payload, stdout=subprocess.PIPE,
                           stderr=subprocess.PIPE, timeout=60)
        self.assertEqual(p.returncode, 0, p.stderr.decode("utf-8", "replace"))
        out = [json.loads(line) for line in p.stdout.decode("utf-8").splitlines() if line.strip()]
        self.assertEqual(len(out), 6)
        self.assertTrue(out[0]["ok"])
        self.assertTrue(out[1]["ok"])
        self.assertEqual(out[1]["result"]["status"], "ACCEPTED")
        self.assertFalse(v21.validate_operation_result(out[1]["result"]))
        self.assertFalse(v21.validate_wire_output(out[1]["result"]["wire_output"]))
        self.assertTrue(out[2]["ok"])
        self.assertEqual(list(out[2]["result"]["offers"].keys()), ["offer_A"])
        self.assertTrue(out[3]["ok"])
        self.assertEqual(out[3]["result"]["status"], "REFUSED")
        self.assertEqual(out[3]["result"]["reason"], "SCHEMA_VALIDATION_FAILED")
        self.assertEqual(out[4]["result"]["reason"], "OP_MESSAGE_TYPE_MISMATCH")
        self.assertEqual(out[5]["result"]["offers"], out[2]["result"]["offers"])
        self.assertEqual(out[5]["result"]["seq"], out[2]["result"]["seq"])

    def test_public_cpp_raw_session_disabled_and_legacy_isolated(self):
        self.assertTrue(SAR_CORE_EXE.exists())
        p = subprocess.run([str(SAR_CORE_EXE), "spf-v2-session"],
                           input=b'{"op":"state"}\n', stdout=subprocess.PIPE,
                           stderr=subprocess.PIPE, timeout=20)
        self.assertEqual(p.returncode, 2)
        out = json.loads(p.stdout.decode("utf-8"))
        self.assertFalse(out["ok"])
        self.assertEqual(out["code"], "LEGACY_V2_SESSION_DISABLED")
        # Old Python v2 module is explicitly historical and has no v2.1 state access.
        self.assertTrue(old_v2.HISTORICAL_V2_0)
        self.assertEqual(old_v2.CURRENT_PUBLIC_BOUNDARY_MODULE, "sar.spf_contract_v21")
        self.assertFalse(hasattr(v21.V21Session, "submit_offer_raw"))
        self.assertFalse(hasattr(v21.V21Session, "raw"))

    def test_output_schema_invalid_regression_and_no_mutating_refusal(self):
        self.assertTrue(v21.validate_operation_result({"status": "ACCEPTED"}))
        bad_decision = v21._patch_apply(
            checks.fixture("positive/decision_accepted_reserved.json"),
            [{"op": "set", "path": "protected_support_released", "value": True}])
        self.assertTrue(v21.validate_wire_output(bad_decision))
        m = v21.V21Session(checks.default_context())
        bad = checks.fixture(checks.OFFER_REL)
        bad["message_type"] = "OFFER"
        bad["authority"]["physical_authority"] = "SAR"
        before = m.ledger_state()
        res = m.apply_wire("submit_offer", bad, checks.sender("SPF_OWNER"))
        self.assertEqual(res["status"], "REFUSED")
        self.assertEqual(res["reason"], "SCHEMA_VALIDATION_FAILED")
        self.assertEqual(m.ledger_state(), before)

    def test_strict_parser_byte_cases_python_and_cpp_boundary(self):
        cases = [
            (b'{"n": 01}', v21.StrictJsonError, "JSON_SYNTAX_ERROR"),
            (b'{"n": 1.}', v21.StrictJsonError, "JSON_SYNTAX_ERROR"),
            (b'{"n": 1e999}', v21.StrictJsonError, "NONFINITE_NUMBER"),
            (b'{"n": NaN}', v21.StrictJsonError, "NONFINITE_NUMBER"),
            (b'{"n": Infinity}', v21.StrictJsonError, "NONFINITE_NUMBER"),
            (b'{"n": -Infinity}', v21.StrictJsonError, "NONFINITE_NUMBER"),
            (b'{"a": 1, "a": 2}', v21.StrictJsonError, "DUPLICATE_JSON_KEY"),
            (b'{"a": {"b": 1, "b": 2}}', v21.StrictJsonError, "DUPLICATE_JSON_KEY"),
            (b'{"x": "\xff"}', v21.StrictJsonError, "INVALID_UTF8"),
            (b'{"x": "\\ud800"}', v21.StrictJsonError, "LONE_SURROGATE"),
            (b'\xef\xbb\xbf{"x":1}', v21.StrictJsonError, "UTF8_BOM_NOT_ALLOWED"),
            (b'{"x":1} garbage', v21.StrictJsonError, "TRAILING_DATA"),
            (b'{"n": 9007199254740993}', v21.StrictJsonError, "INTEGER_OUT_OF_SAFE_RANGE"),
            (b'[' * 80 + b'0' + b']' * 80, v21.StrictJsonError, "JSON_DEPTH_EXCEEDED"),
        ]
        for raw, exc_type, code in cases:
            with self.assertRaises(exc_type) as ctx:
                v21.strict_parse_json(raw)
            self.assertEqual(ctx.exception.code, code, raw[:60])
        self.assertEqual(v21.strict_parse_json(b'{"x":9007199254740991}')["x"],
                         9007199254740991)
        self.assertEqual(v21.strict_parse_json(b'{"x":"\\ud83d\\ude00"}')["x"], "\U0001F600")
        self.assertEqual(v21.strict_parse_json(b'{"x":800.0}')["x"], 800.0)
        # Canonical output never emits NaN/Infinity.
        with self.assertRaises(Exception):
            v21.canonical_json({"x": float("inf")})
        # Both public boundaries reject raw malformed bytes without mutation.
        p = subprocess.run([str(SAR_CORE_EXE), "spf-v2-session"], input=b'{"n": 01}\n',
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=20)
        self.assertEqual(p.returncode, 2)
        self.assertTrue(v21.validate_message({"schema_version": "2.1", "x": float("nan")})["valid"] is False)
        m = v21.V21Session(checks.default_context())
        before = m.ledger_state()
        for raw in (b'{"n": 01}', b'{"x": "\\ud800"}', b'{"n": NaN}'):
            res = m.apply_wire("submit_offer", raw, checks.sender("SPF_OWNER"))
            self.assertEqual(res["status"], "REFUSED")
            self.assertEqual(m.ledger_state(), before)

    def test_d14_byte_preserving_gitattributes_and_working_hashes(self):
        d14 = v21.d14_conformance_checks()
        self.assertTrue(d14["passed"], d14["checks"])
        self.assertTrue(d14["checks"]["gitattributes_star_not_text_present"])
        self.assertTrue(d14["checks"]["gitattributes_scoped_vendor_not_text_present"])
        self.assertTrue(d14["checks"]["v2_1_manifest_hashes_match_working_bytes"])

    def test_historical_v2_suite_and_legacy_entrypoints_still_available(self):
        # Historical v2.0 tests remain isolated from v2.1 state.
        self.assertTrue(old_v2.HISTORICAL_V2_0)
        legacy = json.loads((v21.FIXTURES_ROOT / "positive" / "offer_optional_preload.json")
                            .read_text(encoding="utf-8"))
        self.assertEqual(legacy["schema_version"], "2.1")
        old_fixture = v21.load_json(
            ROOT / "Data/SPFContract/v2/Integration/SAR/v2/fixtures/positive/offer_optional_preload.json")
        self.assertEqual(old_fixture["schema_version"], "2.0")


if __name__ == "__main__":
    unittest.main()
