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

from spf.circuits import ConstantHeatCapacitySink  # noqa: E402
from spf.magnetic_materials import (  # noqa: E402
    MU0, MagneticHysteresisState, hysteresis_model_scout, simulate_magnetic_material,
    temperature_capability,
)
from spf.magnetic_materials_suite import run_magnetic_materials_suite  # noqa: E402
from spf.experiments import run_allowlisted_test  # noqa: E402


def _common(model="linear", op="reversible_point"):
    return {"operation": op, "model": model, "N_demag": 1 / 3, "volume_m3": 2e-4,
            "temperature_K": 300.0, "valid_temperature_range_K": [280.0, 400.0], "explicit_fixture": True}


class MagneticMaterialsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.spec_path = ROOT / "Data/Reference/spf_em_magnetic_material_response_spec.json"
        cls.evidence_path = ROOT / "Evidence/spf-em-magnetic-material-response-1.json"
        cls.bench_path = ROOT / "Evidence/spf-em-magnetic-material-response-benchmark-raw.json"
        cls.corpus_path = ROOT / "Evidence/spf-em-magnetic-material-response-corpus.json"
        cls.spec = json.loads(cls.spec_path.read_text(encoding="utf-8"))
        cls.evidence = json.loads(cls.evidence_path.read_text(encoding="utf-8")) if cls.evidence_path.exists() else {}
        cls.live = run_magnetic_materials_suite()

    def test_predeclared_spec_and_scope(self) -> None:
        s = self.spec
        self.assertEqual(s["gate"], "SPF-EM-MAGNETIC-MATERIAL-RESPONSE-1")
        self.assertTrue(s["created_before_implementation"])
        self.assertEqual(s["change_log"], [])
        self.assertEqual(s["baseline_commit"], "e51d06d87810ad4a5a52370b79f4270be2f920e5")
        self.assertEqual(s["seeded_corpus"]["seed"], 20261227)
        self.assertEqual(s["seeded_corpus"]["valid_boundary_count"], 40)
        self.assertEqual(s["seeded_corpus"]["typed_invalid_count"], 12)
        self.assertEqual(len(s["acceptance_matrix"]), 16)
        self.assertEqual(s["scope"]["hysteresis_model"]["chosen"].split()[0], "Prandtl-Ishlinskii")
        self.assertEqual(s["capability_matrix"]["curie_temperature_free_energy_magnetocaloric"], "NOT_MODELED")
        self.assertEqual(s["capability_matrix"]["catalog_magnetic_parameters"], "UNKNOWN_REFUSED_EXPLICIT_FIXTURES_ONLY")
        self.assertEqual(hashlib.sha256(self.spec_path.read_bytes()).hexdigest(), self.live["spec_sha256"])

    def test_reference_reversible_and_hysteresis_api(self) -> None:
        # linear low-field with demag analytic
        p = {**_common("linear"), "chi": 20.0, "H_applied_A_per_m": 1e4}
        r = simulate_magnetic_material(p)
        self.assertTrue(r["ok"])
        Mexp = 20.0 * 1e4 / (1.0 + p["N_demag"] * 20.0)
        self.assertAlmostEqual(r["final_M_A_per_m"], Mexp, places=7)
        self.assertAlmostEqual(r["final_H_int_A_per_m"], 1e4 - p["N_demag"] * Mexp, places=7)
        self.assertAlmostEqual(r["final_B_T"], MU0 * (r["final_H_int_A_per_m"] + Mexp), places=12)
        self.assertAlmostEqual(r["W_source_total_J"], r["final_total_stored_energy_J"], places=10)
        self.assertEqual(r["Q_diss_total_J"], 0.0)
        # tanh saturating M not B, positive differential
        pt = {**_common("tanh"), "Ms_A_per_m": 1.2e6, "Hs_A_per_m": 5e4, "N_demag": 0.3, "H_applied_A_per_m": 1e6}
        rt = simulate_magnetic_material(pt)
        self.assertTrue(rt["ok"])
        self.assertGreater(rt["final_M_A_per_m"], 0.99 * 1.2e6)
        self.assertLessEqual(rt["final_M_A_per_m"], 1.2e6 + 1e-3)
        self.assertGreater(rt["final_B_T"], 0.1)
        self.assertGreater(rt["steps"][0]["dM_dHint"], 0.0)
        # hysteresis closed cycle state returns, Q=W=Hint dB positive
        hp = {**_common("play", "hysteresis_history"), "play_weights": [0.5, 1.0],
              "play_thresholds_A_per_m": [2e3, 5e3], "N_demag": 0.2,
              "H_applied_history_A_per_m": [0.0, 2e4, -2e4, 2e4]}
        rh = simulate_magnetic_material(hp)
        self.assertTrue(rh["ok"])
        self.assertGreater(rh["Q_diss_total_J"], 0.0)
        self.assertEqual(rh["compensation_J"], 0.0)
        self.assertAlmostEqual(rh["W_source_total_J"], rh["Q_diss_total_J"] + rh["final_total_stored_energy_J"], places=8)
        self.assertLessEqual(abs(rh["energy_residual_J"]), 1e-8)
        q_cycle = sum(s["Q_diss_J"] for s in rh["steps"][2:])
        w_cycle = sum(s["W_source_J"] for s in rh["steps"][2:])
        self.assertAlmostEqual(q_cycle, w_cycle, places=8)
        self.assertAlmostEqual(rh["steps"][1]["play_states_after_A_per_m"][0], rh["steps"][3]["play_states_after_A_per_m"][0], places=7)
        # zero-loss r=0 limit matches linear reversible
        p0 = {**hp, "play_weights": [5.0, 15.0], "play_thresholds_A_per_m": [0.0, 0.0], "N_demag": 0.3,
              "H_applied_history_A_per_m": [0.0, 1e4, -1e4, 1e4]}
        pl = {**_common("linear", "reversible_history"), "chi": 20.0, "N_demag": 0.3,
              "H_applied_history_A_per_m": [0.0, 1e4, -1e4, 1e4]}
        r0 = simulate_magnetic_material(p0); rl = simulate_magnetic_material(pl)
        self.assertTrue(r0["ok"] and rl["ok"])
        self.assertEqual(r0["Q_diss_total_J"], 0.0)
        self.assertAlmostEqual(r0["final_M_A_per_m"], rl["final_M_A_per_m"], places=5)
        # refusals
        self.assertEqual(simulate_magnetic_material({**p, "N_demag": 1.2})["status"], "REFUSED_N_INVALID")
        self.assertEqual(simulate_magnetic_material({**p, "operation": "catalog"})["status"], "REFUSED_CATALOG_MAGNETIC_PROPERTY_UNKNOWN")
        self.assertEqual(simulate_magnetic_material({**p, "operation": "cut"})["status"], "REFUSED_MAGNETIC_STATE_TRANSFER_ON_CUT_NOT_SUPPORTED")
        self.assertEqual(simulate_magnetic_material({**p, "temperature_K": 500.0})["status"], "REFUSED_TEMPERATURE_OUT_OF_RANGE")
        self.assertEqual(temperature_capability()["curie_behavior"], "NOT_MODELED")
        self.assertEqual(hysteresis_model_scout()["selected"], "PASSIVE_PLAY_STOP_ENSEMBLE")

    def test_state_thermal_replay_rollback_and_existing_sink(self) -> None:
        sink = ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0)
        st = MagneticHysteresisState(sink, 0.2, 2e-4, [0.5, 1.0], [2e3, 5e3], 300.0, [280.0, 400.0])
        hist = {"H_applied_history_A_per_m": [0.0, 2e4, -2e4, 2e4]}
        r1 = st.run("r1", hist)
        self.assertTrue(r1["ok"])
        self.assertGreater(r1["Q_diss_total_J"], 0.0)
        self.assertEqual(r1["thermal_update_count"], 1)
        delta = r1["thermal_state_after"]["internal_energy_J"] - r1["thermal_state_before"]["internal_energy_J"]
        self.assertAlmostEqual(delta, r1["Q_diss_total_J"], places=9)
        snap = st.state_dict()
        self.assertTrue(st.run("r1", hist)["idempotent_replay"])
        self.assertEqual(st.run("r1", {"H_applied_history_A_per_m": [0.0, 1e4]})["status"], "REFUSED_REQUEST_ID_CONFLICT")
        self.assertEqual(st.run("r2", hist, expected_revision=1)["status"], "REFUSED_STALE_REVISION")
        self.assertEqual(st.run("r3", {"H_applied_history_A_per_m": []})["status"], "REFUSED_INVALID_PROTOCOL")
        self.assertEqual(st.state_dict(), snap)

        class Fail:
            def state_dict(self): return {"kind": "FAIL", "internal_energy_J": 100.0}
            def apply_heat(self, h): return {"status": "REFUSED_TEST", "ok": False, "reason": "injected"}
        fs = MagneticHysteresisState(Fail(), 0.2, 2e-4, [0.5, 1.0], [2e3, 5e3], 300.0, [280.0, 400.0])
        before = fs.state_dict()
        failed = fs.run("x", hist)
        self.assertEqual(failed["status"], "REFUSED_THERMAL_SINK_FAILURE")
        self.assertEqual(fs.state_dict(), before)
        self.assertEqual(fs.revision, 1)
        # lossless r=0 makes no sink call
        st0 = MagneticHysteresisState(ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0), 0.0, 2e-4, [5.0], [0.0], 300.0, [280.0, 400.0])
        r0 = st0.run("loss", {"H_applied_history_A_per_m": [0.0, 1e4, -1e4]})
        self.assertTrue(r0["ok"])
        self.assertEqual(r0["Q_diss_total_J"], 0.0)
        self.assertEqual(r0["thermal_update_count"], 0)
        self.assertEqual(st0.thermal_sink.api_calls, 0)

    def test_live_suite_parity_and_capability(self) -> None:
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
        self.assertEqual(live["REVERSIBLE_MAGNETIC_MATERIAL_RESPONSE"], "VERIFIED_SCOPED")
        self.assertEqual(live["PASSIVE_PLAY_HYSTERESIS"], "VERIFIED_SCOPED")
        self.assertEqual(live["MAGNETIC_MATERIAL_NATIVE_PARITY"], "VERIFIED_SCOPED")
        cm = live["capability_matrix"]
        self.assertEqual(cm["jiles_alton_preisach_fitting"], "NOT_ADOPTED_SCOUTED_ONLY")
        self.assertEqual(cm["catalog_magnetic_parameters"], "UNKNOWN_REFUSED_EXPLICIT_FIXTURES_ONLY")
        self.assertEqual(cm["curie_temperature_free_energy_magnetocaloric"], "NOT_MODELED")

    def test_evidence_acceptance_benchmark_native_and_preserved_statuses(self) -> None:
        e = self.evidence
        self.assertEqual(e["gate"], "SPF-EM-MAGNETIC-MATERIAL-RESPONSE-1")
        self.assertEqual(e["status"], "VERIFIED")
        self.assertEqual(e["baseline_commit_expected"], "e51d06d87810ad4a5a52370b79f4270be2f920e5")
        anc = subprocess.run(["git", "-C", str(ROOT), "merge-base", "--is-ancestor",
                              "e51d06d87810ad4a5a52370b79f4270be2f920e5", "HEAD"],
                             stdin=subprocess.DEVNULL, capture_output=True, check=False)
        self.assertEqual(anc.returncode, 0)
        self.assertEqual(e["predeclared_spec"]["change_log"], [])
        self.assertEqual(len(e["acceptance_matrix"]), 16)
        self.assertTrue(all(x["passed"] for x in e["acceptance_matrix"]))
        self.assertTrue(all(e["checks"].values()))
        self.assertEqual(e["parity"]["mismatch_count"], 0)
        self.assertTrue(e["native_build"]["release_tests"]["passed"])
        self.assertTrue(e["native_build"]["debug_tests"]["passed"])
        self.assertGreaterEqual(e["native_build"]["release_tests"]["pass_count"], 25)
        self.assertEqual(e["native_build"]["debug_tests"]["pass_count"], e["native_build"]["release_tests"]["pass_count"])
        self.assertIn(e["sanitizer_attempts"]["asan"]["status"], ("PASS", "NOT_RUN"))
        self.assertIn(e["sanitizer_attempts"]["ubsan"]["status"], ("PASS", "NOT_RUN"))
        self.assertEqual(e["REVERSIBLE_MAGNETIC_MATERIAL_RESPONSE"], "VERIFIED_SCOPED")
        self.assertEqual(e["PASSIVE_PLAY_HYSTERESIS"], "VERIFIED_SCOPED")
        self.assertEqual(e["MAGNETIC_MATERIAL_NATIVE_PARITY"], "VERIFIED_SCOPED")
        raw = json.loads(self.bench_path.read_text(encoding="utf-8"))
        self.assertEqual(raw["gate"], "SPF-EM-MAGNETIC-MATERIAL-RESPONSE-1")
        self.assertEqual(raw["protocol"]["warmup"], 5)
        self.assertEqual(raw["protocol"]["repeats"], 30)
        self.assertEqual(raw["ue_speedup"], "NOT_MEASURED")
        self.assertIn("rev_linear_point_1", raw["native_in_process"]["cases"])
        self.assertIn("hysteresis_play_history_100", raw["native_in_process"]["cases"])
        self.assertIn("python_hysteresis_states_100", raw["python_stage"]["cases"])
        self.assertIn("driver_subprocess_100_lines", raw["driver_startup_json"]["cases"])
        for section in ("native_in_process", "python_stage", "driver_startup_json"):
            for item in raw[section]["cases"].values():
                self.assertTrue(item["valid"])
                self.assertTrue(item["deterministic_repeat_exact"])
                self.assertEqual(len(item["raw_ms"]), 30)
                self.assertGreater(item["median_ms"], 0.0)
                self.assertGreater(item["p95_ms"], 0.0)
                self.assertIn("memory_metric_label", item)
        corpus = json.loads(self.corpus_path.read_text(encoding="utf-8"))
        self.assertEqual(corpus["seed"], 20261227)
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
        res = run_allowlisted_test("em_magnetic_material_response")
        self.assertEqual(res["status"], "OK")
        self.assertTrue(res["passed"], res)
        check = res["checks"][0]
        self.assertEqual(check["status"], "VERIFIED")
        self.assertEqual(check["REVERSIBLE_MAGNETIC_MATERIAL_RESPONSE"], "VERIFIED_SCOPED")
        self.assertEqual(check["PASSIVE_PLAY_HYSTERESIS"], "VERIFIED_SCOPED")
        self.assertEqual(check["MAGNETIC_MATERIAL_NATIVE_PARITY"], "VERIFIED_SCOPED")
        self.assertFalse(check["preserved_statuses"]["automatic_actuator"])
        self.assertIn("em_magnetic_material_response", (ROOT / "MCP/Server/server.py").read_text(encoding="utf-8"))
        self.assertIn("em_magnetic_material_response", (ROOT / "CLI/spf.py").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
