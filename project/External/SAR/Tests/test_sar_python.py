from __future__ import annotations

import hashlib
import json
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from sar import core, experiments, knowledge, oracle, references  # noqa: E402
from sar.paths import SarError, SAR_CORE_EXE  # noqa: E402


class TestCoreGate(unittest.TestCase):
    def test_binary_exists_and_describe(self):
        self.assertTrue(SAR_CORE_EXE.exists(), "build Core first with Tools/build_core.ps1")
        d = knowledge.describe()
        self.assertEqual(d["sar_version"], "0.1.0")
        self.assertIn("AdaptiveController", " ".join(d["implemented"]))

    def test_profiles(self):
        p = core.profiles()
        names = [x["name"] for x in p["profiles"]]
        self.assertEqual(names, ["terralab_33ms", "standalone_60fps", "standalone_33ms"])
        for prof in p["profiles"]:
            self.assertGreater(prof["target_frame_ms"], 0.0)
            self.assertGreater(prof["vram_reserve_mb"], 0.0)

    def test_contracts_and_issues_and_guides(self):
        c = knowledge.get_contract()
        ids = [x["id"] for x in c["contracts"]]
        for needed in ("RESOURCE-BUDGET-CONTRACT", "ADAPTIVE-CONTROLLER-CONTRACT",
                       "WORK-SCHEDULER-CONTRACT", "SPF-UE-INTERFACE"):
            self.assertIn(needed, ids)
        self.assertGreaterEqual(knowledge.known_issues()["total"], 5)
        guides = knowledge.list_guides()["guides"]
        self.assertIn("START_HERE", guides)
        self.assertIn("SAR honors", knowledge.get_guide("START_HERE")["content"])


class TestOracleTraces(unittest.TestCase):
    def test_all_trace_scenarios(self):
        for sc in ("A", "B", "C", "D", "F", "G", "H", "K"):
            v = experiments.verify_trace_scenario(sc)
            self.assertTrue(v["pass"], f"scenario {sc} failed: {v.get('checks_failed')}")

    def test_scheduler_actuator_scenarios(self):
        for name in ("e", "i", "j"):
            r = core.scenario(name)
            self.assertTrue(r.get("checks_pass"), f"scenario {name} failed: {r}")
        spf = core.scenario("spf")
        self.assertTrue(spf.get("checks_pass"), f"SPF contract mock failed: {spf}")
        self.assertEqual(spf.get("status"), "MOCK_VERIFIED_NOT_RUNTIME_INTEGRATION")

    def test_replay_deterministic_k(self):
        r = experiments.replay("terralab_33ms", "trace_k_replay_long.csv", "K")
        self.assertTrue(r["ok"], r.get("error"))
        self.assertTrue(r["identical"])
        self.assertEqual(r["decision_hash_run1"], r["decision_hash_run2"])

    def test_baseline_vs_sar_d_defect_isolation(self):
        r = experiments.simulate("terralab_33ms", "trace_d_vfx_full.csv", "D")
        self.assertGreaterEqual(r["baseline"]["level"], 1)
        self.assertLess(r["baseline"]["cap_local"], 512)
        subs = {s["action_id"]: s for s in r["sar"]["final_subsystems"]}
        self.assertEqual(subs["gpu_decor_quality"]["level"], 4)
        self.assertEqual(subs["cpu_work_quota"]["level"], 0)
        self.assertTrue(all(d["subsystem"] == "vfx_admission" and d["status"] == "UNRESOLVED"
                            for d in r["sar"]["decisions"]))
        self.assertFalse(r["sar"]["stats"]["physical_caps_modified"])

    def test_benchmark_real_backend(self):
        b = core.benchmark()
        self.assertEqual([x["requests"] for x in b["scheduler"]], [10, 100, 1000, 10000])
        self.assertEqual([x["observations"] for x in b["controller"]], [10, 100, 1000, 10000])
        self.assertIn("NOT game FPS", b["measurement"])
        for row in b["scheduler"]:
            self.assertGreater(row["per_request_us_p50"], 0.0)
            self.assertEqual(row["completed_total"], row["requests"] * row["iterations"])

    def test_analyze_trace(self):
        a = experiments.analyze_trace("trace_a_cpu_only.csv")
        self.assertTrue(a["ok"])
        self.assertEqual(a["rows"], 223)
        self.assertAlmostEqual(a["frame_p95_ms"], 45.0, places=4)

    def test_bad_trace_paths_denied(self):
        with self.assertRaises(SarError):
            experiments.analyze_trace("../Game/README.md")
        with self.assertRaises(SarError):
            experiments.analyze_trace("C:/Windows/win.ini")
        with self.assertRaises(SarError):
            experiments.simulate("terralab_33ms", "trace_a_cpu_only.csv", "A;rm")
        with self.assertRaises(SarError):
            experiments.simulate("not_a_profile", "trace_a_cpu_only.csv", "A")


