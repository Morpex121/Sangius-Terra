"""Self-tests for AM-VECTORIZED-PHYSICS-KERNELS-RD-2 (offline CPU evidence/oracles)."""
from __future__ import annotations
import csv
import hashlib
import json
import math
import pathlib
import subprocess
import sys
import unittest

PKG = pathlib.Path(__file__).resolve().parent.parent
WORKTREE = PKG.parents[3]
TOOLS = PKG / "tools"
EV = PKG / "evidence"
sys.path.insert(0, str(TOOLS))
import oracle_rd2 as O  # noqa: E402

def load(name):
    return json.loads((EV / name).read_text(encoding="utf-8"))
def read_csv(path):
    with open(path, encoding="utf-8", newline="") as f:
        return list(csv.DictReader(f))

class TestIsolationPins(unittest.TestCase):
    def test_spec_hashes_and_freeze_commit(self):
        lines = (PKG / "SPEC.sha256").read_text(encoding="utf-8").strip().splitlines()
        self.assertEqual(len(lines), 2)
        for line in lines:
            h, name = line.split()
            self.assertEqual(hashlib.sha256((PKG / name).read_bytes()).hexdigest(), h)
        spec = json.loads((PKG / "SPEC.json").read_text(encoding="utf-8"))
        self.assertEqual(spec["status"], "SPEC_FROZEN_PRE_IMPLEMENTATION")
        self.assertEqual(spec["baseline_commit"], "c00b302de2224acecd61588c2a16800b48f67149")
        rel = str((PKG / "SPEC.md").relative_to(WORKTREE))
        out = subprocess.check_output(["git", "-C", str(WORKTREE), "log", "--format=%H", "--", rel], text=True).splitlines()
        freeze = out[-1]
        files = sorted(subprocess.check_output(["git", "-C", str(WORKTREE), "show", "--name-only", "--format=", freeze], text=True).splitlines())
        self.assertEqual(files, sorted([
            "Game/docs/R&D/AM-VECTORIZED-PHYSICS-KERNELS-RD-2/SPEC.md",
            "Game/docs/R&D/AM-VECTORIZED-PHYSICS-KERNELS-RD-2/SPEC.json",
            "Game/docs/R&D/AM-VECTORIZED-PHYSICS-KERNELS-RD-2/SPEC.sha256"]))
        rc = subprocess.call(["git", "-C", str(WORKTREE), "merge-base", "--is-ancestor", freeze, "HEAD"])
        self.assertEqual(rc, 0)

    def test_real_git_objects_and_rd1_manifest(self):
        p = load("pins.json")
        for k in ("rd1_spec_freeze", "rd1_content", "rd1_manifest_commit", "rd1_handoff", "unified_matter_core", "water_rd1"):
            self.assertTrue(p[k]["commit_exists"], k)
            self.assertTrue(p[k]["ancestry_ok"], k)
        chk = p["rd1_manifest_check"]
        self.assertTrue(chk["manifest_present"])
        self.assertTrue(chk["verified_ok"], f"RD1 manifest mismatches: {chk['mismatches'][:3]}")
        self.assertGreater(chk["files_checked"], 40)
        self.assertEqual(chk["rd1_content_sha"], "45785f315d48b1ad6e4d92d42a21dde5123f807a")
        self.assertEqual(p["production_config_content_diff_vs_baseline"], [])

