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
from spf.electromechanical import (  # noqa: E402
    ElectromechanicalState,
    open_circuit_emf,
    simulate_electromechanical,
)
from spf.electromechanical_suite import run_electromechanical_suite  # noqa: E402
from spf.experiments import run_allowlisted_test  # noqa: E402


def _base():
    return {"steps": 20, "dt_s": 0.002, "t0_s": 0.0, "coord_kind": "rotation", "mechanics_mode": "free",
            "q0": 0.0, "v0": 0.0, "v_prescribed": 0.0, "mass_or_inertia": 0.05,
            "L0_H": 0.2, "L1_H": 0.0, "Lq_H_per_unit": 0.0, "lambda_pm_Wb": 0.5, "k_flux_Wb_per_unit": 0.0,
            "R_coil_ohm": 0.2, "R_load_ohm": 0.5, "v_applied_V": 0.0, "external_force_const": 0.0,
            "damping_coeff": 0.0, "q_min": -100.0, "q_max": 100.0, "v_max": 100.0, "i0": 0.0}


class ElectromechanicalTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.spec_path = ROOT / "Data/Reference/spf_em_electromechanical_coupling_spec.json"
        cls.evidence_path = ROOT / "Evidence/spf-em-electromechanical-coupling-1.json"
        cls.bench_path = ROOT / "Evidence/spf-em-electromechanical-benchmark-raw.json"
        cls.corpus_path = ROOT / "Evidence/spf-em-electromechanical-corpus.json"
        cls.spec = json.loads(cls.spec_path.read_text(encoding="utf-8"))
        cls.evidence = json.loads(cls.evidence_path.read_text(encoding="utf-8")) if cls.evidence_path.exists() else {}
        cls.live = run_electromechanical_suite()

    def test_predeclared_spec_scope_signs_numerical_scheme(self) -> None:
        s = self.spec
        self.assertEqual(s["gate"], "SPF-EM-ELECTROMECHANICAL-COUPLING-1")
        self.assertTrue(s["created_before_implementation"])
        self.assertEqual(s["change_log"], [])
        self.assertEqual(s["baseline_commit"], "b39f27c0c37795adabb5c777b17a610708d13a53")
        self.assertIn("0.5 i^2 L'(q) + i lambda_ext'(q)", s["sign_conventions"]["electromagnetic_generalized_force"])
        self.assertIn("W_source + W_external_mechanical_input = Delta Wmag + Delta K + Q_coil + Q_load", s["sign_conventions"]["power_equality"])
        self.assertIn("augmented_classical_rk4_explicit", s["numerical_scheme"]["name"])
        self.assertIn("REFUSED_OUT_OF_Q_BOUNDS", s["refusal_codes"])
        self.assertIn("REFUSED_DT_STABILITY_LIMIT", s["refusal_codes"])
        self.assertEqual(len(s["acceptance_matrix"]), 15)
        self.assertEqual(s["seeded_corpus"]["seed"], 20261224)
        self.assertEqual(s["seeded_corpus"]["valid_boundary_count"], 40)
        self.assertEqual(s["seeded_corpus"]["typed_invalid_count"], 12)
        self.assertEqual(hashlib.sha256(self.spec_path.read_bytes()).hexdigest(), self.evidence["predeclared_spec"]["sha256"])

    def test_reference_api_prescribed_free_open_refusals_state(self) -> None:
        # Open circuit signs.
        p = _base(); p.update({"mechanics_mode": "prescribed", "v_prescribed": 5.0, "L0_H": 0.2, "lambda_pm_Wb": 0.5})
        e0 = open_circuit_emf(p, 0.0)
        e03 = open_circuit_emf(p, 0.3)
        self.assertTrue(e0["ok"] and e03["ok"])
        self.assertAlmostEqual(e0["emf_V"], 0.0, places=12)
        self.assertAlmostEqual(e03["emf_V"], 0.5 * math.sin(1.5) * 5.0, places=9)
        self.assertAlmostEqual(e03["terminal_voltage_open_V"], -e03["emf_V"], places=12)
        # Prescribed loaded generator.
        p = _base(); p.update({"mechanics_mode": "prescribed", "steps": 200, "dt_s": 0.005,
                               "v_prescribed": 5.0, "mass_or_inertia": 0.1, "R_coil_ohm": 0.2,
                               "R_load_ohm": 1.0})
        gen = simulate_electromechanical(p)
        self.assertTrue(gen["ok"])
        self.assertGreater(gen["external_mechanical_work_input_J"], 0.0)
        self.assertLessEqual(abs(gen["energy_residual_J"]), 1e-4)
        self.assertLessEqual(abs(gen["momentum_balance_residual"]), 1e-8)
        self.assertFalse(gen["closed_isolated_system"])
        # Free coasting generator.
        p2 = _base(); p2.update({"steps": 200, "v0": 10.0, "dt_s": 0.002, "lambda_pm_Wb": 0.5,
                                 "R_coil_ohm": 0.2, "R_load_ohm": 1.0})
        coast = simulate_electromechanical(p2)
        self.assertTrue(coast["ok"])
        self.assertLess(coast["delta_K_J"], 0.0)
        self.assertEqual(coast["W_source_total_J"], 0.0)
        self.assertLessEqual(abs(coast["energy_residual_J"]), 1e-4)
        # Refusals.
        bad = _base(); bad["q0"] = 200.0
        r = simulate_electromechanical(bad)
        self.assertEqual(r["status"], "REFUSED_OUT_OF_Q_BOUNDS")
        self.assertNotIn("final_q", r)
        bad = _base(); bad["dt_s"] = 0.04; bad["v0"] = 2.0
        self.assertEqual(simulate_electromechanical(bad)["status"], "REFUSED_DT_STABILITY_LIMIT")
        # State/thermal coupling once/load separate/replay/failure.
        sink = ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0)
        st = ElectromechanicalState(sink, initial_i=0.0, initial_q=0.0, initial_v=0.0)
        r1 = st.run("r1", p)
        self.assertTrue(r1["ok"])
        self.assertEqual(r1["thermal_update_count"], 1)
        delta = r1["thermal_state_after"]["internal_energy_J"] - r1["thermal_state_before"]["internal_energy_J"]
        self.assertAlmostEqual(delta, r1["Q_coil_total_J"], places=8)
        self.assertGreater(r1["Q_load_total_J"], 0.0)
        self.assertEqual(st.revision, 2)
        snap = st.state_dict()
        self.assertTrue(st.run("r1", p)["idempotent_replay"])
        self.assertEqual(st.run("r1", {**p, "steps": 100})["status"], "REFUSED_REQUEST_ID_CONFLICT")
        self.assertEqual(st.run("r2", {**p, "steps": 5}, expected_revision=1)["status"], "REFUSED_STALE_REVISION")
        self.assertEqual(st.run("r3", {**p, "dt_s": 0.0})["status"], "REFUSED_NUMERIC_DOMAIN")
        self.assertEqual(st.state_dict(), snap)
        core_state = ElectromechanicalState(CoreThermalSink("Copper", 0.2, 300.0, 280.0, 400.0),
                                            initial_i=0.0, initial_q=0.0, initial_v=0.0)
        rc = core_state.run("core", p)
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
        self.assertEqual(live["REFERENCE_VERIFIED_SCOPED"], "VERIFIED")
        self.assertEqual(live["NATIVE_PARITY_VERIFIED_SCOPED"], "VERIFIED")
        cm = live["capability_matrix"]
        self.assertEqual(cm["arbitrary_machines_field_mesh_saturation"], "NOT_IMPLEMENTED")
        self.assertEqual(cm["finite_battery_storage"], "NOT_MODELED")
        self.assertEqual(cm["ngspice_comparator"], "NOT_RUN_NOT_INSTALLED")

    def test_evidence_acceptance_benchmark_native_and_preserved_statuses(self) -> None:
        e = self.evidence
        self.assertEqual(e["gate"], "SPF-EM-ELECTROMECHANICAL-COUPLING-1")
        self.assertEqual(e["status"], "VERIFIED")
        self.assertEqual(e["baseline_commit_expected"], "b39f27c0c37795adabb5c777b17a610708d13a53")
        anc = subprocess.run(["git", "-C", str(ROOT), "merge-base", "--is-ancestor",
                              "b39f27c0c37795adabb5c777b17a610708d13a53", "HEAD"],
                             stdin=subprocess.DEVNULL, capture_output=True, check=False)
        self.assertEqual(anc.returncode, 0)
        self.assertEqual(e["predeclared_spec"]["change_log"], [])
        self.assertEqual(len(e["acceptance_matrix"]), 15)
        self.assertTrue(all(x["passed"] for x in e["acceptance_matrix"]))
        self.assertTrue(all(e["checks"].values()))
        self.assertEqual(e["parity"]["mismatch_count"], 0)
        self.assertTrue(e["native_build"]["release_tests"]["passed"])
        self.assertTrue(e["native_build"]["debug_tests"]["passed"])
        self.assertGreaterEqual(e["native_build"]["release_tests"]["pass_count"], 27)
        self.assertEqual(e["native_build"]["debug_tests"]["pass_count"], e["native_build"]["release_tests"]["pass_count"])
        self.assertIn(e["sanitizer"]["status"], ("PASS", "NOT_RUN"))
        raw = json.loads(self.bench_path.read_text(encoding="utf-8"))
        self.assertEqual(raw["gate"], "SPF-EM-ELECTROMECHANICAL-COUPLING-1")
        self.assertEqual(raw["protocol"]["warmup"], 5)
        self.assertEqual(raw["protocol"]["repeats"], 30)
        self.assertEqual(raw["ue_speedup"], "NOT_MEASURED")
        for key in ("steps_20_dt_0.005", "steps_80_dt_0.005", "steps_320_dt_0.005",
                    "horizon_0.2_steps_10_dt_0.02", "horizon_0.2_steps_20_dt_0.01",
                    "horizon_0.2_steps_40_dt_0.005"):
            item = raw["measurements"][key]
            self.assertTrue(item["valid"])
            self.assertTrue(item["deterministic_repeat_exact"])
            self.assertEqual(len(item["raw_ms"]), 30)
            self.assertGreater(item["median_ms"], 0.0)
            self.assertGreater(item["p95_ms"], 0.0)
            self.assertGreater(item["peak_python_tracemalloc_bytes"], 0)
            self.assertLessEqual(item["max_energy_residual_J"], 1e-4)
        corpus = json.loads(self.corpus_path.read_text(encoding="utf-8"))
        self.assertEqual(corpus["seed"], 20261224)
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

    def test_allowlisted_cli_mcp_suite_additive(self) -> None:
        res = run_allowlisted_test("em_electromechanical_coupling")
        self.assertEqual(res["status"], "OK")
        self.assertTrue(res["passed"], res)
        check = res["checks"][0]
        self.assertEqual(check["status"], "VERIFIED")
        self.assertEqual(check["REFERENCE_VERIFIED_SCOPED"], "VERIFIED")
        self.assertEqual(check["NATIVE_PARITY_VERIFIED_SCOPED"], "VERIFIED")
        self.assertEqual(check["capability_matrix"]["finite_battery_storage"], "NOT_MODELED")
        self.assertFalse(check["preserved_statuses"]["automatic_actuator"])
        self.assertIn("em_electromechanical_coupling", (ROOT / "MCP/Server/server.py").read_text(encoding="utf-8"))
        self.assertIn("em_electromechanical_coupling", (ROOT / "CLI/spf.py").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
