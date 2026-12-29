from __future__ import annotations

import copy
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
from spf.experiments import run_allowlisted_test  # noqa: E402
from spf.induction import (  # noqa: E402
    InductionState,
    open_circuit_from_flux_rate,
    rotating_loop_open_circuit,
    simulate_induction,
    sliding_contour_open_circuit,
    symmetric_eigenvalues,
    validate_inductance_matrix,
)
from spf.induction_suite import run_induction_suite  # noqa: E402


class InductionTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.spec_path = ROOT / "Data/Reference/spf_em_induction_reference_spec.json"
        cls.evidence_path = ROOT / "Evidence/spf-em-induction-reference-1.json"
        cls.bench_path = ROOT / "Evidence/spf-em-induction-benchmark-raw.json"
        cls.corpus_path = ROOT / "Evidence/spf-em-induction-corpus.json"
        cls.spec = json.loads(cls.spec_path.read_text(encoding="utf-8"))
        cls.evidence = json.loads(cls.evidence_path.read_text(encoding="utf-8")) if cls.evidence_path.exists() else {}
        cls.live = run_induction_suite()

    def test_predeclared_spec_units_signs_numerical_scheme(self) -> None:
        s = self.spec
        self.assertEqual(s["gate"], "SPF-EM-INDUCTION-REFERENCE-1")
        self.assertTrue(s["created_before_implementation"])
        self.assertEqual(s["change_log"], [])
        self.assertEqual(s["baseline_commit"], "234866e5a31e3f5b23f6aa35545c8ec2d7501ad4")
        self.assertIn("lambda_i = sum_j L_ij(t) i_j + lambda_ext_i(t)", s["sign_conventions"]["flux_relation"])
        self.assertIn("v_i = R_i i_i + d(lambda_i)/dt", s["sign_conventions"]["terminal_equation"])
        self.assertIn("e_ind_i = -d(lambda_ext_i)/dt", s["sign_conventions"]["induced_emf"])
        self.assertIn("compensation_J=0", s["sign_conventions"]["discrete_energy_identity"])
        self.assertIn("implicit_flux_trapezoidal_second_order", s["numerical_scheme"]["name"])
        self.assertIn("REFUSED_INDEFINITE_INDUCTANCE", s["refusal_codes"])
        self.assertEqual(len(s["acceptance_matrix"]), 15)
        self.assertEqual(s["seeded_corpus"]["seed"], 20261223)
        self.assertEqual(s["seeded_corpus"]["valid_boundary_count"], 40)
        self.assertEqual(s["seeded_corpus"]["typed_invalid_count"], 12)
        self.assertEqual(hashlib.sha256(self.spec_path.read_bytes()).hexdigest(), self.evidence["predeclared_spec"]["sha256"])

    def test_reference_api_analytic_and_matrix_guards(self) -> None:
        # Faraday-Lenz / open circuit sign.
        self.assertEqual(open_circuit_from_flux_rate(0.0)["emf_V"], 0.0)
        self.assertEqual(open_circuit_from_flux_rate(2.0)["emf_V"], -2.0)
        self.assertEqual(open_circuit_from_flux_rate(-3.0)["terminal_voltage_open_V"], -3.0)
        rot = rotating_loop_open_circuit(0.5, 1.2, 10, math.pi / 2.0, 2.0)
        self.assertTrue(rot["ok"])
        self.assertAlmostEqual(rot["emf_V"], 12.0, places=9)
        self.assertNotEqual(rotating_loop_open_circuit(0.5, -1.2, 10, math.pi / 2.0, 2.0)["emf_V"], rot["emf_V"])
        slide = sliding_contour_open_circuit(0.8, 0.5, 3.0)
        self.assertAlmostEqual(slide["emf_V"], -1.2, places=12)
        # RL step/decay and energy.
        step = simulate_induction({"L0": [[1.0]], "R_diag": [1.0], "i0": [0.0], "v_const": [10.0],
                                  "steps": 100, "dt_s": 0.01})
        self.assertTrue(step["ok"])
        self.assertAlmostEqual(step["final_current_A"][0], 10.0 * (1.0 - math.exp(-1.0)), delta=1e-4)
        self.assertLessEqual(abs(step["energy_residual_J"]), 1e-9)
        decay = simulate_induction({"L0": [[2.0]], "R_diag": [1.0], "i0": [1.0], "steps": 100, "dt_s": 0.01})
        self.assertTrue(decay["ok"])
        self.assertAlmostEqual(decay["final_current_A"][0], math.exp(-0.5), delta=1e-5)
        self.assertAlmostEqual(decay["delta_Wmag_J"] + decay["Q_Joule_total_J"], 0.0, places=9)
        lossless = simulate_induction({"L0": [[2.0]], "R_diag": [0.0], "i0": [1.0], "v_const": [4.0],
                                       "steps": 50, "dt_s": 0.02})
        self.assertTrue(lossless["ok"] and lossless["lossless_R0_confirmed"])
        self.assertAlmostEqual(lossless["Q_Joule_total_J"], 0.0, places=15)
        self.assertAlmostEqual(lossless["final_current_A"][0], 3.0, places=9)
        # Coupled eigen full check and refusals.
        eigs = symmetric_eigenvalues([[2.0, 0.5], [0.5, 1.0]])
        self.assertAlmostEqual(eigs[0], 2.207106781, places=6)
        self.assertEqual(validate_inductance_matrix([[1.0, 2.0], [2.0, 1.0]])["status"], "REFUSED_INDEFINITE_INDUCTANCE")
        self.assertEqual(validate_inductance_matrix([[1.0, 0.5], [0.4, 1.0]])["status"], "REFUSED_NONSYMMETRIC_INDUCTANCE")
        self.assertEqual(validate_inductance_matrix([[1.0, 1.0], [1.0, 1.0]])["status"], "REFUSED_SINGULAR_INDUCTANCE")
        self.assertEqual(validate_inductance_matrix([[1.0, 0.9, 0.9], [0.9, 1.0, -0.9], [0.9, -0.9, 1.0]])["status"], "REFUSED_INDEFINITE_INDUCTANCE")
        # Variable L lossless.
        var = simulate_induction({"L0": [[2.0]], "dLdt": [[1.0]], "R_diag": [0.0], "i0": [1.0],
                                  "steps": 100, "dt_s": 0.01})
        self.assertTrue(var["ok"])
        self.assertAlmostEqual(var["final_current_A"][0], 2.0 / 3.0, places=8)
        self.assertAlmostEqual(var["delta_Wmag_J"], -1.0 / 3.0, places=8)
        self.assertAlmostEqual(var["W_mech_out_by_field_total_J"], 1.0 / 3.0, places=8)
        # State + thermal sink + replay/conflict/stale/atomic.
        sink = ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0)
        state = InductionState([[2.0]], [1.0], [5.0], sink)
        r1 = state.run("r1", {"steps": 100, "dt_s": 0.02})
        self.assertTrue(r1["ok"])
        self.assertEqual(r1["thermal_update_count"], 1)
        self.assertAlmostEqual(r1["thermal_state_after"]["temperature_K"] - 300.0,
                               r1["Q_Joule_total_J"] / 10.0, places=9)
        snap = state.state_dict()
        replay = state.run("r1", {"steps": 100, "dt_s": 0.02})
        self.assertTrue(replay["idempotent_replay"])
        self.assertEqual(state.revision, 2)
        self.assertEqual(state.thermal_sink.api_calls, 1)
        self.assertEqual(state.run("r1", {"steps": 100, "dt_s": 0.01})["status"], "REFUSED_REQUEST_ID_CONFLICT")
        self.assertEqual(state.run("r2", {"steps": 1, "dt_s": 0.01}, expected_revision=1)["status"], "REFUSED_STALE_REVISION")
        self.assertEqual(state.run("r3", {"steps": 1, "dt_s": 0.0})["status"], "REFUSED_NUMERIC_DOMAIN")
        self.assertEqual(state.state_dict(), snap)
        core_state = InductionState([[2.0]], [1.0], [5.0], CoreThermalSink("Copper", 0.2, 300.0, 280.0, 400.0))
        rc = core_state.run("core", {"steps": 50, "dt_s": 0.02})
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
        self.assertGreater(p["numeric_checks"], 2000)
        self.assertLessEqual(p["max_error_to_tolerance_ratio"], 1.0)
        self.assertTrue(p["python_repeat_semantic_exact"])
        self.assertTrue(p["cpp_driver_repeat_semantic_exact"])
        self.assertEqual(live["REFERENCE_VERIFIED_SCOPED"], "VERIFIED")
        self.assertEqual(live["NATIVE_PARITY_VERIFIED_SCOPED"], "VERIFIED")
        cm = live["capability_matrix"]
        self.assertEqual(cm["spatial_maxwell_eddy_hysteresis"], "NOT_IMPLEMENTED")
        self.assertEqual(cm["free_mechanical_dynamics"], "DEFERRED_TO_E2")
        self.assertEqual(cm["ngspice_comparator"], "NOT_RUN_NOT_INSTALLED")

    def test_evidence_acceptance_benchmark_and_preserved_statuses(self) -> None:
        e = self.evidence
        self.assertEqual(e["gate"], "SPF-EM-INDUCTION-REFERENCE-1")
        self.assertEqual(e["status"], "VERIFIED")
        self.assertEqual(e["baseline_commit_expected"], "234866e5a31e3f5b23f6aa35545c8ec2d7501ad4")
        anc = subprocess.run(["git", "-C", str(ROOT), "merge-base", "--is-ancestor",
                              "234866e5a31e3f5b23f6aa35545c8ec2d7501ad4", "HEAD"],
                             stdin=subprocess.DEVNULL, capture_output=True, check=False)
        self.assertEqual(anc.returncode, 0)
        self.assertEqual(e["predeclared_spec"]["change_log"], [])
        self.assertEqual(len(e["acceptance_matrix"]), 15)
        self.assertTrue(all(x["passed"] for x in e["acceptance_matrix"]))
        self.assertTrue(all(e["checks"].values()))
        self.assertEqual(e["parity"]["mismatch_count"], 0)
        self.assertTrue(e["native_build"]["release_tests"]["passed"])
        self.assertTrue(e["native_build"]["debug_tests"]["passed"])
        self.assertGreaterEqual(e["native_build"]["release_tests"]["pass_count"], 24)
        self.assertEqual(e["native_build"]["debug_tests"]["pass_count"], e["native_build"]["release_tests"]["pass_count"])
        self.assertIn(e["sanitizer"]["status"], ("PASS", "NOT_RUN"))
        raw = json.loads(self.bench_path.read_text(encoding="utf-8"))
        self.assertEqual(raw["gate"], "SPF-EM-INDUCTION-REFERENCE-1")
        self.assertEqual(raw["protocol"]["warmup"], 5)
        self.assertEqual(raw["protocol"]["repeats"], 30)
        self.assertEqual(raw["ue_speedup"], "NOT_MEASURED")
        for key in ("coils_1_steps_20_dt_0.01", "coils_2_steps_20_dt_0.01", "coils_4_steps_20_dt_0.01",
                    "coils_8_steps_20_dt_0.01", "coils_2_horizon_0.2_steps_10_dt_0.02",
                    "coils_2_horizon_0.2_steps_20_dt_0.01", "coils_2_horizon_0.2_steps_40_dt_0.005"):
            item = raw["measurements"][key]
            self.assertTrue(item["valid"])
            self.assertTrue(item["deterministic_repeat_exact"])
            self.assertEqual(len(item["raw_ms"]), 30)
            self.assertGreater(item["median_ms"], 0.0)
            self.assertGreater(item["p95_ms"], 0.0)
            self.assertGreater(item["peak_python_tracemalloc_bytes"], 0)
            self.assertLessEqual(item["max_energy_residual_J"], 1e-9)
        corpus = json.loads(self.corpus_path.read_text(encoding="utf-8"))
        self.assertEqual(corpus["seed"], 20261223)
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
        res = run_allowlisted_test("em_induction_reference")
        self.assertEqual(res["status"], "OK")
        self.assertTrue(res["passed"], res)
        check = res["checks"][0]
        self.assertEqual(check["status"], "VERIFIED")
        self.assertEqual(check["REFERENCE_VERIFIED_SCOPED"], "VERIFIED")
        self.assertEqual(check["NATIVE_PARITY_VERIFIED_SCOPED"], "VERIFIED")
        self.assertEqual(check["capability_matrix"]["free_mechanical_dynamics"], "DEFERRED_TO_E2")
        self.assertFalse(check["preserved_statuses"]["automatic_actuator"])
        self.assertIn("em_induction_reference", (ROOT / "MCP/Server/server.py").read_text(encoding="utf-8"))
        self.assertIn("em_induction_reference", (ROOT / "CLI/spf.py").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