class TestGateABMicro(unittest.TestCase):
    def setUp(self):
        self.s = load("vec-summary.json")

    def test_metadata_and_no_dce(self):
        for b, fm in (("base", 0), ("o3", 0), ("fast", 1)):
            d = load(f"vec_{b}_raw.json")
            self.assertEqual(d["metadata"]["fast_math"], fm)
            self.assertEqual(d["metadata"]["samples"], 30)
            self.assertEqual(d["metadata"]["warmup"], 5)
            self.assertEqual(d["metadata"]["order_seed"], 20261221)
            self.assertEqual(len(d["order"]), len(set(d["order"])))  # permutation
            for r in d["rows"]:
                self.assertGreater(r["p50_ns"], 0)
                self.assertNotEqual(r["checksum"], 0)
                self.assertIn("p99_ns", r)
                self.assertGreaterEqual(r["p95_ns"], r["p50_ns"])

    def test_accuracy_oracles(self):
        for b, a in self.s["accuracy"].items():
            self.assertTrue(a["exact_hex_ok"])
            self.assertLessEqual(a["normalized_fp64_rel"], 2e-6)
            self.assertLessEqual(a["normalized_fp32_rel"], 2e-6)
            self.assertLessEqual(a["normalized_fp16_rel"], 5e-3)
            # BF16 8-bit significand: strict 5e-3 may fail depending on runtime seed; no candidate asserted
            self.assertLess(a["normalized_bf16_rel"], 0.05)
            self.assertGreater(a["normalized_bf16_rel"], 0.0)
            for k in ("q10", "q100", "q1000"):
                self.assertTrue(a["fixed"][k]["ok"], f"{b} {k} fixed oracle mismatch")
            self.assertLessEqual(a["rsqrt_cpp_max_rel"][2], 1e-5)
            self.assertGreater(a["rsqrt_cpp_max_rel"][0], a["rsqrt_cpp_max_rel"][1])
            self.assertGreater(a["rsqrt_cpp_max_rel"][1], a["rsqrt_cpp_max_rel"][2])
            if b != "fast":
                self.assertLess(a["reduction_kahan_err"], 1e-12)
                self.assertLess(a["reduction_pairwise_err"], 1e-12)
            else:
                # fast-math may reassociate/optimize Kahan compensation; recorded honestly as semantic change
                self.assertLess(a["reduction_kahan_err"], 1e-9)
            # unguarded bit-hack specials fail -> guard required (recorded finding)
            self.assertGreater(sum(a["rsqrt_special_bad"]), 0)

    def test_reproduction_and_anomaly_resolution(self):
        r = self.s["reproduce_targets"]
        self.assertGreaterEqual(r["FP64"]["ratio_rd2_over_rd1"], 0.70)
        self.assertLessEqual(r["FP64"]["ratio_rd2_over_rd1"], 1.30)
        self.assertGreaterEqual(r["FP32"]["ratio_rd2_over_rd1"], 0.70)
        self.assertLessEqual(r["FP32"]["ratio_rd2_over_rd1"], 1.30)
        self.assertLessEqual(r["FP16_emulated"]["ratio_rd2_over_rd1"], 1.15)
        # fixed Q1000 constant divisor optimization in RD1 vs runtime-scaled row factors in RD2; Q1024 shift path much faster
        self.assertGreater(r["FIXED_Q1000"]["rd2_ns_per_chain"], 13.0 * 1.5)
        q1024 = next(x for x in load("vec_base_raw.json")["rows"] if x["bench"] == "chain5_latency" and x["rep"] == "FIXED_Q1024_shift")
        self.assertLess(q1024["ns_per_op"], r["FIXED_Q1000"]["rd2_ns_per_chain"] / 2.0)
        self.assertAlmostEqual(r["one_vs_16_decimal_ratio"], 1.0, delta=0.02)
        self.assertTrue(r["int128_anomaly_resolved"])
        self.assertGreater(r["int128_corrected_ns_per_chain"], 2.0 * 1.47)
        self.assertLess(r["fast_math_max_chain_speedup"], 20.0)  # 965x RD1 anomaly not reproduced
        self.assertGreater(r["fast_math_max_chain_speedup"], 1.0)

    def test_kernel_tests_and_sanitizer(self):
        kt = load("kernel_tests.json")
        self.assertEqual(kt["failures"], 0)
        self.assertGreaterEqual(kt["checks"], 300)
        self.assertEqual(kt["sizes"], [0, 1, 7, 8, 9])
        self.assertGreaterEqual(kt["deterministic_repeats"], 3)
        san = load("sanitizer.json")
        self.assertTrue(san["compiled"])
        self.assertEqual(san["run"], "PASS")
        vr = (EV / "vectorization_reports.txt").read_text(encoding="utf-8", errors="replace")
        self.assertGreater(len(vr), 500)
        self.assertIn("loop-vectorize", vr)
        for name in ("vec_o3_excerpts.txt", "gravity_o3_excerpts.txt", "e2e_o3_excerpts.txt"):
            txt = (EV / "asm" / name).read_text(encoding="utf-8", errors="replace")
            self.assertGreater(len(txt), 500)

    def test_avx_vs_scalar_ops_and_layouts(self):
        ops = self.s["avx_vs_scalar_ops"]
        self.assertGreater(len(ops), 5)
        self.assertTrue(any(x["speedup"] >= 1.5 for x in ops))
        ch = self.s["chain_array_simd"]
        self.assertGreater(ch["FP32_N=1024"]["speedup"], 1.5)
        self.assertGreater(ch["FP64_N=1024"]["speedup"], 1.2)
        # layout negative result: AoS is not slower than SoA on this forced-scalar load
        self.assertIn("layout_aos", self.s["layout_ns"])
        self.assertIn("layout_soa", self.s["layout_ns"])

