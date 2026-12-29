from __future__ import annotations
import hashlib, json, subprocess, sys, unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core/python"))
from spf.stateful_facade import CoupledSession

BASELINE = "7b8a8d79edf616a963dea2d266817f728838c3b2"
PARENT = "37e777aeda037f182b985b2f0f29a46fe9edd7f3"
ANCESTOR = "d737d47a310926d629fcc4bb116c65addcd1e052"
SAR_PIN = "433341086bc3736dafd903958c085bda9c60a774"


def sha(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


def _base(**kw):
    p = {"state_id": "gatec", "request_id": "r1", "duration_s": 0.001, "expected_revision": None,
         "E_capacity_J": 1000.0, "E_available_J": 1000.0, "VocV": 10.0, "RintOhm": 1.0,
         "RcoilOhm": 0.2, "RloadOhm": 1.0, "ImaxA": 100.0, "PterminalMaxW": 100000.0,
         "L0H": 0.5, "LqHPerM": 0.1, "MassKg": 1.0, "Q0": 0.1, "V0": 0.0, "I0": 0.0,
         "QMin": 0.0, "QMax": 1.0, "VMax": 100.0, "ThermalMassKg": 0.2, "ThermalInitialK": 300.0,
         "ThermalValidMaxK": 400.0, "journal_max_entries": 256}
    p.update(kw)
    return p


class IntegrationReadinessTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.spec_path = ROOT / "Data/Reference/spf_integration_readiness_spec.json"
        cls.spec = json.loads(cls.spec_path.read_text(encoding="utf-8"))
        cls.pre_path = ROOT / "Evidence/spf-integration-readiness-gate-c-preflight.json"
        cls.pre = json.loads(cls.pre_path.read_text(encoding="utf-8"))
        cls.ev_path = ROOT / "Evidence/spf-integration-readiness-1.json"
        cls.ev = json.loads(cls.ev_path.read_text(encoding="utf-8"))
        cls.manifest_path = ROOT / "Integration/TerraLab/manifest.json"
        cls.manifest = json.loads(cls.manifest_path.read_text(encoding="utf-8"))
        cls.val_path = ROOT / "Evidence/spf-integration-readiness-manifest-validation.json"
        cls.val = json.loads(cls.val_path.read_text(encoding="utf-8"))
        cls.arch_path = ROOT / "Evidence/spf-integration-readiness-archive.json"
        cls.arch = json.loads(cls.arch_path.read_text(encoding="utf-8"))

    def test_spec_and_preflight_audit(self):
        s = self.spec
        self.assertEqual(s["gate"], "SPF-INTEGRATION-READINESS-1")
        self.assertTrue(s["created_before_implementation"])
        self.assertEqual(s["change_log"], [])
        self.assertEqual(s["baseline_commit"], BASELINE)
        self.assertEqual(s["expected_parent_commit"], PARENT)
        self.assertEqual(s["required_ancestor_commit"], ANCESTOR)
        self.assertEqual(len(s["acceptance_matrix"]), 16)
        for flag, val in s["preserved_statuses"].items():
            self.assertEqual(val, {"PRODUCTION_INTEGRATION": "NOT_STARTED_OFF", "PRODUCTION_SPH_STEPPING": "OFF",
                                   "MIXED_RESOLUTION_SUPPORT": "MIXED_RESOLUTION_UNSUPPORTED", "PHYSICAL_CUTTING_LAW": "NOT_MODELED",
                                   "UE_SPEEDUP": "NOT_MEASURED", "ACTUATOR_GRANT": "NONE_IN_THIS_GATE", "automatic_actuator": False,
                                   "SAR_SCHEMA_MATCH": False, "SAR_migration": "PARTIAL", "runtime_integration": False,
                                   "GENERAL_MESH_BACKEND": "EXPERIMENTAL", "UE_R1": "PARTIAL_RUNTIME_VERIFIED_SCOPED",
                                   "UE_CORE_RUNTIME_VERIFIED_SCOPED": "NOT_AWARDED", "NEW_SPF_PIN": None,
                                   "SAR_2_1_PIN": SAR_PIN}[flag])
        p = self.pre
        self.assertEqual(p["head"], BASELINE)
        self.assertEqual(p["parent"], PARENT)
        self.assertTrue(p["baseline_matches"] and p["parent_matches"] and p["ancestor_is_ancestor"])
        self.assertTrue(p["baseline_python_tests"]["passed"])
        self.assertIn("Ran 254 tests", p["baseline_python_tests"]["ran_line"])
        self.assertEqual(p["baseline_native_release"]["actual_sum"], 403)
        self.assertTrue(p["baseline_native_release"]["all_match_expected"])
        self.assertEqual(p["baseline_native_debug_separate"]["actual_sum"], 331)
        self.assertTrue(p["gate_a_b_audit"]["gate_a"]["parent"] == ANCESTOR and p["gate_a_b_audit"]["gate_b"]["parent"] == PARENT)
        self.assertEqual(p["gate_a_b_audit"]["gate_a_archive"]["status"], "PASS")
        self.assertEqual(p["gate_a_b_audit"]["gate_b_archive"]["status"], "PASS")
        hm = p["historical_evidence_manifest"]
        self.assertTrue(hm["preexisting_tracked_evidence_unchanged"])
        self.assertEqual(hm["classification_counts"]["unchanged"], 232)
        self.assertEqual(hm["classification_counts"]["changed"], 0)
        self.assertEqual(hm["classification_counts"]["missing"], 0)
        self.assertEqual(hm["working_byte_differences_count"], 2)
        # Baseline tracked Evidence must still match preflight working hashes after the preserving
        # wrapper has restored them; during verify_all itself baseline Evidence is regenerated
        # temporarily, so use the wrapper audit when present and always validate manifest structure.
        bm = json.loads((ROOT / "Evidence/spf-integration-readiness-gate-c-evidence-manifest.json").read_text(encoding="utf-8"))
        self.assertEqual(bm["immutable_baseline_commit"], BASELINE)
        self.assertEqual(len(bm["entries"]), 232)
        self.assertTrue(all(e["classification"] == "unchanged" for e in bm["entries"]))
        self.assertEqual(len(bm["working_tree_byte_differences_vs_git_blobs"]), 2)
        audit_path = ROOT / "Evidence/spf-integration-readiness-1-verify-all-evidence-audit.json"
        if audit_path.is_file():
            au = json.loads(audit_path.read_text(encoding="utf-8"))
            self.assertEqual(au["verify_all_returncode"], 0)
            self.assertTrue(au["preexisting_all_byte_identical_after_restore"])
            self.assertEqual(au["preexisting_changed_after_restore"], [])
            self.assertEqual(au["preexisting_missing_after_restore"], [])
            self.assertEqual(au["before_sha256"], au["after_sha256_all_preexisting"])
            changed = []
            for e in bm["entries"]:
                q = ROOT / e["path"]
                if (not q.is_file()) or sha(q) != e["sha256_working_tree"]:
                    changed.append(e["path"])
            self.assertEqual(changed, [], f"baseline Evidence working bytes changed: {changed[:5]}")

    def test_public_api_cmake_and_consumer_static(self):
        required = self.spec["handoff_required_files"]
        for rel in required:
            self.assertTrue((ROOT / rel).is_file(), f"missing required handoff file {rel}")
        cm = (ROOT / "Core/CMakeLists.txt").read_text(encoding="utf-8")
        self.assertIn("add_library(spf::core ALIAS spf_core)", cm)
        self.assertIn("install(TARGETS spf_core EXPORT", cm)
        self.assertIn("install(EXPORT SangiusPhysicsCoreTargets", cm)
        self.assertIn("SPF_ENABLE_MATTER_SEPARATION_BACKEND", cm)
        self.assertIn("OFF)", cm)
        hdr = (ROOT / "Core/include/spf/PublicApi.h").read_text(encoding="utf-8")
        for token in ["spf.state.v1", "65536", "256", "NO_CROSS_TOOLCHAIN_BINARY_COMPATIBILITY", "WMS_OWNS_DURABLE_PERSISTENCE"]:
            self.assertIn(token, hdr)
        sf = (ROOT / "Core/include/spf/StatefulFacade.h").read_text(encoding="utf-8")
        self.assertIn("ThermalCatalogCsv", sf)
        self.assertIn("DeserializeSnapshot(const std::string& Json, const std::string& CatalogCsvPath, EmStatus& St)", sf)
        main = (ROOT / "Integration/TerraLab/consumer/main.cpp").read_text(encoding="utf-8")
        for rel in ["spf/PublicApi.h", "spf/StatefulFacade.h", "spf/SpatialThermal.h", "spf/RLC.h"]:
            self.assertIn(f'#include "{rel}"', main)
        self.assertNotIn('#include "../', main)
        inc = [l.strip() for l in main.splitlines() if l.strip().startswith("#include")]
        self.assertTrue(all(("#include <" in l) or ('#include "spf/' in l) for l in inc))
        self.assertTrue(any('#include "spf/PublicApi.h"' in l for l in inc))
        bench = (ROOT / "Integration/TerraLab/consumer/bench.cpp").read_text(encoding="utf-8")
        code = "\n".join(l for l in (main + "\n" + bench).splitlines() if not l.lstrip().startswith("//"))
        for bad in ["system(", "popen(", "_popen", "CreateProcess", "subprocess", "spf.py"]:
            self.assertNotIn(bad, code)
        for token in ["REFUSED_REQUEST_ID_CONFLICT", "REFUSED_STALE_REVISION", "REFUSED_STALE_PREPARED_REVISION",
                      "REFUSED_SNAPSHOT_INVALID", "REFUSED_SOURCE_NEGATIVE_TERMINAL_POWER",
                      "REFUSED_THERMAL_SINK_FAILURE", "CONSUMER_STATUS="]:
            self.assertIn(token, main)
        cmake = (ROOT / "Integration/TerraLab/consumer/CMakeLists.txt").read_text(encoding="utf-8")
        self.assertIn("find_package(SangiusPhysicsCore CONFIG REQUIRED)", cmake)
        self.assertIn("add_subdirectory", cmake)
        self.assertIn("spf::core", cmake)

    def test_python_state_transaction_and_edges(self):
        s = CoupledSession(_base())
        r = s.step("r1", 0.05)
        self.assertTrue(r["ok"])
        self.assertAlmostEqual(r["W_terminal_J"], r["W_source_oc_J"] - r["Q_internal_J"], places=9)
        self.assertAlmostEqual(r["Q_joule_J"], r["Q_internal_J"] + r["Q_coil_J"] + r["Q_load_J"], places=10)
        self.assertEqual(r["compensation_J"], 0.0)
        e1, h1, rev1 = s.E_available_J, s.thermal.cumulative_heat_J, s.revision
        rep = s.step("r1", 0.05)
        self.assertTrue(rep["idempotent_replay"])
        self.assertEqual((s.revision, s.E_available_J, s.thermal.cumulative_heat_J), (rev1, e1, h1))
        self.assertEqual(s.step("r1", 0.04)["status"], "REFUSED_REQUEST_ID_CONFLICT")
        self.assertEqual(s.step("r2", 0.001, expected_revision=1)["status"], "REFUSED_STALE_REVISION")
        p = s.prepare("p1", 0.001)
        self.assertTrue(p["ok"])
        self.assertEqual(s.revision, rev1)
        self.assertTrue(s.abort(p)["aborted"])
        self.assertEqual(s.revision, rev1)
        out = s.commit(p)
        self.assertTrue(out["ok"])
        self.assertEqual(s.revision, rev1 + 1)
        p2 = s.prepare("p2", 0.001)
        s.step("between", 0.001)
        self.assertEqual(s.commit(p2)["status"], "REFUSED_STALE_PREPARED_REVISION")
        # Snapshot corrupt/truncated/unknown/oversized refuse
        snap = s.snapshot()
        self.assertLessEqual(len(snap.encode()), 65536)
        with self.assertRaises(ValueError) as ex:
            CoupledSession.restore(snap[: len(snap) // 2])
        self.assertIn("REFUSED_SNAPSHOT_INVALID", str(ex.exception))
        with self.assertRaises(ValueError) as ex:
            CoupledSession.restore(snap.replace("spf.state.v1", "spf.state.v2"))
        self.assertIn("REFUSED_UNKNOWN_SCHEMA_OR_VERSION", str(ex.exception))
        with self.assertRaises(ValueError) as ex:
            CoupledSession.restore(snap + " " * 70000)
        self.assertIn("REFUSED_BUDGET_EXCEEDED", str(ex.exception))
        with self.assertRaises(ValueError):
            CoupledSession.restore(snap.replace('"current_Q":', '"current_Q":"x",'))
        # Restart restores physical state but not journal; replay after restart not recognized.
        rst = CoupledSession.restore(snap)
        self.assertEqual(rst.revision, s.revision)
        self.assertEqual(len(rst.journal), 0)
        self.assertAlmostEqual(rst.thermal.cumulative_heat_J, s.thermal.cumulative_heat_J, places=9)
        rev_before = rst.revision
        again = rst.step("r1", 0.05)
        self.assertTrue(again["ok"] and not again["idempotent_replay"])
        self.assertEqual(rst.revision, rev_before + 1)
        # Bounded journal eviction and replay after eviction not recognized.
        ev = CoupledSession(_base(journal_max_entries=2))
        for rid in ("a", "b", "c"):
            self.assertTrue(ev.step(rid, 0.001)["ok"])
        self.assertEqual(list(ev.journal.keys()), ["b", "c"])
        rv = ev.revision
        self.assertTrue(ev.step("b", 0.001)["idempotent_replay"])
        self.assertEqual(ev.revision, rv)
        a = ev.step("a", 0.001)
        self.assertTrue(a["ok"] and not a["idempotent_replay"])
        self.assertEqual(ev.revision, rv + 1)
        self.assertEqual(list(ev.journal.keys()), ["c", "a"])
        # Failed thermal sink atomic rollback, snapshot/restart and recovery.
        fail = CoupledSession(_base(ThermalValidMaxK=300.0001, journal_max_entries=4))
        e0, rev0, h0 = fail.E_available_J, fail.revision, fail.thermal.cumulative_heat_J
        rr = fail.step("overheat", 0.05)
        self.assertEqual(rr["status"], "REFUSED_THERMAL_SINK_FAILURE")
        self.assertEqual((fail.E_available_J, fail.revision, fail.thermal.cumulative_heat_J), (e0, rev0, h0))
        fs = fail.snapshot()
        fr = CoupledSession.restore(fs)
        self.assertEqual(fr.revision, rev0)
        self.assertEqual(fr.thermal.cumulative_heat_J, h0)
        # separate healthy session recovery check (same tiny heat remains under 300.0001K)
        ok = fail.step("small-ok", 0.001)
        self.assertTrue(ok["ok"])
        self.assertEqual(fail.revision, rev0 + 1)

    def test_handoff_content_boundaries_and_sar(self):
        cap = json.loads((ROOT / "Integration/TerraLab/capability-matrix.json").read_text(encoding="utf-8"))
        allowed = set(self.spec["capability_labels_allowed"])
        self.assertGreaterEqual(len(cap["capabilities"]), 18)
        for c in cap["capabilities"]:
            self.assertIn(c["status"], allowed, c["id"])
            self.assertTrue(c.get("evidence"))
        labels = {c["status"] for c in cap["capabilities"]}
        self.assertTrue({"VERIFIED_SCOPED_NATIVE", "VERIFIED_SCOPED_PYTHON", "REFUSED", "NOT_RUN", "NOT_MODELED"} <= labels)
        ids = {c["id"]: c for c in cap["capabilities"]}
        self.assertEqual(ids["coupled_finite_source_e2_slider"]["status"], "VERIFIED_SCOPED_NATIVE")
        self.assertEqual(ids["verified_material_conduction_native_stateful"]["status"], "NOT_MODELED")
        self.assertEqual(ids["prescribed_external_field_closed_coupling"]["status"], "REFUSED")
        self.assertEqual(ids["chaos_inertia_handoff"]["status"], "NOT_MODELED")
        self.assertEqual(ids["sar_contract_v22_and_actuator"]["status"], "REFUSED")
        b = json.loads((ROOT / "Integration/TerraLab/integration-boundaries.json").read_text(encoding="utf-8"))
        systems = {x["system"] for x in b["boundaries"]}
        self.assertEqual(systems, {"WGS", "WMS", "AM/SPH", "Chaos/Unreal", "ARS/LOD", "SAR"})
        for x in b["boundaries"]:
            for k in ["caller", "callee", "data_owner", "units", "lifecycle", "error", "atomicity", "supported_subset", "dependencies", "blockers", "status"]:
                self.assertIn(k, x, f"{x['system']} missing {k}")
        sar = [x for x in b["boundaries"] if x["system"] == "SAR"][0]
        self.assertIn(SAR_PIN, json.dumps(sar))
        reg = json.loads((ROOT / "Integration/SAR/spf-sar-normative-decision-register-2.json").read_text(encoding="utf-8"))
        expected_dec = ["F-02", "F-04", "F-05", "F-06", "F-07", "F-09", "F-10", "F-11", "F-12", "F-13"]
        self.assertEqual(reg["owner_decisions_required"], expected_dec)
        sar_doc = (ROOT / "Integration/TerraLab/SAR-ADAPTER-PROPOSAL.md").read_text(encoding="utf-8")
        for d in expected_dec:
            self.assertIn(d, sar_doc)
        self.assertIn(SAR_PIN, sar_doc)
        self.assertIn("SAR_SCHEMA_MATCH=false", sar_doc)
        self.assertIn("SAR_migration=PARTIAL", sar_doc)
        self.assertIn("NEW_SPF_PIN=null", sar_doc)
        cb = json.loads((ROOT / "Integration/TerraLab/cost-budget.json").read_text(encoding="utf-8"))
        self.assertTrue(cb["advisory_only"] and cb["no_distance_only_culling"] and cb["no_dropping_stored_energy"])
        self.assertTrue(cb["no_unbounded_exactly_once_claim"])
        self.assertEqual(cb["sar_schema_match"], False)
        self.assertEqual(cb["actuator_grant"], "NONE_IN_THIS_GATE")
        self.assertFalse(cb["automatic_actuator"])
        self.assertEqual(cb["new_spf_pin"], None)
        self.assertEqual(cb["sar_2_1_pin"], SAR_PIN)
        # read-only observed handoffs hashes if present remain as recorded
        ro_files = b["read_only_observation"]["available_handoffs_checked"]
        for k, rec in ro_files.items():
            p = Path(rec["path"])
            if p.is_file():
                self.assertEqual(sha(p), rec["sha256"], f"observed handoff byte drift {k}")
        self.assertIn("BLOCKED_SHAPE_CONTRACT", (ROOT / "Integration/TerraLab/KNOWN-BLOCKERS.md").read_text(encoding="utf-8"))
        self.assertIn("PROV-1", (ROOT / "Integration/TerraLab/KNOWN-BLOCKERS.md").read_text(encoding="utf-8"))
        self.assertIn("R*dt/L<=2", (ROOT / "Integration/TerraLab/ERROR-AND-BUDGET.md").read_text(encoding="utf-8"))
        task = (ROOT / "Integration/TerraLab/CODEX-INTEGRATION-TASK.md").read_text(encoding="utf-8")
        for stage in ["Stage 0", "Stage 1", "Stage 2", "Stage 3", "Stage 4", "Stage 5", "Stage 6", "Stage 7"]:
            self.assertIn(stage, task)
        self.assertIn("Rollback", task)
        self.assertIn("Negative controls", task)
        self.assertIn("No production enablement", task)
        perf = (ROOT / "Integration/TerraLab/PERFORMANCE.md").read_text(encoding="utf-8")
        self.assertNotIn("PERF_TABLES_PENDING", perf)
        for token in ["coupled_seq_steps_1000", "conduction_chain_cells_10000", "conduction_snapshot_roundtrip_1000",
                      "rlc_rlc_underdamped_active_1000_circuits", "fs_rlc_critical_active_1000_circuits",
                      "R*dt/L<=2", "allocation_counter", "NOT_MEASURED_STDLIB", "UE_SPEEDUP=NOT_MEASURED"]:
            self.assertIn(token, perf)

    def test_manifest_validation_archive_and_evidence(self):
        m = self.manifest
        self.assertEqual(m["baseline_commit"], BASELINE)
        self.assertNotIn("archive_sha256", m)
        self.assertFalse(any(e["path"] == "Integration/TerraLab/manifest.json" for e in m["entries"]))
        for e in m["entries"]:
            p = ROOT / e["path"]
            self.assertTrue(p.is_file(), e["path"])
            self.assertEqual(sha(p), e["sha256"], e["path"])
            self.assertEqual(p.stat().st_size, e["bytes"], e["path"])
        for rel in self.spec["handoff_required_files"]:
            self.assertTrue((ROOT / rel).is_file(), rel)
        self.assertEqual(self.val["status"], "PASS")
        self.assertEqual(self.val["missing_entries"], [])
        self.assertEqual(self.val["hash_mismatches"], [])
        self.assertEqual(self.val["required_files_missing"], [])
        self.assertFalse(self.val["self_referential_archive_hash_embedded"])
        self.assertEqual(self.arch["status"], "PASS")
        self.assertTrue(self.arch["extract_twice_byte_identical"])
        self.assertEqual(self.arch["offline_consumer_build"]["status"], "PASS")
        self.assertFalse(self.arch["network_used"])
        e = self.ev
        self.assertEqual(e["status"], "VERIFIED")
        self.assertEqual(e["predeclared_spec"]["change_log"], [])
        self.assertEqual(e["predeclared_spec"]["sha256"], sha(self.spec_path))
        self.assertEqual(e["local_candidate_verdict"], "SPF_INTEGRATION_CANDIDATE_READY_LOCAL")
        self.assertEqual(e["independent_review"]["status"], "PENDING")
        self.assertFalse(e["independent_review"]["self_awarded"])
        self.assertTrue(all(e["checks"].values()))
        self.assertTrue(all(x["passed"] for x in e["acceptance_matrix"]))
        self.assertEqual(len(e["acceptance_matrix"]), 16)
        self.assertTrue(e["historical_evidence_manifest"]["preexisting_tracked_evidence_unchanged"])
        ps = e["preserved_statuses"]
        self.assertEqual(ps["PRODUCTION_INTEGRATION"], "NOT_STARTED_OFF")
        self.assertEqual(ps["PRODUCTION_SPH_STEPPING"], "OFF")
        self.assertEqual(ps["MIXED_RESOLUTION_SUPPORT"], "MIXED_RESOLUTION_UNSUPPORTED")
        self.assertEqual(ps["PHYSICAL_CUTTING_LAW"], "NOT_MODELED")
        self.assertEqual(ps["UE_SPEEDUP"], "NOT_MEASURED")
        self.assertEqual(ps["ACTUATOR_GRANT"], "NONE_IN_THIS_GATE")
        self.assertFalse(ps["automatic_actuator"])
        self.assertFalse(ps["SAR_SCHEMA_MATCH"])
        self.assertEqual(ps["SAR_migration"], "PARTIAL")
        self.assertFalse(ps["runtime_integration"])
        self.assertEqual(ps["GENERAL_MESH_BACKEND"], "EXPERIMENTAL")
        self.assertEqual(ps["UE_R1"], "PARTIAL_RUNTIME_VERIFIED_SCOPED")
        self.assertEqual(ps["UE_CORE_RUNTIME_VERIFIED_SCOPED"], "NOT_AWARDED")
        self.assertIsNone(ps["NEW_SPF_PIN"])
        self.assertEqual(ps["SAR_2_1_PIN"], SAR_PIN)
        # Scope: no SAR normative files modified relative to Gate C baseline; catalog unchanged.
        diff_sar = subprocess.run(["git", "-C", str(ROOT), "diff", "--name-only", BASELINE, "--", "Integration/SAR"], capture_output=True, text=True).stdout.strip()
        self.assertEqual(diff_sar, "")
        self.assertEqual(sha(ROOT / "Data/Materials/materials.csv"), "4d1e1bbb3b743a708445640bb374fa2e36d39ca77a4e2971c84b5c19acaf8a69")

    def test_native_consumer_sanitizer_benchmark_and_verify_all(self):
        e = self.ev
        self.assertTrue(e["native_build"]["release"]["passed"])
        self.assertTrue(e["native_build"]["debug"]["passed"])
        self.assertGreaterEqual(e["native_build"]["unique_native_release_checks"], 438)
        self.assertEqual(e["native_build"]["debug"]["tests"]["integration_contract_tests"]["pass_count"], 35)
        self.assertTrue(e["native_build"]["release_debug_never_summed"])
        for tag in ("release", "debug"):
            c = e["consumer"][tag]
            self.assertEqual((c["configure_rc"], c["build_rc"], c["run1_rc"], c["run2_rc"]), (0, 0, 0, 0))
            self.assertTrue(c["deterministic_repeat_bytes"])
            self.assertIn("FAILURES=0", c["checks_line"])
        self.assertEqual(e["consumer_benchmark"]["status"], "MEASURED")
        self.assertGreaterEqual(e["consumer_benchmark"]["case_count"], 20)
        for k, v in e["sanitizer_attempts"].items():
            if k == "ubsan_attempt":
                self.assertIn(v["status"], ("PASS", "NOT_RUN"))
                if v["status"] == "NOT_RUN":
                    self.assertTrue(v.get("reason"))
            else:
                self.assertEqual(v["status"], "PASS", k)
        raw = json.loads((ROOT / "Evidence/spf-integration-readiness-consumer-benchmark-raw.json").read_text(encoding="utf-8"))
        self.assertEqual(raw["ue_speedup"], "NOT_MEASURED")
        self.assertEqual(raw["protocol"]["warmup"], 5)
        self.assertEqual(raw["protocol"]["repeats"], 30)
        cases = raw["native_in_process"]["cases"]
        for name in ["coupled_seq_steps_1", "coupled_seq_steps_10", "coupled_seq_steps_100", "coupled_seq_steps_1000",
                     "conduction_chain_cells_1", "conduction_chain_cells_10", "conduction_chain_cells_100",
                     "conduction_chain_cells_1000", "conduction_chain_cells_10000",
                     "conduction_snapshot_roundtrip_1", "conduction_snapshot_roundtrip_10",
                     "conduction_snapshot_roundtrip_100", "conduction_snapshot_roundtrip_1000"]:
            self.assertIn(name, cases)
        for name, c in cases.items():
            self.assertEqual(len(c["raw_ms"]), 30, name)
            self.assertTrue(c["deterministic_repeat_exact"] and c["valid"], name)
            self.assertEqual(c["allocation_counter"], "NOT_MEASURED_STDLIB", name)
            self.assertIn("working/peak set bytes", c["memory_metric_label"], name)
        va = e.get("verify_all", {})
        self.assertIn(va.get("status"), ("PENDING_SEPARATE_VERIFY_ALL_RUN", "PASS"))
        summary_path = ROOT / "Evidence/spf-integration-readiness-1-verify-all-summary.json"
        audit_path = ROOT / "Evidence/spf-integration-readiness-1-verify-all-evidence-audit.json"
        if summary_path.is_file() and audit_path.is_file():
            sm = json.loads(summary_path.read_text(encoding="utf-8"))
            au = json.loads(audit_path.read_text(encoding="utf-8"))
            self.assertEqual(sm["overall"], "PASS")
            self.assertEqual(au["verify_all_returncode"], 0)
            self.assertTrue(au["preexisting_all_byte_identical_after_restore"])
            self.assertEqual(va.get("status"), "PASS")
            self.assertTrue(e.get("finalized_post_verify"))


if __name__ == "__main__":
    unittest.main()
