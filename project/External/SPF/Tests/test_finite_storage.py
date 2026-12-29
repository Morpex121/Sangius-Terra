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
from spf.finite_storage import FiniteEnergySession, simulate_finite_storage  # noqa: E402
from spf.finite_storage_suite import run_finite_storage_suite  # noqa: E402


def _res(**kw):
    p = {"topology": "resistor", "steps": 1, "dt_s": 5.0, "E_capacity_J": 200.0, "E_available_J": 100.0,
         "V_oc_V": 10.0, "R_int_ohm": 1.0, "i_max_A": 2.0, "P_terminal_max_W": 20.0,
         "R_coil_ohm": 0.0, "R_load_ohm": 9.0}
    p.update(kw); return p


def _rc(**kw):
    p = {"topology": "rc", "steps": 1, "dt_s": 1.0, "E_capacity_J": 1000.0, "E_available_J": 1000.0,
         "V_oc_V": 10.0, "R_int_ohm": 0.5, "i_max_A": 100.0, "P_terminal_max_W": 1000.0,
         "R_coil_ohm": 0.0, "R_load_ohm": 0.5, "C_F": 1.0, "q0_C": 0.0, "i0_A": 0.0}
    p.update(kw); return p


def _rlc(**kw):
    p = {"topology": "rlc", "steps": 1, "dt_s": 0.5, "E_capacity_J": 100.0, "E_available_J": 100.0,
         "V_oc_V": 1.0, "R_int_ohm": 2.0, "i_max_A": 10.0, "P_terminal_max_W": 1000.0,
         "R_coil_ohm": 0.0, "R_load_ohm": 2.0, "L_H": 1.0, "C_F": 0.25, "q0_C": 0.0, "i0_A": 0.0}
    p.update(kw); return p


class FiniteEnergyStorageTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.spec_path = ROOT / "Data/Reference/spf_em_finite_energy_storage_spec.json"
        cls.evidence_path = ROOT / "Evidence/spf-em-finite-energy-storage-1.json"
        cls.bench_path = ROOT / "Evidence/spf-em-finite-energy-storage-benchmark-raw.json"
        cls.corpus_path = ROOT / "Evidence/spf-em-finite-energy-storage-corpus.json"
        cls.spec = json.loads(cls.spec_path.read_text(encoding="utf-8"))
        cls.evidence = json.loads(cls.evidence_path.read_text(encoding="utf-8")) if cls.evidence_path.exists() else {}
        cls.live = run_finite_storage_suite()

    def test_predeclared_spec_and_scope(self) -> None:
        s = self.spec
        self.assertEqual(s["gate"], "SPF-EM-FINITE-ENERGY-STORAGE-1")
        self.assertTrue(s["created_before_implementation"])
        self.assertEqual(s["change_log"], [])
        self.assertEqual(s["baseline_commit"], "c19844fed5361465483a9aa807cefd6c39ab4857")
        self.assertEqual(s["seeded_corpus"]["seed"], 20261229)
        self.assertEqual(s["seeded_corpus"]["valid_boundary_count"], 40)
        self.assertEqual(s["seeded_corpus"]["typed_invalid_count"], 12)
        self.assertEqual(len(s["acceptance_matrix"]), 16)
        self.assertEqual(hashlib.sha256(self.spec_path.read_bytes()).hexdigest(), self.live["spec_sha256"])
        self.assertEqual(s["preserved_flags"]["PRODUCTION_INTEGRATION"], "NOT_STARTED_OFF")
        self.assertEqual(s["capability_matrix_expected"]["E2_MOTOR_COUPLING"], "NOT_RUN_NOT_IMPLEMENTED")

    def test_reservoir_analytic_split_rollback_rc_rl_rlc_and_refusals(self) -> None:
        r = simulate_finite_storage(_res())
        self.assertTrue(r["ok"])
        self.assertAlmostEqual(r["final_terminal_current_A"], 1.0, places=12)
        self.assertAlmostEqual(r["final_terminal_voltage_V"], 9.0, places=12)
        self.assertAlmostEqual(r["final_terminal_power_W"], 9.0, places=12)
        self.assertAlmostEqual(r["W_source_oc_total_J"], 50.0, places=10)
        self.assertAlmostEqual(r["W_terminal_total_J"], 45.0, places=10)
        self.assertAlmostEqual(r["Q_internal_total_J"], 5.0, places=10)
        self.assertAlmostEqual(r["Q_load_total_J"], 45.0, places=10)
        self.assertAlmostEqual(r["W_terminal_total_J"] + r["Q_internal_total_J"], r["W_source_oc_total_J"], places=10)
        self.assertAlmostEqual(r["full_ledger_residual_J"], 0.0, places=9)
        self.assertEqual(r["compensation_J"], 0.0)
        # depletion event split and rollback bound
        sp = simulate_finite_storage(_res(dt_s=15.0))
        self.assertTrue(sp["ok"])
        self.assertTrue(sp["depleted_event_split"])
        self.assertAlmostEqual(sp["depleted_at_time_s"], 10.0, places=9)
        self.assertEqual(sp["final_reservoir_energy_J"], 0.0)
        self.assertEqual(sp["final_terminal_current_A"], 0.0)
        self.assertLessEqual(abs(sp["full_ledger_residual_J"]), 1e-8)
        self.assertAlmostEqual(sp["Q_load_total_J"], 90.0, places=8)
        rb = simulate_finite_storage(_res(dt_s=15.0, depletion_policy="rollback"))
        self.assertEqual(rb["status"], "REFUSED_INSUFFICIENT_SOURCE_ENERGY")
        self.assertAlmostEqual(rb["admissible_interval_s"], 10.0, places=9)
        self.assertNotIn("final_reservoir_energy_J", rb)
        # RC charge analytic closed ledger
        pr = _rc(); rc = simulate_finite_storage(pr)
        self.assertTrue(rc["ok"])
        self.assertAlmostEqual(rc["full_ledger_residual_J"], 0.0, places=9)
        self.assertAlmostEqual(rc["W_terminal_total_J"],
                               rc["delta_circuit_stored_energy_J"] + rc["Q_load_total_J"] + rc["Q_coil_total_J"], places=9)
        self.assertGreater(rc["Q_internal_total_J"], 0.0)
        self.assertGreater(rc["Q_load_total_J"], 0.0)
        # zero draw steady RC
        z = simulate_finite_storage(_rc(q0_C=10.0, steps=2, dt_s=0.5, E_available_J=50.0))
        self.assertTrue(z["ok"])
        self.assertEqual(z["W_source_oc_total_J"], 0.0)
        self.assertEqual(z["final_reservoir_energy_J"], 50.0)
        self.assertEqual(z["Q_internal_total_J"], 0.0)
        # finite RLC critical
        rl = simulate_finite_storage(_rlc())
        self.assertTrue(rl["ok"])
        self.assertAlmostEqual(rl["full_ledger_residual_J"], 0.0, places=9)
        self.assertAlmostEqual(rl["W_source_oc_total_J"], rl["W_terminal_total_J"] + rl["Q_internal_total_J"], places=9)
        # refusals
        self.assertEqual(simulate_finite_storage({**_res(), "i_max_A": 0.5})["status"], "REFUSED_SOURCE_OVERCURRENT")
        self.assertEqual(simulate_finite_storage({**_res(), "P_terminal_max_W": 5.0})["status"], "REFUSED_SOURCE_OVERPOWER")
        self.assertEqual(simulate_finite_storage({**_res(), "E_available_J": 0.0})["status"], "REFUSED_SOURCE_DEPLETED")
        self.assertEqual(simulate_finite_storage(_rc(q0_C=20.0))["status"], "REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED")
        self.assertEqual(simulate_finite_storage({**_res(), "allow_charging": True})["status"], "REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED")
        self.assertEqual(simulate_finite_storage({**_res(), "battery_chemistry": True})["status"], "REFUSED_BATTERY_CHEMISTRY_NOT_MODELED")
        self.assertEqual(simulate_finite_storage({**_res(), "e2_motor": True})["status"], "REFUSED_E2_COUPLING_NOT_IMPLEMENTED")
        self.assertEqual(simulate_finite_storage(_rlc(R_int_ohm=1.0, R_load_ohm=0.5, L_H=1.0, C_F=1.0))["status"],
                         "REFUSED_SOURCE_RLC_UNSUPPORTED_SCOPE")
        self.assertEqual(simulate_finite_storage({**_res(), "topology": "spatial"})["status"], "REFUSED_UNSUPPORTED_TOPOLOGY")

    def test_state_thermal_replay_conflict_stale_rollback_restart(self) -> None:
        sink = ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0)
        st = FiniteEnergySession(_rc(), sink)
        r1 = st.run("r1", 1.0)
        self.assertTrue(r1["ok"])
        self.assertEqual(r1["thermal_update_count"], 1)
        self.assertGreater(r1["Q_internal_J"], 0.0)
        self.assertAlmostEqual(r1["thermal_state_after"]["temperature_K"], 300.0 + r1["Q_internal_J"] / 10.0, places=8)
        self.assertAlmostEqual(r1["thermal_balance_residual_J"], 0.0, places=8)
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
        fs = FiniteEnergySession(_rc(), Fail())
        before = fs.state_dict()
        self.assertEqual(fs.run("fail", 1.0)["status"], "REFUSED_THERMAL_SINK_FAILURE")
        self.assertEqual(fs.state_dict(), before)
        self.assertEqual(fs.revision, 1)
        # existing verified CoreThermalSink
        stc = FiniteEnergySession(_rc(), CoreThermalSink("Copper", 0.2, 300.0, valid_min_K=280.0, valid_max_K=400.0))
        rc = stc.run("core", 1.0)
        self.assertTrue(rc["ok"])
        self.assertEqual(rc["thermal_update_count"], 1)
        self.assertTrue(rc["thermal_transfer_detail"]["thermal_api_energy_conserved"])
        # depletion event split then depleted refusal/no replay double heat
        sr = FiniteEnergySession(_res(dt_s=15.0), ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0))
        rsplit = sr.run("split", 15.0)
        self.assertTrue(rsplit["ok"])
        self.assertTrue(rsplit["depleted_event_split"])
        self.assertEqual(sr.E_available, 0.0)
        self.assertEqual(sr.thermal_sink.api_calls, 1)
        self.assertTrue(sr.run("split", 15.0)["idempotent_replay"])
        self.assertEqual(sr.thermal_sink.api_calls, 1)
        self.assertEqual(sr.run("after", 1.0)["status"], "REFUSED_SOURCE_DEPLETED")
        # rollback refusal unchanged + admissible bound + retry
        sroll = FiniteEnergySession(_res(dt_s=15.0, depletion_policy="rollback"), None)
        snap2 = sroll.state_dict()
        rr = sroll.run("roll", 15.0)
        self.assertEqual(rr["status"], "REFUSED_INSUFFICIENT_SOURCE_ENERGY")
        self.assertGreater(rr["admissible_interval_s"], 0.0)
        self.assertEqual(sroll.state_dict(), snap2)
        self.assertTrue(sroll.run("small", 5.0)["ok"])
        # zero draw RC steady no sink call
        st0 = FiniteEnergySession(_rc(q0_C=10.0), ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0))
        r0 = st0.run("zero", 1.0)
        self.assertTrue(r0["ok"])
        self.assertEqual(r0["Q_internal_J"], 0.0)
        self.assertEqual(r0["thermal_update_count"], 0)
        self.assertEqual(st0.thermal_sink.api_calls, 0)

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
        self.assertEqual(live["FINITE_ENERGY_STORAGE_REFERENCE"], "VERIFIED_SCOPED")
        self.assertEqual(live["FINITE_ENERGY_STORAGE_NATIVE_PARITY"], "VERIFIED_SCOPED")
        self.assertEqual(live["FINITE_ENERGY_STORAGE_STATE_JOURNAL"], "VERIFIED_SCOPED_PYTHON")
        self.assertEqual(live["FINITE_ENERGY_STORAGE_NATIVE_TRANSACTION_PARITY"], "NOT_CLAIMED")
        self.assertEqual(live["E2_MOTOR_COUPLING"], "NOT_RUN_NOT_IMPLEMENTED")
        self.assertEqual(live["BATTERY_CHEMISTRY_SOC"], "NOT_MODELED")
        self.assertEqual(live["RECHARGE_REGENERATION"], "NOT_IMPLEMENTED_REFUSED")
        self.assertEqual(live["NGSPICE_ORACLE"], "NOT_RUN_NOT_INSTALLED")
        self.assertTrue(all(live["analytic"]["values"]["B10_negative_checks"].values()))

    def test_evidence_acceptance_benchmark_native_preserved(self) -> None:
        e = self.evidence
        self.assertTrue(e, "Gate B evidence missing")
        self.assertEqual(e["gate"], "SPF-EM-FINITE-ENERGY-STORAGE-1")
        self.assertEqual(e["status"], "VERIFIED")
        self.assertEqual(e["baseline_commit_expected"], "c19844fed5361465483a9aa807cefd6c39ab4857")
        anc = subprocess.run(["git", "-C", str(ROOT), "merge-base", "--is-ancestor",
                              "c19844fed5361465483a9aa807cefd6c39ab4857", "HEAD"],
                             stdin=subprocess.DEVNULL, capture_output=True, check=False)
        self.assertEqual(anc.returncode, 0)
        self.assertEqual(e["predeclared_spec"]["change_log"], [])
        self.assertEqual(len(e["acceptance_matrix"]), 16)
        self.assertTrue(all(x["passed"] for x in e["acceptance_matrix"]))
        self.assertTrue(all(e["checks"].values()))
        self.assertEqual(e["parity"]["mismatch_count"], 0)
        self.assertTrue(e["native_build"]["release_tests"]["passed"])
        self.assertTrue(e["native_build"]["debug_tests"]["passed"])
        self.assertGreaterEqual(e["native_build"]["release_tests"]["pass_count"], 28)
        self.assertEqual(e["native_build"]["debug_tests"]["pass_count"], e["native_build"]["release_tests"]["pass_count"])
        self.assertIn(e["sanitizer_attempts"]["asan"]["status"], ("PASS", "NOT_RUN"))
        self.assertIn(e["sanitizer_attempts"]["ubsan"]["status"], ("PASS", "NOT_RUN"))
        self.assertEqual(e["FINITE_ENERGY_STORAGE_REFERENCE"], "VERIFIED_SCOPED")
        self.assertEqual(e["FINITE_ENERGY_STORAGE_NATIVE_PARITY"], "VERIFIED_SCOPED")
        self.assertEqual(e["FINITE_ENERGY_STORAGE_STATE_JOURNAL"], "VERIFIED_SCOPED_PYTHON")
        self.assertEqual(e["FINITE_ENERGY_STORAGE_NATIVE_TRANSACTION_PARITY"], "NOT_CLAIMED")
        self.assertEqual(e["E2_MOTOR_COUPLING"], "NOT_RUN_NOT_IMPLEMENTED")
        self.assertEqual(e["BATTERY_CHEMISTRY_SOC"], "NOT_MODELED")
        self.assertEqual(e["RECHARGE_REGENERATION"], "NOT_IMPLEMENTED_REFUSED")
        raw = json.loads(self.bench_path.read_text(encoding="utf-8"))
        self.assertEqual(raw["gate"], "SPF-EM-FINITE-ENERGY-STORAGE-1")
        self.assertEqual(raw["protocol"]["warmup"], 5)
        self.assertEqual(raw["protocol"]["repeats"], 30)
        self.assertEqual(raw["ue_speedup"], "NOT_MEASURED")
        self.assertIn("fs_resistor_active_1000_circuits", raw["native_in_process"]["cases"])
        self.assertIn("fs_rc_active_1000_circuits", raw["native_in_process"]["cases"])
        self.assertIn("fs_resistor_depletion_event_split_1000_circuits", raw["native_in_process"]["cases"])
        self.assertIn("fs_rc_zero_draw_steady_noop_1000_circuits", raw["native_in_process"]["cases"])
        self.assertIn("python_stateful_longrun_1000_requests", raw["python_stage"]["cases"])
        self.assertIn("python_stateful_longrun_1000_requests", raw["long_run_stateful"])
        self.assertIn("cli_finite_storage_subprocess_1_protocol", raw["cli_subprocess"]["cases"])
        for section in ("native_in_process", "python_stage", "cli_subprocess"):
            for item in raw[section]["cases"].values():
                self.assertTrue(item["valid"])
                self.assertTrue(item["deterministic_repeat_exact"])
                self.assertEqual(len(item["raw_ms"]), 30)
                self.assertGreater(item["median_ms"], 0.0)
                self.assertGreater(item["p95_ms"], 0.0)
                self.assertIn("memory_metric_label", item)
        self.assertEqual(raw["long_run_stateful"]["python_stateful_longrun_1000_requests"]["drift"], 0.0)
        corpus = json.loads(self.corpus_path.read_text(encoding="utf-8"))
        self.assertEqual(corpus["seed"], 20261229)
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

    def test_allowlisted_cli_mcp_and_cli_storage_subprocess(self) -> None:
        res = run_allowlisted_test("em_finite_energy_storage")
        self.assertEqual(res["status"], "OK")
        self.assertTrue(res["passed"], res)
        check = res["checks"][0]
        self.assertEqual(check["status"], "VERIFIED")
        self.assertEqual(check["FINITE_ENERGY_STORAGE_REFERENCE"], "VERIFIED_SCOPED")
        self.assertEqual(check["FINITE_ENERGY_STORAGE_NATIVE_TRANSACTION_PARITY"], "NOT_CLAIMED")
        self.assertEqual(check["E2_MOTOR_COUPLING"], "NOT_RUN_NOT_IMPLEMENTED")
        self.assertFalse(check["preserved_statuses"]["automatic_actuator"])
        self.assertIn("em_finite_energy_storage", (ROOT / "MCP/Server/server.py").read_text(encoding="utf-8"))
        self.assertIn("em_finite_energy_storage", (ROOT / "CLI/spf.py").read_text(encoding="utf-8"))
        with tempfile.TemporaryDirectory() as td:
            p = Path(td) / "p.json"
            p.write_text(json.dumps(_res()), encoding="utf-8")
            cp = subprocess.run([sys.executable, "-X", "utf8", str(ROOT / "CLI/spf.py"), "--compact",
                                 "finite-storage-simulate", "--protocol-file", str(p)],
                                stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", timeout=60)
            self.assertEqual(cp.returncode, 0, cp.stderr)
            obj = json.loads(cp.stdout)
            self.assertTrue(obj["ok"])
            self.assertEqual(obj["status"], "OK")


if __name__ == "__main__":
    unittest.main()