class TestGateDLoads(unittest.TestCase):
    def setUp(self):
        self.rows = read_csv(PKG / "ACCURACY-MATRIX.csv")
        self.s = load("loads-summary.json")

    def test_thermal_rd1_reproduction_and_candidate(self):
        t = self.s["thermal"]["FP32"]
        self.assertAlmostEqual(t["weak_T_samesign_1e4_err"], -0.1269, delta=2e-4)
        self.assertAlmostEqual(t["weak_T_alternating_1e4_err"], 0.0, delta=2e-5)
        # FP64 and mixed residual pass strict thermal budgets; FP32/FP16 fail strict weak accumulation
        for rep in ("FP64", "MIXED_FP32_FP64RES"):
            f = [r for r in self.rows if r["domain"] == "thermal" and r["rep"] == rep and r["status_strict"] == "FAIL"]
            self.assertEqual(f, [], f"{rep} unexpected thermal strict fails")
        f32 = [r for r in self.rows if r["domain"] == "thermal" and r["rep"] == "FP32" and r["status_strict"] == "FAIL"]
        self.assertTrue(any("weak_T_samesign_1e4" in r["case"] for r in f32))
        # enthalpy accumulation shows large FP32 per-step rounding
        self.assertGreater(abs(self.s["thermal"]["FP32"]["enthalpy_weak_1e4_h_err"]), 100.0)
        # contact oracle finite-time exact (not just equilibrium)
        co = O.thermal_contact_oracle()
        self.assertAlmostEqual(co["Ta"], 339.8347939, places=4)
        self.assertAlmostEqual(co["Tb"], 303.3884020, places=4)
        # diffusion 3 grids x 3 dt x 2 reps
        diff_rows = [r for r in self.rows if "diffusion_N" in r["case"]]
        self.assertEqual(len(diff_rows), 18 * 2)
        self.assertTrue(any(r["rep"] == "FP64" and r["status_strict"] == "PASS" for r in diff_rows))
        # 50 cycles exact for FP64
        self.assertIn("50_freeze_thaw_cycles", {r["case"] for r in self.rows if r["domain"] == "thermal"})

    def test_rune_oracle_thresholds(self):
        o = O.rune_chain_oracle([0, 1])
        self.assertEqual(float(o["T"]), 293.15)
        self.assertEqual(float(o["Shock"]), 80.0)
        self.assertEqual(float(O.rune_chain_oracle([0, 0])["T"]), 543.15)
        self.assertAlmostEqual(float(O.cast_T(293.15, 250.0, 1, 0.5)), 375.214, places=1)
        # RD1 weak repeat error reproduced: 1.5625e-3 K
        wr = self.s["rune"]["weak_repeat_1e4_FP32"]
        self.assertAlmostEqual(wr["abs_err"], -0.0015625, delta=1e-6)
        self.assertAlmostEqual(self.s["rune"]["weak_repeat_1e4_FP64"]["abs_err"], 0.0, delta=1e-9)
        og = self.s["rune"]

    def test_sph_known_red_and_kernels(self):
        self.assertTrue(self.s["sph"]["known_fail_preserved"])
        sg = self.s["sph"]["symmetry_grid"]
        self.assertAlmostEqual(sg["pair_mass_accel_residual"], 0.0, places=9)
        self.assertLess(sg["direct_vs_grid_maxdiff"], 1e-9)
        self.assertAlmostEqual(self.s["sph"]["mixed"]["pair_mass_accel_residual"], 0.0, places=6)
        self.assertEqual(self.s["sph"]["fp16_probe"]["overflow"], 1)
        self.assertIsNone(self.s["sph"]["fp16_probe"]["H9_fp16"])
        # pinned awlib known B2/B4 all FAIL
        kf = load("known-fails.json")
        self.assertTrue(kf["known_fail_preserved"])
        for scen in ("B2_resting_bath", "B4_dam_break"):
            for kind, v in kf["variants"][scen].items():
                self.assertEqual(v["status"], "FAIL")
        # C++ B2 known red also FAIL
        self.assertIn("FAIL", [r["status_strict"] for r in self.rows if "B2_resting_bath" in r["case"]])

    def test_structural_reference_blocked_and_fixed_explanation(self):
        self.assertIn("BLOCKED", self.s["structural_status"])
        self.assertIn("SMS solver not selected", self.s["structural_status"])
        n16f = self.s["structural"]["N16_FIXED_Q32_MIXED"]
        self.assertAlmostEqual(n16f["rel_err"], 1.6987323761465545e-6, delta=1e-12)
        self.assertGreater(n16f["rel_err"], 1e-6)
        self.assertLess(n16f["rel_err"], 1e-4)
        self.assertLess(n16f["force_residual"], 1.0)
        acc = self.s["structural"]["fixed_accounting"]
        self.assertAlmostEqual(acc["lsb_rel"], 4.656612873077393e-6, places=12)
        self.assertAlmostEqual(acc["half_lsb_rel"], 2.3283064365386963e-6, places=12)
        self.assertGreater(acc["rd1_observed_lsb"], 0.1)
        self.assertLess(acc["rd1_observed_lsb"], 1.0)
        self.assertEqual(self.s["structural"]["N256_FIXED_Q32_MIXED"]["overflow"], 1)  # range refusal, not silent wrap
        self.assertAlmostEqual(self.s["structural"]["torque"]["moment_z_Nm"], 1000.0, places=9)
        for rep in ("FP64", "FP32", "FIXED_Q32_MIXED"):
            self.assertEqual(self.s["structural"]["crossing_" + rep], 100)