class TestRegistryAndManifests(unittest.TestCase):
    def test_external_registry(self):
        errs = references.registry_validation_errors()
        self.assertEqual(errs, [])
        ids = [e["id"] for e in references.get_registry()["entries"]]
        self.assertIn("ue-significance-manager", ids)
        self.assertIn("dxgi-queryvideomemoryinfo", ids)
        self.assertIn("drr-deficit-round-robin", ids)
        s = references.search_references(query="gpu", limit=100)
        self.assertGreater(s["total"], 0)
        one = references.inspect_reference("historical-simload-c2-governor")
        self.assertTrue(one["found"])
        self.assertIn("Game", one["entry"]["url"])

    def test_source_manifest_hashes(self):
        manifest = json.loads((ROOT / "SOURCE-MANIFEST.json").read_text(encoding="utf-8"))
        self.assertEqual(manifest["sources"]["SPF"]["head_at_capture"],
                         "b184fffce1e65393948b189439581ea176222096")
        checked = 0
        for e in manifest["entries"]:
            if e.get("audit") == "SOURCE_MISSING":
                continue
            p = ROOT / e["target_path"]
            self.assertTrue(p.exists(), e["target_path"])
            h = hashlib.sha256(p.read_bytes()).hexdigest()
            self.assertEqual(h, e["sha256"], e["target_path"])
            checked += 1
        self.assertGreater(checked, 60)

    def test_historical_manifest_and_originals(self):
        hist = json.loads((ROOT / "HistoricalResearch" / "HISTORICAL-MANIFEST.json").read_text(encoding="utf-8"))
        self.assertGreaterEqual(len(hist["originals"]), 8)
        for e in hist["originals"]:
            if e.get("audit") == "SOURCE_MISSING":
                continue
            p = ROOT / e["target_path"]
            self.assertTrue(p.exists(), e["target_path"])
            self.assertEqual(hashlib.sha256(p.read_bytes()).hexdigest(), e["sha256"])
        statuses = {x["name"]: x["status"] for x in hist["missing_or_found"]}
        self.assertEqual(statuses["Вставленный текст(1).txt"], "SOURCE_MISSING")
        facts = [e for e in hist["originals"] if "Факты и технологии.txt" in e["target_path"]]
        self.assertEqual(len(facts), 1)
        self.assertGreater(facts[0]["size_bytes"], 70000)

    def test_source_status_and_isolation(self):
        st = knowledge.source_status()
        self.assertTrue(st["source_repos_read_only"])
        self.assertIn("Game", st["sources"])
        # Our session must not rewrite source repositories' committed snapshots.
        self.assertEqual(st["drift"]["SPF"]["snapshot_head"], st["sources"]["SPF"]["head_at_capture"])
        # Source manifests must not contain UE assets or credentials
        manifest = json.loads((ROOT / "SOURCE-MANIFEST.json").read_text(encoding="utf-8"))
        for e in manifest["entries"]:
            self.assertFalse(str(e.get("target_path", "")).lower().endswith(".uasset"))
            self.assertNotIn("/Content/", str(e.get("source_path", "")))
            self.assertNotIn("/Saved/", str(e.get("source_path", "")))
        self.assertNotIn("password", json.dumps(manifest).lower())

    def test_versioned_spf_snapshot_hashes(self):
        mpath = ROOT / "Reference" / "SPF-14141044" / "SNAPSHOT-MANIFEST.json"
        self.assertTrue(mpath.exists(), "versioned SPF-14141044 snapshot missing")
        m = json.loads(mpath.read_text(encoding="utf-8"))
        self.assertEqual(m["pinned_commit"], "14141044b42d0a6eda2624c422c681e3a8d4e615")
        checked = 0
        for e in m["entries"]:
            if e.get("audit") == "SOURCE_MISSING":
                continue
            p = ROOT / e["target_path"]
            self.assertTrue(p.exists(), e["target_path"])
            self.assertEqual(hashlib.sha256(p.read_bytes()).hexdigest(), e["sha256"], e["target_path"])
            checked += 1
        self.assertGreaterEqual(checked, 15)
        # Base SPF snapshot must remain immutable/separate.
        self.assertTrue((ROOT / "Reference" / "SPF" / "SPF-REPRESENTATION-MAPPING.md").exists())
        notes = " ".join(m.get("notes", []))
        self.assertIn("SPF-THERMAL-BRIDGE-1", notes)
        src_manifest = json.loads((ROOT / "SOURCE-MANIFEST.json").read_text(encoding="utf-8"))
        self.assertTrue(any(s.get("target") == "Reference/SPF-14141044" for s in src_manifest.get("versioned_snapshots", [])))

    def test_client_config_isolated_venv_and_lock(self):
        cfg = json.loads((ROOT / "MCP" / "OpenCode" / "opencode.json").read_text(encoding="utf-8"))
        server = cfg["mcp"]["servers"]["sangius-adaptive-runtime"]
        self.assertEqual(server["type"], "local")
        self.assertTrue(server["command"][0].replace("\\", "/").endswith("/.venv/Scripts/python.exe"))
        self.assertTrue(server["command"][1].replace("\\", "/").endswith("/MCP/Server/server.py"))
        lock = (ROOT / "MCP" / "Server" / "requirements.lock.txt").read_text(encoding="utf-8")
        self.assertIn("mcp==1.30.0", lock)
        for line in [ln.strip() for ln in lock.splitlines() if ln.strip() and not ln.strip().startswith("#")]:
            self.assertIn("==", line)

    def test_opencode_real_client_evidence(self):
        ev_path = ROOT / "Evidence" / "opencode-client.json"
        if not ev_path.exists():
            self.skipTest("opencode-client evidence not generated yet")
        ev = json.loads(ev_path.read_text(encoding="utf-8"))
        self.assertEqual(ev["status"], "PASS")
        self.assertEqual(ev["client"]["version"], "2.4.5")
        self.assertEqual(ev["client"]["mode"], "--standalone")
        self.assertFalse(ev["global_config_modified"])
        self.assertFalse(ev["credentials_modified"])
        self.assertTrue(ev["checks"]["mcp_tools_invoked_from_opencode"])
        self.assertTrue(ev["checks"]["onboarding_agent_final_json_parsed"])
        self.assertTrue(ev["checks"]["replay_k_identical_reported"])
        self.assertTrue((ROOT / ev["raw_transcript"]).exists())
        self.assertTrue(ev["redacted"])

    def test_ue_status_evidence_honest(self):
        p = ROOT / "Evidence" / "ue-shadow-status.json"
        if not p.exists():
            self.skipTest("UE status evidence not generated yet")
        ev = json.loads(p.read_text(encoding="utf-8"))
        # Must never fake compiled/loaded/RHI/actuator pass when the gate was blocked.
        self.assertIn(ev["ue_status"], {"BLOCKED_PROCESS_CONFLICT", "PARTIAL", "COMPILED_LOADED_VERIFIED"})
        for k in ("compiled", "loaded", "telemetry_verified", "shadow_rhi_verified", "actuator_verified"):
            self.assertIn(k, ev["statuses"])
        if ev["ue_status"] == "BLOCKED_PROCESS_CONFLICT":
            self.assertFalse(ev["statuses"]["compiled"])
            self.assertFalse(ev["statuses"]["loaded"])
            self.assertFalse(ev["statuses"]["telemetry_verified"])
            self.assertFalse(ev["statuses"]["shadow_rhi_verified"])
            self.assertFalse(ev["statuses"]["actuator_verified"])
            self.assertTrue(ev.get("blocking_reason"))
        if ev["ue_status"] == "PARTIAL":
            # Continuation result: compiled/loaded/nullrhi verified; real RHI/actuator not claimed.
            self.assertTrue(ev["statuses"]["compiled"])
            self.assertTrue(ev["statuses"]["loaded"])
            self.assertFalse(ev["statuses"]["actuator_verified"])
            if ev["statuses"].get("shadow_rhi_verified") is False:
                self.assertTrue(ev.get("blocking_reason"))

    def test_actuator_registry_honest(self):
        a = knowledge.actuators()
        ids = {x["id"]: x for x in a["actuators"]}
        self.assertEqual(ids["vfx_admission"]["status"], "EXPLICIT_UNRESOLVED_STANDALONE")
        self.assertEqual(ids["gpu_decor_quality"]["ue_status"], "NOT_IMPLEMENTED")
        self.assertEqual(ids["required_physical_support"]["status"], "OWNED_ELSEWHERE_NOT_MUTATED")


