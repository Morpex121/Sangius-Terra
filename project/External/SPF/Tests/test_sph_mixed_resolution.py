from __future__ import annotations

import json
import math
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from spf.experiments import run_allowlisted_test  # noqa: E402
from spf.sph_mixed_resolution import (  # noqa: E402
    ALL_MODELS,
    C1,
    C2,
    R0,
    R1,
    SPEC_PATH,
    power_residual_model,
    run_mixed_resolution_suite,
)
from spf.sph_pressure_energy import Particle, SphSystem  # noqa: E402


class SphMixedResolutionTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.spec = json.loads(SPEC_PATH.read_text(encoding="utf-8"))
        cls.result = run_mixed_resolution_suite()

    def test_predeclared_spec_contract_and_preserved_original_corpus(self) -> None:
        self.assertEqual(self.spec["gate"], "SPF-SPH-MIXED-RESOLUTION-1")
        self.assertEqual(self.spec["production_sph_stepping"], "OFF")
        self.assertIn("PRE-DECLARED", self.spec["note"])
        models = self.spec["models"]
        self.assertEqual(set(models), {R0, R1, C1, C2})
        self.assertEqual(models[R0]["role"], "control")
        self.assertEqual(models[R1]["role"], "control")
        self.assertEqual(models[C1]["role"], "candidate_1")
        self.assertEqual(models[C2]["role"], "candidate_2")
        # No more than two additional candidates beyond controls.
        self.assertEqual(sum(1 for m in models.values() if m["role"].startswith("candidate")), 2)
        for model in models.values():
            for key in ("density", "energy_definition", "support_definition", "h_dependence"):
                self.assertTrue(model.get(key), key)
        self.assertIn("force_derivation", models[C1])
        self.assertIn("refusal", models[C2])
        self.assertIn("not a conservation proof", models[C1]["justification"])
        for case in ("A_uniform_periodic_bulk", "B_mixed_interface", "C_translation_rotation_ordering_invariance",
                     "D_stationary_mixed_patch_spurious_accel", "E_energy_and_fd", "F_split_merge_transition",
                     "G_gravity_penalty_wall_reduced", "H_cfl_high_velocity_acceleration_dense_work_exhaustion"):
            self.assertIn(case, self.spec["benchmark_cases"])
        # Preserve original A-J corpus and tolerances untouched.
        corpus = json.loads((ROOT / "Data/Reference/sph_pressure_energy_cases.json").read_text(encoding="utf-8"))
        self.assertEqual(corpus["gate"], "SPF-SPH-PRESSURE-ENERGY-REFERENCE-1")
        self.assertEqual(len(corpus["cases"]), 10)
        self.assertEqual([c["id"][0] for c in corpus["cases"]], list("ABCDEFGHIJ"))

    def test_baseline_a_to_j_reproduced_without_tolerance_change_and_actual_order(self) -> None:
        b = self.result["baseline_reproduction"]
        self.assertEqual(b["status"], "PASS")
        self.assertEqual(b["classification"], "RESEARCH_ONLY")
        self.assertTrue(all(v == "PASS" for v in b["case_pass"].values()))
        self.assertLessEqual(b["fd_candidate_finest_rel"], 1.0e-6)
        self.assertGreaterEqual(b["fd_legacy_finest_rel"], 0.05)
        self.assertLessEqual(b["free_expansion_finest_candidate_J"], 5.0e-6)
        self.assertGreaterEqual(b["free_expansion_finest_legacy_J"], 1.0e-4)
        # ratio 16 for dt factor 4 -> actual order ~2, not 16.
        self.assertEqual(b["repeated_cases"], ["A_two_particle_force_energy", "D_mixed_resolution_interface",
                                               "E_closed_free_expansion", "I_cfl_scheduler"])
        self.assertGreater(b["dt_ratio_E"], 10.0)
        for order in b["actual_orders_E"]:
            self.assertGreater(order, 1.8)
            self.assertLess(order, 2.2)
        self.assertLess(b["actual_orders_E"][0], 3.0)
        self.assertAlmostEqual(b["cfl_local_vs_maxh_ratio"], 0.5773502691896257, places=9)
        self.assertAlmostEqual(b["cfl_compressed_uniform_ratio"], 0.5289234427428963, places=9)
        self.assertGreater(b["mixed_interface_density_jump_over_rho0"], 0.19)
        self.assertGreater(b["mixed_interface_pressure_diff_over_B"], 2.0)
        self.assertIn("not order 16", b["note"].replace("NOT order 16", "not order 16"))
        self.assertIn("not directly comparable", b["note"])
        self.assertIn("not an FPS gain", b["note"])

    def test_research_statuses_and_no_overclaim(self) -> None:
        r = self.result
        self.assertEqual(r["status"], "RESEARCH_EXECUTED")
        self.assertEqual(r["research_execution_status"], "PASS")
        self.assertEqual(r["production_integration"], "NOT_STARTED_OFF")
        self.assertEqual(r["production_sph_stepping"], "OFF")
        self.assertEqual(r["classification"], "RESEARCH_ONLY_REFERENCE_SELECTION")
        self.assertEqual(r["clears_blockers"], [])
        for blocker in ("SPH-PRESSURE-SI-1", "SPH-PRESSURE-ENERGY-1", "SPH-CFL-INSUFFICIENT",
                        "SPH-RESOLUTION-CONSISTENCY-1", "SPH-SLEEP-CRITERION", "AM-03B"):
            self.assertIn(blocker, r["blockers_preserved"])
        self.assertTrue(r["deterministic_replay"]["exact_equal"])
        self.assertEqual(r["deterministic_replay"]["model"], R1)
        self.assertEqual(r["mixed_resolution_support"], "MIXED_RESOLUTION_UNSUPPORTED")
        self.assertIsNone(r["candidate_acceptance"]["selected_candidate"])
        self.assertIn("MIXED_RESOLUTION_UNSUPPORTED", r["candidate_acceptance"]["recommended_direction"])
        self.assertIsNotNone(r["safe_uniform_patch_policy"])
        policy = r["safe_uniform_patch_policy"]
        self.assertEqual(policy["status"], "RESEARCH_POLICY_ONLY_NOT_PRODUCTION")
        self.assertIn("MIXED_RESOLUTION_UNSUPPORTED", policy["explicit_refusal"])
        self.assertTrue(policy["limitations"])
        self.assertIn("SPF-SPH-UNIFORM-PATCH-POLICY-1", r["next_engineering_gate_proposal"])
        self.assertGreaterEqual(len(r["owner_summary_ru"]), 5)
        self.assertLessEqual(len(r["owner_summary_ru"]), 10)
        json.dumps(r, allow_nan=False)

    def test_candidate_quality_gate_raw_failing_candidates(self) -> None:
        q = self.result["candidate_quality_status"]
        self.assertEqual(set(q), {C1, C2})
        # C1 passes energy/FD/uniform scope but fails declared mixed-interface thresholds.
        c1 = q[C1]
        self.assertEqual(c1["quality_status"], "FAIL")
        self.assertEqual(c1["uniform_scope_failed_checks"], [])
        self.assertIn("B_interface_density_max", c1["mixed_scope_failed_checks"])
        self.assertIn("B_interface_pressure_max", c1["mixed_scope_failed_checks"])
        self.assertIn("D_spurious_accel", c1["mixed_scope_failed_checks"])
        c1m = self.result["candidates"][C1]
        self.assertTrue(c1m["B"]["status"] == "EVALUATED")
        self.assertGreater(c1m["B"]["interface_density_rel"]["max"], 0.02)
        self.assertGreater(c1m["B"]["interface_pressure_over_B"]["max"], 0.25)
        self.assertGreater(c1m["D"]["fixtures"][0]["spurious_accel_interface"]["max"], 0.1)
        self.assertLessEqual(c1m["E"]["fd_uniform"]["finest_rel_error"], 1.0e-6)
        self.assertLessEqual(c1m["E"]["fd_mixed"]["finest_rel_error"], 1.0e-6)
        self.assertLessEqual(c1m["E"]["free_expansion"]["finest_abs_error_J"], 5.0e-6)
        self.assertGreater(c1m["E"]["free_expansion"]["actual_order_min"], 1.8)
        self.assertLessEqual(c1m["E"]["compressed"]["finest_abs_error_J"], 5.0e-5)
        self.assertLessEqual(c1m["G"]["ledger_relative_residual"], 0.01)
        self.assertLessEqual(c1m["H"]["work_exhaustion"]["resume_pos_max_abs_diff_m"], 1.0e-12)
        # C2 explicitly refuses mixed support, passes applicable uniform-patch policy checks.
        c2 = q[C2]
        self.assertEqual(c2["quality_status"], "PASS_UNIFORM_SCOPE_ONLY_MIXED_REFUSED")
        self.assertEqual(c2["uniform_scope_failed_checks"], [])
        self.assertIn("B_mixed_resolution_supported", c2["mixed_scope_failed_checks"])
        c2m = self.result["candidates"][C2]
        self.assertEqual(c2m["B"]["status"], "REFUSED_ON_MIXED_SUPPORT")
        self.assertEqual(c2m["B"]["fixtures"][0]["status"], "REFUSED_MIXED_RESOLUTION_UNSUPPORTED")
        self.assertEqual(c2m["D"]["fixtures"][0]["status"], "REFUSED_MIXED_RESOLUTION_UNSUPPORTED")
        self.assertEqual(c2m["E"]["fd_mixed"]["status"], "REFUSED")
        self.assertEqual(c2m["E"]["fd_mixed"]["reason"], "MIXED_RESOLUTION_UNSUPPORTED")
        self.assertEqual(c2m["F"]["mixed_neighbour_merge_check"]["status"], "REFUSED")
        self.assertFalse(c2m["F"]["mixed_neighbour_merge_check"]["forced_merge"])
        self.assertEqual(c2m["F"]["split_coarse_to_8_fine"]["status"], "OK")
        self.assertEqual(c2m["F"]["merge_8_fine_to_coarse"]["status"], "OK")
        self.assertLessEqual(c2m["F"]["split_coarse_to_8_fine"]["mass_error_kg"], 1.0e-12)
        self.assertLessEqual(c2m["F"]["split_coarse_to_8_fine"]["linear_momentum_error_kg_m_s"], 1.0e-12)
        self.assertLessEqual(c2m["F"]["split_coarse_to_8_fine"]["angular_momentum_error_kg_m2_s_about_origin"], 1.0e-12)
        self.assertEqual(c2m["F"]["split_coarse_to_8_fine"]["compensation_J"], 0.0)

    def test_controls_and_physical_contracts(self) -> None:
        models = self.result["models"]
        # A bulk density offset matches across fine/coarse; uniform force zero.
        for model in ALL_MODELS:
            a = models[model]["A"]
            self.assertAlmostEqual(a["fine"]["density_rel"]["max"], 0.0097751668946853, places=10)
            self.assertAlmostEqual(a["coarse"]["density_rel"]["max"], 0.0097751668946853, places=10)
            self.assertLessEqual(a["cross_resolution_bulk_density_rel"], 1.0e-9)
            self.assertLessEqual(a["max_net_force_N"], 1.0e-12)
        # Control R0 is nonconservative; R1 is conservative; C1 is exactly conservative gradient.
        self.assertGreaterEqual(models[R0]["E"]["fd_uniform"]["finest_rel_error"], 0.05)
        self.assertGreaterEqual(models[R0]["E"]["fd_mixed"]["finest_rel_error"], 0.05)
        self.assertGreaterEqual(abs(models[R0]["E"]["free_expansion"]["errors_by_dt"]["0.0001"]), 1.0e-4)
        self.assertLessEqual(models[R1]["E"]["fd_uniform"]["finest_rel_error"], 1.0e-6)
        self.assertLessEqual(models[R1]["E"]["fd_mixed"]["finest_rel_error"], 1.0e-6)
        self.assertLessEqual(models[C1]["E"]["fd_uniform"]["finest_rel_error"], 1.0e-6)
        self.assertLessEqual(models[C1]["E"]["fd_mixed"]["finest_rel_error"], 1.0e-6)
        self.assertLessEqual(models[C2]["E"]["fd_uniform"]["finest_rel_error"], 1.0e-6)
        # Power identity on small mixed-radius pair: R1/C1 zero residual, R0 nonzero control.
        pair = SphSystem([
            Particle(1, [0.0, 0.0, 0.0], [0.1, 0.02, 0.0], 0.008, 0.02),
            Particle(2, [0.02, 0.0, 0.0], [-0.05, 0.03, 0.0], 0.027, 0.03),
        ])
        p_r0 = power_residual_model(pair.clone(), R0)
        p_r1 = power_residual_model(pair.clone(), R1)
        p_c1 = power_residual_model(pair.clone(), C1)
        self.assertGreater(p_r0["normalized_residual"], 1.0e-3)
        self.assertLessEqual(p_r1["normalized_residual"], 1.0e-10)
        self.assertLessEqual(p_c1["normalized_residual"], 1.0e-10)
        # Uniform translation/rotation/ordering invariance.
        for model in ALL_MODELS:
            c = models[model]["C"]
            self.assertEqual(c["status"], "EVALUATED")
            self.assertLessEqual(c["max_error"], 1.0e-9)
        # Split/merge exact M/P/L and energy accounting without invented compensation.
        for model in ALL_MODELS:
            f = models[model]["F"]
            for op in ("split_coarse_to_8_fine", "merge_8_fine_to_coarse"):
                self.assertEqual(f[op]["status"], "OK")
                self.assertLessEqual(f[op]["mass_error_kg"], 1.0e-12)
                self.assertLessEqual(f[op]["linear_momentum_error_kg_m_s"], 1.0e-12)
                self.assertLessEqual(f[op]["angular_momentum_error_kg_m2_s_about_origin"], 1.0e-12)
                self.assertEqual(f[op]["compensation_J"], 0.0)
                self.assertLessEqual(f[op]["energy_ledger_error_J"], 1.0e-12)
                self.assertTrue(math.isfinite(f[op]["pressure_energy_jump_Pa"]))

    def test_performance_separate_and_full_refusal_semantics(self) -> None:
        for model in ALL_MODELS:
            perf = self.result["models"][model]["performance"]
            self.assertEqual(set(perf["fixtures"]), {"uniform", "sparse", "clustered"})
            for fixture in perf["fixtures"].values():
                self.assertGreater(fixture["pair_visits"], 0)
                self.assertGreater(fixture["work_units"], 0)
                self.assertGreater(fixture["allocations"], 0)
                self.assertGreaterEqual(fixture["wall_ms_median"], 0.0)
            self.assertIn("not production speed", perf["note"])
            self.assertIn("FPS", perf["note"])
        # CFL scheduler checks for a uniform-patch candidate C2 and control R1.
        for model in (R1, C2):
            h = self.result["models"][model]["H"]
            self.assertEqual(h["high_velocity"]["mechanism"], "advective")
            self.assertLessEqual(h["high_velocity"]["formula_rel_error"], 1.0e-9)
            self.assertEqual(h["high_acceleration"]["mechanism"], "acceleration")
            self.assertLessEqual(h["high_acceleration"]["formula_rel_error"], 1.0e-9)
            self.assertEqual(h["work_exhaustion"]["status"], "REFUSED_WITH_CHECKPOINT")
            self.assertEqual(h["work_exhaustion"]["refusal_code"], "CFL_WORK_EXHAUSTED")
            self.assertGreater(h["work_exhaustion"]["remaining_s"], 0.0)
            self.assertTrue(h["work_exhaustion"]["input_not_mutated"])
            self.assertEqual(h["work_exhaustion"]["resume_status"], "OK")
            self.assertLessEqual(h["work_exhaustion"]["resume_pos_max_abs_diff_m"], 1.0e-12)
            self.assertLessEqual(h["work_exhaustion"]["resume_vel_max_abs_diff_m_s"], 1.0e-12)

    def test_allowlisted_suite_and_mcp_enum_additive(self) -> None:
        res = run_allowlisted_test("sph_mixed_resolution")
        self.assertEqual(res["status"], "OK")
        self.assertTrue(res["passed"], res)
        check = res["checks"][0]
        self.assertEqual(check["status"], "RESEARCH_EXECUTED")
        self.assertEqual(check["research_execution_status"], "PASS")
        self.assertEqual(check["production_integration"], "NOT_STARTED_OFF")
        self.assertEqual(check["production_sph_stepping"], "OFF")
        self.assertEqual(check["clears_blockers"], [])
        self.assertIn("SPH-PRESSURE-SI-1", check["blockers_preserved"])
        server_text = (ROOT / "MCP" / "Server" / "server.py").read_text(encoding="utf-8")
        self.assertIn("sph_mixed_resolution", server_text)
        self.assertEqual(server_text.count("sph_mixed_resolution"), 2)


if __name__ == "__main__":
    unittest.main()