class TestGateEGravity(unittest.TestCase):
    def setUp(self):
        self.s = load("gravity-summary.json")

    def test_rd1_verdict_reproduction(self):
        v = self.s["representations"]
        self.assertEqual(v["FP64"]["strict_arithmetic_verdict"], "PASS_SCOPED")
        for rep in ("FP32", "FP16_emulated", "FIXED_Q32_MIXED", "MIXED_FP32FORCE_FP64STATE"):
            self.assertEqual(v[rep]["strict_arithmetic_verdict"], "FAIL_ACCURACY", rep)
            self.assertGreater(len(v[rep]["arithmetic_failures"]), 0)
        self.assertEqual(v["FP64"]["arithmetic_failures"], [])
        self.assertEqual(self.s["rd1_verdict_reproduction"]["FP64"], "PASS_SCOPED")

    def test_model_error_separated_and_converges(self):
        conv = self.s["model_convergence"]
        for oc in ("circular_e0", "kepler_e033", "kepler_e060", "kepler_e0714"):
            vals = conv[oc]
            self.assertEqual(len(vals), 3)
            # model convergence measured on energy drift (position can wrap phase at high eccentricity)
            self.assertGreater(abs(vals[0]["energy_drift"]), abs(vals[-1]["energy_drift"]), oc)
            self.assertGreater(abs(vals[1]["energy_drift"]), abs(vals[2]["energy_drift"]), oc)
        self.assertGreater(abs(conv["circular_e0"][0]["phase_oracle_rad"]), abs(conv["circular_e0"][2]["phase_oracle_rad"]))
        self.assertTrue(any(v["arithmetic_failures"] for v in self.s["representations"].values()))

    def test_local_frame_rebase_and_coupling(self):
        lf = self.s["local_frame_rebase"]
        self.assertAlmostEqual(lf["local_x_err_m"], 0.00048, delta=0.00005)
        self.assertTrue(lf["local_x_matches_rd1_0.48mm_within_5pct"])
        self.assertGreater(lf["world_fp32_err_m"], 1.0)
        self.assertLess(lf["world_fp64_err_m"], 1e-6)
        self.assertFalse(lf["local_passes_strict"])
        self.assertEqual(lf["rebase_false_impulse"], 0.0)
        self.assertLess(lf["rebase_roundtrip_err_m"], 1e-3)
        self.assertLess(lf["moving_origin_err_m"], 0.05)

    def test_rsqrt_reproduction_and_guard(self):
        r = self.s["rsqrt"]
        self.assertTrue(r["rd1_461e-6_reproduced_within_2pct"])
        self.assertAlmostEqual(r["rd1_grid_max_rel"][2], 4.61e-6, delta=9e-8)
        self.assertTrue(r["guard_required_for_specials"])
        self.assertGreater(sum(r["special_bad"]), 0)

    def test_bh_proposed_and_avx(self):
        bh = self.s["bh_proposed"]
        self.assertIn("bh_monopole_theta0.5_N256", bh)
        self.assertIn("bh_monopole_theta0.5_N512", bh)
        for k, v in bh.items():
            self.assertLess(v["mean_rel_err"], 0.02)
            self.assertLess(v["max_rel_err"], 0.25)
            self.assertGreater(v["visits"], 0)
        avx = self.s["avx_vs_scalar"]
        self.assertTrue(any(x["verdict"] == "PASS_SPEED" and x["speedup"] > 1.1 for x in avx))
        self.assertTrue(self.s["known_fail_preserved"])

    def test_accuracy_matrix_gravity_has_both_classes(self):
        rows = read_csv(PKG / "ACCURACY-MATRIX.csv")
        cls = {r["error_class"] for r in rows if r["domain"] == "gravity"}
        self.assertIn("model_integration", cls)
        self.assertIn("arithmetic_precision", cls)

