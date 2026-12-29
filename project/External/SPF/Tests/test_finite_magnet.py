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

from spf.finite_magnet import MU0, evaluate_finite_magnet, finite_magnet_pair  # noqa: E402
from spf.finite_magnet_suite import run_finite_magnet_suite  # noqa: E402
from spf.experiments import run_allowlisted_test  # noqa: E402


class FiniteMagnetTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.spec_path = ROOT / "Data/Reference/spf_em_finite_magnet_spec.json"
        cls.evidence_path = ROOT / "Evidence/spf-em-finite-magnet-reference-1.json"
        cls.bench_path = ROOT / "Evidence/spf-em-finite-magnet-benchmark-raw.json"
        cls.corpus_path = ROOT / "Evidence/spf-em-finite-magnet-corpus.json"
        cls.spec = json.loads(cls.spec_path.read_text(encoding="utf-8"))
        cls.evidence = json.loads(cls.evidence_path.read_text(encoding="utf-8")) if cls.evidence_path.exists() else {}
        cls.live = run_finite_magnet_suite()

    def test_predeclared_spec_and_scope(self) -> None:
        s = self.spec
        self.assertEqual(s["gate"], "SPF-EM-FINITE-MAGNET-REFERENCE-1")
        self.assertTrue(s["created_before_implementation"])
        self.assertEqual(s["change_log"], [])
        self.assertEqual(s["baseline_commit"], "9af19b1e802083ba92636e1d8e638e4f7e092891")
        self.assertEqual(s["seeded_corpus"]["seed"], 20261226)
        self.assertEqual(s["seeded_corpus"]["valid_boundary_count"], 40)
        self.assertEqual(s["seeded_corpus"]["typed_invalid_count"], 12)
        self.assertEqual(len(s["acceptance_matrix"]), 16)
        self.assertIn("cylinder", s["scope"]["geometries"])
        self.assertIn("cuboid", s["scope"]["geometries"])
        self.assertIn("induced", s["scope"]["explicitly_unsupported"][0].lower())
        self.assertEqual(s["capability_matrix"]["induced_material_response_demagnetization_hysteresis"], "SEPARATE_GATE_B")
        self.assertEqual(hashlib.sha256(self.spec_path.read_bytes()).hexdigest(), self.live["spec_sha256"])

    def test_reference_field_and_pair_api(self) -> None:
        cb = {"shape": "cylinder", "R_m": 2.0, "L_m": 3.0, "M_A_per_m": 8e5, "center_m": [0, 0, 0]}
        r = evaluate_finite_magnet({"operation": "field", "body": cb, "point_m": [0, 0, 3.2]})
        self.assertTrue(r["ok"])
        ex = 8e5 / 2 * ((3.2 + 1.5) / math.sqrt((3.2 + 1.5) ** 2 + 4) - (3.2 - 1.5) / math.sqrt((3.2 - 1.5) ** 2 + 4))
        self.assertAlmostEqual(r["H_A_per_m"][2], ex, delta=1e-2)
        self.assertAlmostEqual(r["B_T"][2], MU0 * r["H_A_per_m"][2], delta=1e-12)
        # interior away boundary B = mu0(H+M)
        ri = evaluate_finite_magnet({"operation": "field", "body": cb, "point_m": [0, 0, 0.2]})
        self.assertTrue(ri["ok"] and ri["regions"][0] == "interior")
        self.assertAlmostEqual(ri["B_T"][2], MU0 * (ri["H_A_per_m"][2] + 8e5), delta=1e-9)
        # near boundary and surface refused atomically
        for pt in ([0, 0, 1.5], [2.01, 0, 0], [0, 0, 1.44]):
            bad = evaluate_finite_magnet({"operation": "field", "body": cb, "point_m": pt})
            if pt == [0, 0, 1.44]:
                # clearance 0.06 > band 0.04 -> accepted interior
                self.assertTrue(bad["ok"])
            else:
                self.assertEqual(bad["status"], "REFUSED_NEAR_BOUNDARY")
                self.assertNotIn("H_A_per_m", bad)
        # pair interaction off-axis: energy/force/torque, action reaction, torque balance
        a = {"shape": "cuboid", "Lx_m": 1.0, "Ly_m": 0.8, "Lz_m": 1.2, "M_A_per_m": 8e5, "center_m": [0, 0, 0]}
        b = {"shape": "cuboid", "Lx_m": 0.7, "Ly_m": 0.9, "Lz_m": 1.0, "M_A_per_m": 5e5,
             "center_m": [2.0, 0.5, 0.2], "rotation": [[1, 0, 0], [0, 0.8, -0.6], [0, 0.6, 0.8]]}
        pr = finite_magnet_pair(a, b)
        self.assertTrue(pr["ok"])
        self.assertGreater(pr["interaction_energy_J"], 0.0)
        self.assertTrue(any(abs(x) > 1.0 for x in pr["force_on_a_N"]))
        self.assertTrue(any(abs(x) > 1.0 for x in pr["torque_on_a_Nm"]))
        for i in range(3):
            self.assertAlmostEqual(pr["force_on_a_N"][i], -pr["force_on_b_N"][i], places=8)
        for x in pr["total_torque_about_origin_Nm"]:
            self.assertLessEqual(abs(x), 1e-4)
        # refusals: overlap, cut/state transfer, invalid geometry/rotation
        self.assertEqual(finite_magnet_pair(a, {**b, "center_m": [0.2, 0, 0]})["status"], "REFUSED_NEAR_CONTACT_OR_OVERLAP")
        self.assertEqual(evaluate_finite_magnet({"operation": "cut", "body": a, "point_m": [2, 2, 2]})["status"],
                         "REFUSED_CUT_OR_STATE_TRANSFER_UNSUPPORTED")
        self.assertEqual(evaluate_finite_magnet({"operation": "field", "body": {**a, "Lx_m": -1.0}, "point_m": [2, 2, 2]})["status"],
                         "REFUSED_INVALID_DIMENSION")
        self.assertEqual(evaluate_finite_magnet({"operation": "field", "body": {**a, "rotation": [[2, 0, 0], [0, 1, 0], [0, 0, 1]]},
                                                 "point_m": [2, 2, 2]})["status"], "REFUSED_INVALID_ROTATION")
        self.assertEqual(evaluate_finite_magnet({"operation": "field", "body": {**a, "shape": "sphere", "R_m": 1.0},
                                                 "point_m": [2, 2, 2]})["status"], "REFUSED_UNSUPPORTED_SHAPE")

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
        self.assertGreater(p["numeric_checks"], 500)
        self.assertLessEqual(p["max_error_to_tolerance_ratio"], 1.0)
        self.assertTrue(p["python_repeat_semantic_exact"])
        self.assertTrue(p["cpp_driver_repeat_semantic_exact"])
        self.assertEqual(live["FINITE_MAGNET_FIELD_REFERENCE"], "VERIFIED_SCOPED")
        self.assertEqual(live["FINITE_MAGNET_FIELD_NATIVE_PARITY"], "VERIFIED_SCOPED")
        self.assertEqual(live["FINITE_MAGNET_PAIR_FORCE_TORQUE_ENERGY"], "VERIFIED_SCOPED")
        self.assertEqual(live["INDUCED_RESPONSE"], "NOT_MODELED_SEPARATE_GATE_B")
        cm = live["capability_matrix"]
        self.assertEqual(cm["induced_material_response_demagnetization_hysteresis"], "SEPARATE_GATE_B")
        self.assertEqual(cm["magnet_cutting_state_transfer"], "REFUSED_UNSUPPORTED")
        self.assertEqual(cm["far_field_switch_conservative_error_bound"], "NOT_PROVEN_NOT_IMPLEMENTED")

    def test_evidence_acceptance_benchmark_native_and_preserved_statuses(self) -> None:
        e = self.evidence
        self.assertEqual(e["gate"], "SPF-EM-FINITE-MAGNET-REFERENCE-1")
        self.assertEqual(e["status"], "VERIFIED")
        self.assertEqual(e["baseline_commit_expected"], "9af19b1e802083ba92636e1d8e638e4f7e092891")
        anc = subprocess.run(["git", "-C", str(ROOT), "merge-base", "--is-ancestor",
                              "9af19b1e802083ba92636e1d8e638e4f7e092891", "HEAD"],
                             stdin=subprocess.DEVNULL, capture_output=True, check=False)
        self.assertEqual(anc.returncode, 0)
        self.assertEqual(e["predeclared_spec"]["change_log"], [])
        self.assertEqual(len(e["acceptance_matrix"]), 16)
        self.assertTrue(all(x["passed"] for x in e["acceptance_matrix"]))
        self.assertTrue(all(e["checks"].values()))
        self.assertEqual(e["parity"]["mismatch_count"], 0)
        self.assertTrue(e["native_build"]["release_tests"]["passed"])
        self.assertTrue(e["native_build"]["debug_tests"]["passed"])
        self.assertGreaterEqual(e["native_build"]["release_tests"]["pass_count"], 30)
        self.assertEqual(e["native_build"]["debug_tests"]["pass_count"], e["native_build"]["release_tests"]["pass_count"])
        self.assertIn(e["sanitizer_attempts"]["asan"]["status"], ("PASS", "NOT_RUN"))
        self.assertIn(e["sanitizer_attempts"]["ubsan"]["status"], ("PASS", "NOT_RUN"))
        self.assertEqual(e["FINITE_MAGNET_FIELD_REFERENCE"], "VERIFIED_SCOPED")
        self.assertEqual(e["FINITE_MAGNET_FIELD_NATIVE_PARITY"], "VERIFIED_SCOPED")
        self.assertEqual(e["FINITE_MAGNET_PAIR_FORCE_TORQUE_ENERGY"], "VERIFIED_SCOPED")
        self.assertEqual(e["INDUCED_RESPONSE"], "NOT_MODELED_SEPARATE_GATE_B")
        raw = json.loads(self.bench_path.read_text(encoding="utf-8"))
        self.assertEqual(raw["gate"], "SPF-EM-FINITE-MAGNET-REFERENCE-1")
        self.assertEqual(raw["protocol"]["warmup"], 5)
        self.assertEqual(raw["protocol"]["repeats"], 30)
        self.assertEqual(raw["ue_speedup"], "NOT_MEASURED")
        self.assertIn("field_cylinder_1", raw["native_in_process"]["cases"])
        self.assertIn("pair_cuboid_cuboid_100", raw["native_in_process"]["cases"])
        self.assertIn("python_pair_cuboid_cuboid_1", raw["python_stage"]["cases"])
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
        self.assertEqual(corpus["seed"], 20261226)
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
        res = run_allowlisted_test("em_finite_magnet_reference")
        self.assertEqual(res["status"], "OK")
        self.assertTrue(res["passed"], res)
        check = res["checks"][0]
        self.assertEqual(check["status"], "VERIFIED")
        self.assertEqual(check["FINITE_MAGNET_FIELD_REFERENCE"], "VERIFIED_SCOPED")
        self.assertEqual(check["FINITE_MAGNET_FIELD_NATIVE_PARITY"], "VERIFIED_SCOPED")
        self.assertEqual(check["FINITE_MAGNET_PAIR_FORCE_TORQUE_ENERGY"], "VERIFIED_SCOPED")
        self.assertEqual(check["INDUCED_RESPONSE"], "NOT_MODELED_SEPARATE_GATE_B")
        self.assertFalse(check["preserved_statuses"]["automatic_actuator"])
        self.assertIn("em_finite_magnet_reference", (ROOT / "MCP/Server/server.py").read_text(encoding="utf-8"))
        self.assertIn("em_finite_magnet_reference", (ROOT / "CLI/spf.py").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
