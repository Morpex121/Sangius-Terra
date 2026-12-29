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

from spf.circuits import ConstantHeatCapacitySink, CoreThermalSink  # noqa: E402
from spf.eddy_current import (  # noqa: E402
    EddyCurrentState,
    exact_constant_emf_step,
    simulate_eddy_current,
)
from spf.eddy_current_suite import run_eddy_current_suite  # noqa: E402
from spf.experiments import run_allowlisted_test  # noqa: E402


def _base_time():
    return {
        "mode": "time_flux", "steps": 50, "dt_s": 0.002, "t0_s": 0.0,
        "L_H": 1.5, "R_coil_ohm": 0.6, "R_load_ohm": 0.0, "i0": 2.0,
        "lambda_mode": "constant", "lambda0_Wb": 0.0, "lambda_rate_Wb_per_s": 0.0,
        "lambda_amp_Wb": 0.0, "lambda_omega_rad_s": 0.0, "lambda_phase_rad": 0.0,
    }


def _base_motion():
    p = _base_time()
    p.update({
        "mode": "prescribed_motion", "motion_kind": "translation", "steps": 100, "dt_s": 0.002,
        "L_H": 1.2, "R_coil_ohm": 0.4, "R_load_ohm": 0.6, "i0": 0.0,
        "q0": 0.0, "v_prescribed": 2.0, "q_min": -100.0, "q_max": 100.0,
        "v_max": 100.0, "k_flux_Wb_per_unit": 0.8, "lambda_pm_Wb": 0.0,
    })
    return p


class EddyCurrentTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.spec_path = ROOT / "Data/Reference/spf_em_eddy_current_spec.json"
        cls.evidence_path = ROOT / "Evidence/spf-em-eddy-current-1.json"
        cls.bench_path = ROOT / "Evidence/spf-em-eddy-current-benchmark-raw.json"
        cls.corpus_path = ROOT / "Evidence/spf-em-eddy-current-corpus.json"
        cls.spec = json.loads(cls.spec_path.read_text(encoding="utf-8"))
        cls.evidence = json.loads(cls.evidence_path.read_text(encoding="utf-8")) if cls.evidence_path.exists() else {}
        cls.live = run_eddy_current_suite()

    def test_predeclared_spec_scope_signs_numerical_scheme(self) -> None:
        s = self.spec
        self.assertEqual(s["gate"], "SPF-EM-EDDY-CURRENT-1")
        self.assertTrue(s["created_before_implementation"])
        self.assertEqual(s["change_log"], [])
        self.assertEqual(s["baseline_commit"], "8597e7d77ff0b0e78fe5b9c10336ce46f48292de")
        self.assertIn("d(lambda_total)/dt + R_total*i = 0", s["exact_equations"]["shorted_loop"])
        self.assertIn("exact_exponential_piecewise_constant_emf_midpoint", s["numerical_scheme"]["name"])
        self.assertIn("REFUSED_UNSUPPORTED_SPATIAL_MODEL", s["failure_taxonomy"])
        self.assertIn("REFUSED_INVALID_INDUCTANCE", s["refusal_codes"] if "refusal_codes" in s else s["failure_taxonomy"])
        self.assertEqual(len(s["acceptance_matrix"]), 18)
        self.assertEqual(s["seeded_corpus"]["seed"], 20261225)
        self.assertEqual(s["seeded_corpus"]["valid_boundary_count"], 40)
        self.assertEqual(s["seeded_corpus"]["typed_invalid_count"], 12)
        self.assertEqual(s["capability_matrix"]["spatial_eddy_current_general_plate_FEM"], "NOT_MODELED")
        self.assertEqual(hashlib.sha256(self.spec_path.read_bytes()).hexdigest(), self.live["spec_sha256"])

    def test_reference_api_exact_step_motion_refusals_state(self) -> None:
        # Exact R=0 linear limit and R=0 no heat.
        st0 = exact_constant_emf_step(2.0, 0.0, 1.0, 4.0, 0.5)
        self.assertAlmostEqual(st0["i_after_A"], 2.0, places=12)
        self.assertEqual(st0["Q_total_J"], 0.0)
        # Exact decay analytic with initial current energy release.
        p = _base_time()
        r = simulate_eddy_current(p)
        self.assertTrue(r["ok"])
        T = p["steps"] * p["dt_s"]
        self.assertAlmostEqual(r["final_current_A"], 2.0 * math.exp(-0.6 * T / 1.5), places=11)
        self.assertAlmostEqual(r["Q_coil_total_J"], 0.5 * 1.5 * 4.0 * (1.0 - math.exp(-2.0 * 0.6 * T / 1.5)), places=10)
        self.assertLessEqual(abs(r["energy_residual_J"]), 1e-10)
        # Prescribed translation braking: F=i*k, e=-k*v, actuator pays losses+Wmag.
        pm = _base_motion()
        rm = simulate_eddy_current(pm)
        self.assertTrue(rm["ok"])
        self.assertGreater(rm["external_mechanical_work_input_J"], 0.0)
        self.assertEqual(rm["W_source_total_J"], 0.0)
        self.assertLessEqual(abs(rm["energy_residual_J"]), 1e-10)
        self.assertAlmostEqual(rm["external_mechanical_work_input_J"],
                               rm["delta_Wmag_J"] + rm["Q_coil_total_J"] + rm["Q_load_total_J"], places=9)
        # Static field zero current and lossless R=0.
        ps = _base_time(); ps.update({"i0": 0.0, "lambda0_Wb": 2.0})
        rs = simulate_eddy_current(ps)
        self.assertTrue(rs["ok"])
        self.assertEqual(rs["Q_coil_total_J"], 0.0)
        self.assertEqual(rs["W_source_total_J"], 0.0)
        self.assertEqual(rs["idle_steps"], ps["steps"])
        p0 = _base_time(); p0.update({"R_coil_ohm": 0.0, "R_load_ohm": 0.0, "lambda_mode": "ramp", "lambda_rate_Wb_per_s": -2.0, "i0": 0.0})
        r0 = simulate_eddy_current(p0)
        self.assertTrue(r0["ok"])
        self.assertTrue(r0["lossless_R0"])
        self.assertEqual(r0["Q_coil_total_J"], 0.0)
        self.assertAlmostEqual(r0["W_source_total_J"], r0["delta_Wmag_J"], places=10)
        # Typed refusals.
        bad = _base_time(); bad["L_H"] = 1e-13
        self.assertEqual(simulate_eddy_current(bad)["status"], "REFUSED_INVALID_INDUCTANCE")
        bad = _base_time(); bad["R_coil_ohm"] = -0.1
        self.assertEqual(simulate_eddy_current(bad)["status"], "REFUSED_NEGATIVE_RESISTANCE")
        bad = _base_time(); bad["mode"] = "spatial"
        self.assertEqual(simulate_eddy_current(bad)["status"], "REFUSED_UNSUPPORTED_SPATIAL_MODEL")
        # State/thermal coupling once/load separate/replay/failure.
        sink = ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0)
        st = EddyCurrentState(sink, 1.2, 0.4, 0.3, initial_i=0.0, initial_q=0.0)
        pgen = _base_motion(); pgen.update({"steps": 1000, "R_coil_ohm": 0.4, "R_load_ohm": 0.6})
        r1 = st.run("r1", pgen)
        self.assertTrue(r1["ok"])
        self.assertEqual(r1["thermal_update_count"], 1)
        delta = r1["thermal_state_after"]["internal_energy_J"] - r1["thermal_state_before"]["internal_energy_J"]
        self.assertAlmostEqual(delta, r1["Q_coil_total_J"], places=8)
        self.assertGreater(r1["Q_load_total_J"], 0.0)
        self.assertEqual(st.revision, 2)
        snap = st.state_dict()
        self.assertTrue(st.run("r1", pgen)["idempotent_replay"])
        self.assertEqual(st.run("r1", {**pgen, "steps": 100})["status"], "REFUSED_REQUEST_ID_CONFLICT")
        self.assertEqual(st.run("r2", {**pgen, "steps": 5}, expected_revision=1)["status"], "REFUSED_STALE_REVISION")
        self.assertEqual(st.run("r3", {**pgen, "dt_s": 0.0})["status"], "REFUSED_NUMERIC_DOMAIN")
        self.assertEqual(st.state_dict(), snap)
        core_state = EddyCurrentState(CoreThermalSink("Copper", 0.2, 300.0, 280.0, 400.0), 1.2, 0.4, 0.3)
        rc = core_state.run("core", pgen)
        self.assertTrue(rc["ok"])
        self.assertTrue(rc["thermal_transfer_detail"]["thermal_api_energy_conserved"])
        self.assertGreater(rc["thermal_state_after"]["temperature_K"], 300.0)

    def test_live_suite_and_cpp_parity(self) -> None:
        live = self.live
        self.assertEqual(live["status"], "VERIFIED", [k for k, v in live["checks"].items() if not v])
        self.assertTrue(all(live["checks"].values()))
        self.assertTrue(all(x["passed"] for x in live["acceptance_matrix"]))
        p = live["parity"]
        self.assertEqual(p["status"], "PASS")
        self.assertEqual(p["case_count"], 52)
        self.assertEqual(p["valid_cases"], 40)
        self.assertEqual(p["refusal_cases"], 12)
        self.assertEqual(p["mismatch_count"], 0)
        self.assertEqual(p["refusal_matches"], 12)
        self.assertGreater(p["numeric_checks"], 8000)
        self.assertLessEqual(p["max_error_to_tolerance_ratio"], 1.0)
        self.assertTrue(p["python_repeat_semantic_exact"])
        self.assertTrue(p["cpp_driver_repeat_semantic_exact"])
        self.assertEqual(live["LUMPED_EDDY_CURRENT_REFERENCE"], "VERIFIED_SCOPED")
        self.assertEqual(live["LUMPED_EDDY_CURRENT_NATIVE_PARITY"], "VERIFIED_SCOPED")
        self.assertEqual(live["INDUCTION_HEATING_BRAKING"], "VERIFIED_LUMPED_SCOPE")
        self.assertEqual(live["SPATIAL_EDDY_CURRENT"], "NOT_MODELED")
        cm = live["capability_matrix"]
        self.assertEqual(cm["spatial_eddy_current_general_plate_FEM"], "NOT_MODELED")
        self.assertEqual(cm["temperature_dependent_R_electrothermal_feedback"], "NOT_MODELED")
        self.assertEqual(cm["free_coordinate_coasting_braking"], "DELEGATED_TO_EXISTING_VERIFIED_E2_SCOPED")
        self.assertNotIn("overall_eddy_physics_pass", cm)

    def test_evidence_acceptance_benchmark_native_and_preserved_statuses(self) -> None:
        e = self.evidence
        self.assertEqual(e["gate"], "SPF-EM-EDDY-CURRENT-1")
        self.assertEqual(e["status"], "VERIFIED")
        self.assertEqual(e["baseline_commit_expected"], "8597e7d77ff0b0e78fe5b9c10336ce46f48292de")
        anc = subprocess.run(["git", "-C", str(ROOT), "merge-base", "--is-ancestor",
                              "8597e7d77ff0b0e78fe5b9c10336ce46f48292de", "HEAD"],
                             stdin=subprocess.DEVNULL, capture_output=True, check=False)
        self.assertEqual(anc.returncode, 0)
        self.assertEqual(e["predeclared_spec"]["change_log"], [])
        self.assertEqual(len(e["acceptance_matrix"]), 18)
        self.assertTrue(all(x["passed"] for x in e["acceptance_matrix"]))
        self.assertTrue(all(e["checks"].values()))
        self.assertEqual(e["parity"]["mismatch_count"], 0)
        self.assertTrue(e["native_build"]["release_tests"]["passed"])
        self.assertTrue(e["native_build"]["debug_tests"]["passed"])
        self.assertGreaterEqual(e["native_build"]["release_tests"]["pass_count"], 35)
        self.assertEqual(e["native_build"]["debug_tests"]["pass_count"], e["native_build"]["release_tests"]["pass_count"])
        self.assertIn(e["sanitizer_attempts"]["asan"]["status"], ("PASS", "NOT_RUN"))
        self.assertIn(e["sanitizer_attempts"]["ubsan"]["status"], ("PASS", "NOT_RUN"))
        self.assertEqual(e["LUMPED_EDDY_CURRENT_REFERENCE"], "VERIFIED_SCOPED")
        self.assertEqual(e["LUMPED_EDDY_CURRENT_NATIVE_PARITY"], "VERIFIED_SCOPED")
        self.assertEqual(e["INDUCTION_HEATING_BRAKING"], "VERIFIED_LUMPED_SCOPE")
        self.assertEqual(e["SPATIAL_EDDY_CURRENT"], "NOT_MODELED")
        raw = json.loads(self.bench_path.read_text(encoding="utf-8"))
        self.assertEqual(raw["gate"], "SPF-EM-EDDY-CURRENT-1")
        self.assertEqual(raw["protocol"]["warmup"], 5)
        self.assertEqual(raw["protocol"]["repeats"], 30)
        self.assertEqual(raw["ue_speedup"], "NOT_MEASURED")
        for key in ("kernel_active_1_loops", "kernel_active_10_loops", "kernel_active_100_loops",
                    "kernel_idle_static_1_loops", "state_ledger_100_loops",
                    "thermal_sink_only_100_loops", "batch_native_driver_100_lines",
                    "batch_python_json_100_cases"):
            item = raw["measurements"][key]
            self.assertTrue(item["valid"])
            self.assertTrue(item["deterministic_repeat_exact"])
            self.assertEqual(len(item["raw_ms"]), 30)
            self.assertGreater(item["median_ms"], 0.0)
            self.assertGreater(item["p95_ms"], 0.0)
            self.assertGreater(item["p99_ms"], 0.0)
            self.assertIn("memory_metric_label", item)
            self.assertIn("time_metric_label", item)
            self.assertIn("mad_ms", item)
        self.assertGreater(raw["measurements"]["kernel_active_1_loops"]["peak_python_tracemalloc_bytes"], 0)
        corpus = json.loads(self.corpus_path.read_text(encoding="utf-8"))
        self.assertEqual(corpus["seed"], 20261225)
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

    def test_allowlisted_cli_mcp_suite_additive(self) -> None:
        res = run_allowlisted_test("em_eddy_current")
        self.assertEqual(res["status"], "OK")
        self.assertTrue(res["passed"], res)
        check = res["checks"][0]
        self.assertEqual(check["status"], "VERIFIED")
        self.assertEqual(check["LUMPED_EDDY_CURRENT_REFERENCE"], "VERIFIED_SCOPED")
        self.assertEqual(check["LUMPED_EDDY_CURRENT_NATIVE_PARITY"], "VERIFIED_SCOPED")
        self.assertEqual(check["SPATIAL_EDDY_CURRENT"], "NOT_MODELED")
        self.assertEqual(check["capability_matrix"]["spatial_eddy_current_general_plate_FEM"], "NOT_MODELED")
        self.assertFalse(check["preserved_statuses"]["automatic_actuator"])
        self.assertIn("em_eddy_current", (ROOT / "MCP/Server/server.py").read_text(encoding="utf-8"))
        self.assertIn("em_eddy_current", (ROOT / "CLI/spf.py").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