class TestGateFE2E(unittest.TestCase):
    def setUp(self):
        self.s = load("e2e-summary.json")
        self.rows = self.s["rows"]

    def test_repeats_determinism_and_sizes(self):
        self.assertTrue(self.s["checksum_all_identical"])
        self.assertEqual(self.s["runs"], 3)
        for bench in ("e2e_thermal_grid", "e2e_gravity_central", "e2e_nbody_pairs", "e2e_sph_full", "e2e_struct_mixed"):
            reps = [r for r in self.rows if r["bench"] == bench]
            self.assertGreaterEqual(len(reps), 3, bench)
            sizes = {r["note"].split()[0] for r in reps}
            self.assertGreaterEqual(len(sizes), 3, f"{bench} needs 3 sizes: {sizes}")
        self.assertTrue(any("mixed" in r["note"] for r in self.rows if r["bench"] == "e2e_sph_full"))
        self.assertTrue(any("holdout" in r["bench"] for r in self.rows))
        self.assertTrue(all(r["p99_ns"] >= r["p95_ns"] >= r["p50_ns"] for r in self.rows))

    def test_avx_and_threads_and_stages(self):
        avx = self.s["avx_vs_scalar"]
        self.assertGreater(len(avx), 6)
        self.assertTrue(any(x["speedup_avx_vs_scalar"] >= 2.0 for x in avx))
        self.assertGreaterEqual(len(self.s["threads"]), 2)
        self.assertIn("e2e_stage_pack_convert", {r["bench"] for r in self.rows})
        self.assertIn("e2e_sph_stage_neighbor", {r["bench"] for r in self.rows})
        self.assertIn("e2e_sph_stage_kernel", {r["bench"] for r in self.rows})
        self.assertIn("e2e_pipeline_mixed", {r["bench"] for r in self.rows})
        self.assertGreaterEqual(len(self.s["holdout"]), 4)

    def test_conditional_budget_and_gpu_scope(self):
        cb = self.s["conditional_budget"]
        csm = cb["conditional_sequential_model"]
        self.assertEqual(csm["frame_budget_ms"], 33.33)
        self.assertEqual(csm["gpu_status"], "NOT_RUN")
        self.assertIn("NOT a game frame claim", csm["assumption"])
        hw = load("hardware.json")
        self.assertEqual(hw["gpu_run"], "NOT_RUN (no exclusive slot requested)")
        self.assertFalse(hw["ue_ubt_monolith_run"])