class TestCli(unittest.TestCase):
    def _run(self, *args):
        p = subprocess.run([sys.executable, str(ROOT / "CLI" / "sar.py"), "--compact", *args],
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
                           encoding="utf-8", timeout=120)
        return p, json.loads(p.stdout)

    def test_cli_without_mcp(self):
        p, d = self._run("describe")
        self.assertEqual(p.returncode, 0)
        self.assertEqual(d["sar_version"], "0.1.0")
        p, d = self._run("list-experiments")
        self.assertEqual(len(d["traces"]), 8)
        p, d = self._run("simulate", "--profile", "terralab_33ms", "--trace", "trace_a_cpu_only.csv", "--scenario", "A")
        self.assertTrue(d["ok"])
        subs = {s["action_id"]: s for s in d["sar"]["final_subsystems"]}
        self.assertGreaterEqual(subs["cpu_work_quota"]["level"], 1)
        self.assertEqual(subs["gpu_decor_quality"]["level"], 4)
        p, d = self._run("scenario-e")
        self.assertTrue(d["checks_pass"])
        p, d = self._run("scenario-spf")
        self.assertTrue(d["checks_pass"])
        self.assertEqual(d["status"], "MOCK_VERIFIED_NOT_RUNTIME_INTEGRATION")
        p, d = self._run("reference", "search", "--query", "Chaos")
        self.assertGreaterEqual(d["total"], 1)
        p, d = self._run("contract", "WORK-SCHEDULER-CONTRACT")
        self.assertTrue(d["found"])

    def test_cli_error_exit_code(self):
        p = subprocess.run([sys.executable, str(ROOT / "CLI" / "sar.py"), "--compact", "analyze-trace", "--trace", "../Game/x.csv"],
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, timeout=60)
        self.assertNotEqual(p.returncode, 0)
        d = json.loads(p.stdout)
        self.assertFalse(d["ok"])
        self.assertEqual(d["code"], "PATH_DENIED")


if __name__ == "__main__":
    unittest.main()
