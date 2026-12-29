from __future__ import annotations

import hashlib
import json
import math
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from spf.circuits import ConstantHeatCapacitySink, CoreThermalSink  # noqa: E402
from spf.experiments import run_allowlisted_test  # noqa: E402
from spf.rlc import RLCTransientState, simulate_rlc  # noqa: E402
from spf.rlc_suite import run_rlc_suite  # noqa: E402


def _rc(**kw):
    p = {"topology": "rc", "R_coil_ohm": 2.0, "R_load_ohm": 0.0, "C_F": 0.5,
         "q0_C": 0.0, "voltage_initial_V": 10.0, "steps": 10, "dt_s": 0.1}
    p.update(kw)
    return p


def _rl(**kw):
    p = {"topology": "rl", "R_coil_ohm": 2.0, "R_load_ohm": 1.0, "L_H": 1.5,
         "i0_A": 0.0, "voltage_initial_V": 3.0, "steps": 10, "dt_s": 0.1}
    p.update(kw)
    return p


def _rlc(**kw):
    p = {"topology": "rlc", "R_coil_ohm": 0.4, "R_load_ohm": 0.2, "L_H": 0.1, "C_F": 1e-4,
         "q0_C": 0.0, "i0_A": 0.0, "voltage_initial_V": 10.0, "steps": 100, "dt_s": 1e-4}
    p.update(kw)
    return p


class RlcDynamicsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.spec_path = ROOT / "Data/Reference/spf_em_rlc_dynamics_spec.json"
        cls.evidence_path = ROOT / "Evidence/spf-em-rlc-dynamics-1.json"
        cls.bench_path = ROOT / "Evidence/spf-em-rlc-dynamics-benchmark-raw.json"
        cls.corpus_path = ROOT / "Evidence/spf-em-rlc-dynamics-corpus.json"
        cls.spec = json.loads(cls.spec_path.read_text(encoding="utf-8"))
        cls.evidence = json.loads(cls.evidence_path.read_text(encoding="utf-8")) if cls.evidence_path.exists() else {}
        cls.live = run_rlc_suite()

    def test_predeclared_spec_and_scope(self) -> None:
        s = self.spec
        self.assertEqual(s["gate"], "SPF-EM-RLC-DYNAMICS-REFERENCE-1")
        self.assertTrue(s["created_before_implementation"])
        self.assertEqual(s["change_log"], [])
        self.assertEqual(s["baseline_commit"], "af586a73a6858f6cfb329c74c43c44a4e804ccf1")
        self.assertEqual(s["seeded_corpus"]["seed"], 20261228)
        self.assertEqual(s["seeded_corpus"]["valid_boundary_count"], 40)
        self.assertEqual(s["seeded_corpus"]["typed_invalid_count"], 12)
        self.assertEqual(len(s["acceptance_matrix"]), 16)
        self.assertEqual(hashlib.sha256(self.spec_path.read_bytes()).hexdigest(), self.live["spec_sha256"])
        self.assertEqual(s["preserved_flags"]["PRODUCTION_INTEGRATION"], "NOT_STARTED_OFF")

    def test_reference_rc_rl_rlc_lossless_events_and_refusals(self) -> None:
        # RC analytic charge
        r = simulate_rlc(_rc())
        qexp = 5.0 * (1.0 - math.exp(-1.0))
        self.assertTrue(r["ok"])
        self.assertAlmostEqual(r["final_q_C"], qexp, places=10)
        self.assertAlmostEqual(r["final_i_A"], 5.0 * math.exp(-1.0), places=9)
        self.assertAlmostEqual(r["W_source_total_J"], r["delta_stored_energy_J"] + r["Q_total_J"], places=10)
        self.assertEqual(r["compensation_J"], 0.0)
        # RL stiff x=2.4 exact positive unlike E1 default
        stiff = simulate_rlc(_rl(R_coil_ohm=0.6, R_load_ohm=0.0, L_H=1.5, i0_A=2.0,
                                 voltage_initial_V=0.0, dt_s=6.0, steps=1))
        self.assertTrue(stiff["ok"])
        self.assertAlmostEqual(stiff["final_i_A"], 2.0 * math.exp(-2.4), places=11)
        self.assertGreater(stiff["final_i_A"], 0.0)
        # lossless LC quarter cycle exact and Q=0
        ll = simulate_rlc(_rlc(R_coil_ohm=0.0, R_load_ohm=0.0, L_H=1.0, C_F=1.0, q0_C=1.0,
                               voltage_initial_V=0.0, dt_s=math.pi / 2.0, steps=1))
        self.assertTrue(ll["ok"])
        self.assertAlmostEqual(ll["final_q_C"], 0.0, places=10)
        self.assertAlmostEqual(ll["final_i_A"], -1.0, places=10)
        self.assertEqual(ll["Q_total_J"], 0.0)
        self.assertAlmostEqual(ll["final_stored_energy_J"], 0.5, places=10)
        # exact event split
        ev = simulate_rlc(_rc(R_coil_ohm=1.0, C_F=1.0, voltage_initial_V=10.0, dt_s=1.0, steps=1,
                              voltage_events=[{"time_s": 0.1, "voltage_V": 0.0}]))
        q1 = 10.0 * (1.0 - math.exp(-0.1))
        self.assertTrue(ev["ok"])
        self.assertAlmostEqual(ev["final_q_C"], q1 * math.exp(-0.9), places=10)
        self.assertAlmostEqual(ev["W_source_total_J"], 10.0 * q1, places=9)
        # refusals
        self.assertEqual(simulate_rlc({**_rc(), "topology": "spatial"})["status"], "REFUSED_UNSUPPORTED_TOPOLOGY")
        self.assertEqual(simulate_rlc(_rc(R_coil_ohm=0.0, R_load_ohm=0.0))["status"], "REFUSED_NUMERIC_DOMAIN")
        self.assertEqual(simulate_rlc({**_rc(), "switch": True})["status"], "REFUSED_TOPOLOGY_EVENT_NOT_MODELED")
        self.assertEqual(simulate_rlc(_rc(steps=0))["status"], "REFUSED_BUDGET_EXCEEDED")
        self.assertEqual(simulate_rlc(_rlc(L_H=float("nan")))["status"], "REFUSED_NONFINITE")

    def test_state_thermal_replay_conflict_stale_and_rollback(self) -> None:
        sink = ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0)
        st = RLCTransientState(_rc(R_coil_ohm=2.0, R_load_ohm=1.0, C_F=0.5,
                                   voltage_initial_V=10.0, dt_s=0.1), sink)
        r1 = st.run("r1", 1.0)
        self.assertTrue(r1["ok"])
        self.assertEqual(r1["thermal_update_count"], 1)
        self.assertGreater(r1["Q_coil_total_J"], 0.0)
        self.assertAlmostEqual(r1["Q_load_total_J"], 0.5 * r1["Q_coil_total_J"], places=9)
        self.assertAlmostEqual((r1["thermal_state_after"]["internal_energy_J"]
                                - r1["thermal_state_before"]["internal_energy_J"]),
                               r1["Q_coil_total_J"], places=9)
        snap = st.state_dict()
        self.assertTrue(st.run("r1", 1.0)["idempotent_replay"])
        self.assertEqual(st.run("r1", 2.0)["status"], "REFUSED_REQUEST_ID_CONFLICT")
        self.assertEqual(st.run("r2", 1.0, expected_revision=1)["status"], "REFUSED_STALE_REVISION")
        self.assertEqual(st.run("r3", 0.0)["status"], "REFUSED_NUMERIC_DOMAIN")
        self.assertEqual(st.state_dict(), snap)
        self.assertEqual(st.revision, 2)
        self.assertEqual(st.thermal_sink.api_calls, 1)

        class Fail:
            def state_dict(self): return {"kind": "FAIL", "internal_energy_J": 100.0}
            def apply_heat(self, h): return {"status": "REFUSED_TEST", "ok": False, "reason": "injected"}
        fs = RLCTransientState(_rc(R_coil_ohm=2.0, R_load_ohm=1.0, C_F=0.5, voltage_initial_V=10.0, dt_s=0.1), Fail())
        before = fs.state_dict()
        self.assertEqual(fs.run("fail", 1.0)["status"], "REFUSED_THERMAL_SINK_FAILURE")
        self.assertEqual(fs.state_dict(), before)
        self.assertEqual(fs.revision, 1)
        # load-only heat never calls thermal sink; zero lossless also not
        st0 = RLCTransientState(_rc(R_coil_ohm=0.0, R_load_ohm=2.0, C_F=0.5, voltage_initial_V=10.0, dt_s=0.1),
                                ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0))
        r0 = st0.run("load", 1.0)
        self.assertTrue(r0["ok"])
        self.assertEqual(r0["Q_coil_total_J"], 0.0)
        self.assertGreater(r0["Q_load_total_J"], 0.0)
        self.assertEqual(r0["thermal_update_count"], 0)
        self.assertEqual(st0.thermal_sink.api_calls, 0)
        # existing verified CoreThermalSink
        stc = RLCTransientState(_rc(R_coil_ohm=2.0, R_load_ohm=1.0, C_F=0.5, voltage_initial_V=10.0, dt_s=0.1),
                                CoreThermalSink("Copper", 0.2, 300.0, valid_min_K=280.0, valid_max_K=400.0))
        rc = stc.run("core", 1.0)
        self.assertTrue(rc["ok"])
        self.assertEqual(rc["thermal_update_count"], 1)
        self.assertTrue(rc["thermal_transfer_detail"]["thermal_api_energy_conserved"])

    def test_live_suite_parity_and_capability(self) -> None:
        live = self.live
        self.assertEqual(live["status"], "VERIFIED", [k for k, v in live["checks"].items() if not v])
        self.assertTrue(all(live["checks"].values()))
        p = live["parity"]
        self.assertEqual(p["status"], "PASS")
        self.assertEqual(p["case_count"], 52)
        self.assertEqual(p["valid_cases"], 40)
        self.assertEqual(p["refusal_cases"], 12)
        self.assertEqual(p["mismatch_count"], 0)
        self.assertEqual(p["refusal_matches"], 12)
        self.assertGreater(p["numeric_checks"], 2000)
        self.assertLessEqual(p["max_error_to_tolerance_ratio"], 1.0)
        self.assertEqual(live["RLC_REFERENCE"], "VERIFIED_SCOPED")
        self.assertEqual(live["RLC_NATIVE_PARITY"], "VERIFIED_SCOPED")
        self.assertEqual(live["RLC_THERMAL_JOURNAL"], "VERIFIED_SCOPED_PYTHON")
        self.assertEqual(live["RLC_NATIVE_TRANSACTION_PARITY"], "NOT_CLAIMED")
        self.assertEqual(live["capability_matrix"]["ngspice_oracle"], "NOT_RUN_NOT_INSTALLED")
        self.assertTrue(all(live["analytic"]["values"]["A13_negative_checks"].values()))

    def test_evidence_acceptance_benchmark_native_preserved(self) -> None:
        e = self.evidence
        self.assertTrue(e, "Gate A evidence missing")
        self.assertEqual(e["gate"], "SPF-EM-RLC-DYNAMICS-REFERENCE-1")
        self.assertEqual(e["status"], "VERIFIED")
        self.assertEqual(e["baseline_commit_expected"], "af586a73a6858f6cfb329c74c43c44a4e804ccf1")
        anc = subprocess.run(["git", "-C", str(ROOT), "merge-base", "--is-ancestor",
                              "af586a73a6858f6cfb329c74c43c44a4e804ccf1", "HEAD"],
                             stdin=subprocess.DEVNULL, capture_output=True, check=False)
        self.assertEqual(anc.returncode, 0)
        self.assertEqual(e["predeclared_spec"]["change_log"], [])
        self.assertEqual(len(e["acceptance_matrix"]), 16)
        self.assertTrue(all(x["passed"] for x in e["acceptance_matrix"]))
        self.assertTrue(all(e["checks"].values()))
        self.assertEqual(e["parity"]["mismatch_count"], 0)
        self.assertTrue(e["native_build"]["release_tests"]["passed"])
        self.assertTrue(e["native_build"]["debug_tests"]["passed"])
        self.assertGreaterEqual(e["native_build"]["release_tests"]["pass_count"], 29)
        self.assertEqual(e["native_build"]["debug_tests"]["pass_count"], e["native_build"]["release_tests"]["pass_count"])
        self.assertIn(e["sanitizer_attempts"]["asan"]["status"], ("PASS", "NOT_RUN"))
        self.assertIn(e["sanitizer_attempts"]["ubsan"]["status"], ("PASS", "NOT_RUN"))
        self.assertEqual(e["RLC_REFERENCE"], "VERIFIED_SCOPED")
        self.assertEqual(e["RLC_NATIVE_PARITY"], "VERIFIED_SCOPED")
        self.assertEqual(e["RLC_THERMAL_JOURNAL"], "VERIFIED_SCOPED_PYTHON")
        self.assertEqual(e["RLC_NATIVE_TRANSACTION_PARITY"], "NOT_CLAIMED")
        raw = json.loads(self.bench_path.read_text(encoding="utf-8"))
        self.assertEqual(raw["gate"], "SPF-EM-RLC-DYNAMICS-REFERENCE-1")
        self.assertEqual(raw["protocol"]["warmup"], 5)
        self.assertEqual(raw["protocol"]["repeats"], 30)
        self.assertEqual(raw["ue_speedup"], "NOT_MEASURED")
        self.assertIn("rlc_rc_charge_active_1000_circuits", raw["native_in_process"]["cases"])
        self.assertIn("rlc_rlc_lossless_oscillation_1000_circuits", raw["native_in_process"]["cases"])
        self.assertIn("rlc_idle_zero_residual_noop_1000_circuits", raw["native_in_process"]["cases"])
        self.assertIn("python_rc_batch_1000_circuits", raw["python_stage"]["cases"])
        self.assertIn("cli_rlc_subprocess_1_protocol", raw["cli_subprocess"]["cases"])
        for section in ("native_in_process", "python_stage", "cli_subprocess"):
            for item in raw[section]["cases"].values():
                self.assertTrue(item["valid"])
                self.assertTrue(item["deterministic_repeat_exact"])
                self.assertEqual(len(item["raw_ms"]), 30)
                self.assertGreater(item["median_ms"], 0.0)
                self.assertGreater(item["p95_ms"], 0.0)
                self.assertIn("memory_metric_label", item)
        corpus = json.loads(self.corpus_path.read_text(encoding="utf-8"))
        self.assertEqual(corpus["seed"], 20261228)
        self.assertEqual(corpus["valid_boundary_count"], 40)
        self.assertEqual(corpus["typed_invalid_count"], 12)
        self.assertEqual(len(corpus["cases"]), 52)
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
        self.assertTrue(e["historical_evidence_manifest"]["preexisting_tracked_evidence_unchanged"])
        self.assertEqual(e["archive_reproducibility"]["status"], "PASS")
        pf = json.loads((ROOT / "Evidence/spf-em-pack4-preflight.json").read_text(encoding="utf-8"))
        self.assertEqual(pf["head"], "af586a73a6858f6cfb329c74c43c44a4e804ccf1")
        self.assertTrue(pf["baseline_python_tests"]["expected_231_observed"])
        self.assertEqual(pf["baseline_native_tests"]["actual_sum"], 289)
        self.assertTrue(pf["pack3_local_artifact_audit"]["no_reproducible_blocking_defect_found"])
        self.assertEqual(pf["ngspice_oracle"]["status"], "NOT_RUN_NOT_INSTALLED")

    def test_allowlisted_cli_mcp_and_cli_rlc_subprocess(self) -> None:
        res = run_allowlisted_test("em_rlc_dynamics")
        self.assertEqual(res["status"], "OK")
        self.assertTrue(res["passed"], res)
        check = res["checks"][0]
        self.assertEqual(check["status"], "VERIFIED")
        self.assertEqual(check["RLC_REFERENCE"], "VERIFIED_SCOPED")
        self.assertEqual(check["RLC_NATIVE_TRANSACTION_PARITY"], "NOT_CLAIMED")
        self.assertFalse(check["preserved_statuses"]["automatic_actuator"])
        self.assertIn("em_rlc_dynamics", (ROOT / "MCP/Server/server.py").read_text(encoding="utf-8"))
        self.assertIn("em_rlc_dynamics", (ROOT / "CLI/spf.py").read_text(encoding="utf-8"))
        proto = _rc()
        with tempfile.TemporaryDirectory() as td:
            p = Path(td) / "p.json"
            p.write_text(json.dumps(proto), encoding="utf-8")
            cp = subprocess.run([sys.executable, "-X", "utf8", str(ROOT / "CLI/spf.py"), "--compact",
                                 "rlc-simulate", "--protocol-file", str(p)],
                                stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", timeout=60)
            self.assertEqual(cp.returncode, 0, cp.stderr)
            obj = json.loads(cp.stdout)
            self.assertTrue(obj["ok"])
            self.assertEqual(obj["status"], "OK")


if __name__ == "__main__":
    unittest.main()