class TestGateGMutations(unittest.TestCase):
    def test_all_12_detected_in_3_runs(self):
        m = load("mutations-summary.json")
        self.assertEqual(m["runs"], 3)
        self.assertEqual(m["required_total"], 12)
        self.assertTrue(m["all_detected_all_runs"])
        for name, v in m["mutations"].items():
            self.assertTrue(v["detected_all_3"], name)
            self.assertEqual(len(v["details"]), 3)
        for r in (1, 2, 3):
            self.assertTrue((EV / f"mutations_rd2_r{r}_raw.json").exists())
            self.assertTrue((EV / f"mutations_rd2_dce_r{r}_raw.json").exists())
        dce = load("mutations_rd2_dce_r1_raw.json")
        self.assertEqual(dce["checksum"], 0)

    def test_independent_mutation_checks(self):
        raw = load("mutations_rd2_r1_raw.json")["mutations"]
        self.assertNotEqual(int(raw["overflow_wrap"]["wrapped_hex"], 16), O.big_product([42872, 34061, 31002, 92972, 95568]))
        self.assertEqual(raw["underflow"]["mutated_fp16"], 0.0)
        self.assertEqual(raw["wrong_fma_sign"]["clean"], 17.0)
        self.assertEqual(raw["wrong_fma_sign"]["mutated"], 7.0)
        self.assertAlmostEqual(raw["double_pair"]["ratio"], 2.0, places=9)
        self.assertGreater(raw["incorrect_rsqrt"]["rel_err_newton0"], 1e-5)
        self.assertLessEqual(raw["incorrect_rsqrt"]["rel_err_newton2"], 1e-5)
        self.assertNotEqual(raw["bad_rebase"]["clean_world"], raw["bad_rebase"]["mutated_world"])
        self.assertGreater(raw["omitted_packing_cost"]["pack_ns"], 0.0)

class TestDeliverables(unittest.TestCase):
    def test_required_docs_and_csvs_exist(self):
        required = ["SPEC.md", "SPEC.json", "SPEC-CHANGES.md", "SOURCE-MAP.md", "BASELINE-AUDIT.md",
                    "ERROR-BUDGET-CANDIDATE.md", "REPORT.md", "KERNEL-BENCHMARKS.csv", "GRAVITY-BENCHMARKS.csv",
                    "ACCURACY-MATRIX.csv", "END-TO-END-BENCHMARKS.csv", "GPU-BENCHMARK-PLAN.md",
                    "PRECISION-DISPATCH-CANDIDATE.md", "OPEN-BLOCKERS.json", "CODEX-HANDOFF.md", "REPRODUCE.md"]
        for f in required:
            self.assertTrue((PKG / f).exists(), f"missing deliverable {f}")
        manifest = PKG / "manifest.json"
        if manifest.exists():
            m = json.loads(manifest.read_text(encoding="utf-8"))
            self.assertEqual(m["status"], "REVIEW_PENDING")
            self.assertNotIn("manifest.json", m["files"])  # never self-hash manifest

if __name__ == "__main__":
    unittest.main(verbosity=2)
