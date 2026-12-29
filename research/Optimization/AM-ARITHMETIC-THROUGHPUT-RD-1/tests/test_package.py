"""Self-tests for AM-ARITHMETIC-THROUGHPUT-RD-1 package (CPU offline).

Validates frozen SPEC, independent oracles, raw evidence, mutation detection, and
separate gravity verdicts. Does not weaken criteria or claim production acceptance.
"""
from __future__ import annotations
import hashlib
import json
import math
import pathlib
import subprocess
import sys
import unittest

PKG = pathlib.Path(__file__).resolve().parent.parent
TOOLS = PKG / "tools"
EV = PKG / "evidence"
sys.path.insert(0, str(TOOLS))
import oracle as O  # noqa: E402

def load(name):
    return json.loads((EV / name).read_text(encoding="utf-8"))

WORKTREE = PKG.parents[3]

def git(*args):
    return subprocess.check_output(["git", "-C", str(WORKTREE), *args], text=True, encoding="utf-8", errors="replace").strip()

class TestSpecFreeze(unittest.TestCase):
    def test_spec_hashes(self):
        lines = (PKG / "SPEC.sha256").read_text(encoding="utf-8").strip().splitlines()
        self.assertEqual(len(lines), 2)
        for line in lines:
            h, name = line.split()
            self.assertEqual(hashlib.sha256((PKG / name).read_bytes()).hexdigest(), h)
        spec = json.loads((PKG / "SPEC.json").read_text(encoding="utf-8"))
        self.assertEqual(spec["revision"], 2)
        self.assertEqual(spec["status"], "SPEC_FROZEN_PRE_IMPLEMENTATION")
        self.assertEqual(spec["baseline_commit"], "edf378e7f6949f5e3a51b5ea863ffaf34461367d")
        self.assertFalse(spec["production_code_changed"])
        self.assertEqual(spec["gpu_status"], "NOT_RUN")

    def test_freeze_commit_contains_only_spec(self):
        rel = str((PKG / "SPEC.md").relative_to(WORKTREE))
        out = subprocess.check_output(["git", "-C", str(WORKTREE), "log", "--format=%H", "--", rel], text=True).strip().splitlines()
        freeze = out[-1] if out else ""
        self.assertTrue(freeze)
        files = subprocess.check_output(["git", "-C", str(WORKTREE), "show", "--name-only", "--format=", freeze], text=True).strip().splitlines()
        self.assertEqual(sorted(files), sorted([
            "Game/docs/R&D/AM-ARITHMETIC-THROUGHPUT-RD-1/SPEC.md",
            "Game/docs/R&D/AM-ARITHMETIC-THROUGHPUT-RD-1/SPEC.json",
            "Game/docs/R&D/AM-ARITHMETIC-THROUGHPUT-RD-1/SPEC.sha256"]))
        # freeze commit is ancestor of HEAD
        rc = subprocess.call(["git", "-C", str(WORKTREE), "merge-base", "--is-ancestor", freeze, "HEAD"])
        self.assertEqual(rc, 0)

class TestArithmetic(unittest.TestCase):
    def test_raw_and_checksums(self):
        for b in ("base", "vec", "fast"):
            d = load(f"arith_{b}_raw.json")
            self.assertGreater(len(d["rows"]), 50)
            for r in d["rows"]:
                self.assertGreater(r["p50_ns"], 0)
                self.assertGreater(r["ops_per_s"], 0)
                self.assertNotEqual(r["checksum"], 0, f"possible optimized-away benchmark in {b} {r['bench']}")
            self.assertGreater(d["metadata"]["samples"], 20)
        self.assertEqual(load("arith_base_raw.json")["metadata"]["fast_math"], 0)
        self.assertEqual(load("arith_vec_raw.json")["metadata"]["fast_math"], 0)
        self.assertEqual(load("arith_fast_raw.json")["metadata"]["fast_math"], 1)

    def test_chain_accuracy_vs_python_bigint(self):
        summary = load("arithmetic-summary.json")
        for a in summary["accuracy"]:
            vals = a["inputs"]
            exact = O.big_product(vals)
            self.assertTrue(a["exact_hex_ok"])
            self.assertEqual(int(a["exact_decimal"]), exact)
            self.assertLessEqual(a["fp64_rel_err"], 2e-6)
            self.assertLessEqual(a["fp32_rel_err"], 2e-6)
            self.assertLessEqual(a["bf16_rel_err"], 5e-3)
            self.assertLessEqual(a["fp16_normalized_task_rel_err"], 5e-3)
            for s in (10, 100, 1000, 1024):
                self.assertEqual(a["fixed_chain"][str(s)]["got"], O.fixed_chain_oracle(vals, s))
        # independent check that 1 vs 16 decimals are the same FP32 hardware task speed
        nc = summary["negative_control"]
        self.assertGreater(nc["p50_1decimal_ns"], 0)
        self.assertLess(abs(nc["ratio"] - 1.0), 0.25)

    def test_subnormal_and_fastmath_note(self):
        sub = load("arithmetic-summary.json")["subnormal_probe"]
        self.assertIn("semantics_changed_by_fast_math_ftz", sub)
        # semantic change must be declared explicitly, never silently hidden (either observed or noted unchanged)
        self.assertIn("note", sub)

    def test_speed_decision_hypothesis_measured(self):
        h = load("arithmetic-summary.json")["hypothesis"]
        # every value is measured and finite; result is not assumed a priori
        for k, v in h["chain5_latency_ns_per_chain"].items():
            self.assertIsInstance(v, (int, float))
            self.assertGreater(v, 0)
        self.assertIn("fp32_vs_fp64_speedup", h)
        self.assertIn("int128_vs_fp64_speedup", h)

class TestGravity(unittest.TestCase):
    def setUp(self):
        self.summary = load("gravity-summary.json")
        self.raw = load("gravity_base_raw.json")

    def test_fp64_reference_passes_all_arithmetic_and_law_metrics(self):
        rep = self.summary["representations"]["FP64"]
        self.assertEqual(rep["arithmetic_precision_failed"], [])
        self.assertEqual(rep["nonfinite_or_overflow"], 0)
        self.assertEqual(rep["accuracy_verdict"], "PASS_SCOPED")
        self.assertEqual(self.summary["physical_correctness"]["FP64"]["law_failed"], [])
        self.assertEqual(self.summary["physical_correctness"]["FP64"]["verdict"], "PASS_SCOPED")

    def test_verdicts_consistent_with_matrix(self):
        rows = list(__import__("csv").DictReader(open(PKG / "GRAVITY-ACCURACY.csv", encoding="utf-8")))
        representatives = self.summary["representations"]
        for rep, v in representatives.items():
            if rep in ("FP32_NEWTON2",):
                continue
            arith_fail = sorted({(r["case"], r["metric"]) for r in rows if r["rep"] == rep and r["error_class"] == "arithmetic_precision" and r["status"].startswith("FAIL")})
            listed = sorted(tuple(x) for x in v["arithmetic_precision_failed"])
            # list in summary is a subset filter of arithmetic precision failures; exact equality for non-reference
            self.assertEqual(arith_fail, listed)
            if arith_fail or v["nonfinite_or_overflow"] > 0:
                self.assertEqual(v["accuracy_verdict"], "FAIL_ACCURACY")
            else:
                self.assertEqual(v["accuracy_verdict"], "PASS_SCOPED")

    def test_mandatory_gravity_oracles_independent(self):
        # well pull law at r=1,3,10,100 for Mu=800 (GravityWellActor floor 12 m/s^2)
        self.assertAlmostEqual(O.well_pull_accel(800.0, 1.0), 800.0)
        self.assertAlmostEqual(O.well_pull_accel(800.0, 3.0), 800.0 / 9.0)
        self.assertAlmostEqual(O.well_pull_accel(800.0, 10.0), 12.0)
        self.assertAlmostEqual(O.well_pull_accel(800.0, 100.0), 12.0)
        # tidal stress law
        self.assertAlmostEqual(O.tidal_stress(2700.0, 800.0, 0.5, 3.0), 80000.0, places=6)
        # runefield softened radial finite and cutoff zero
        pot, acc = O.runefield_eval(1e6, 2.0, 5.0, 50.0, [40, 0, 0])
        self.assertTrue(math.isfinite(pot) and math.isfinite(acc[0]))
        self.assertLess(pot, 0)
        pot2, acc2 = O.runefield_eval(1e6, 2.0, 5.0, 50.0, [60, 0, 0])
        self.assertEqual(pot2, 0.0)
        # superposition oracle agrees with runefield? independent direct recompute of 1 source
        src = [{"p": [0, 0, 0], "mu": 500.0}]
        acc1 = O.accel_sources_mp([10.0, 0, 0], src)
        self.assertAlmostEqual(acc1[0], -5.0, places=12)

    def test_convergence_and_model_separation(self):
        conv = self.summary.get("model_convergence", {})
        self.assertGreater(conv["circular_orbit_phase_fp64"]["ratio"], 10.0)
        self.assertGreater(conv["kepler_energy_drift_fp64"]["ratio"], 10.0)
        # model errors are separated from arithmetic_precision in CSV
        rows = list(__import__("csv").DictReader(open(PKG / "GRAVITY-ACCURACY.csv", encoding="utf-8")))
        classes = {r["error_class"] for r in rows}
        self.assertIn("model_integration", classes)
        self.assertIn("arithmetic_precision", classes)

    def test_large_scale_local_frame_effect(self):
        acc = {(a["case"], a["rep"]): a for a in self.raw["accuracy"]}
        fp32 = acc[("large_scale_world_x2e6m_1000steps", "FP32")]
        fp64 = acc[("large_scale_world_x2e6m_1000steps", "FP64")]
        local = acc[("local_frame_x0_origin2e6m_1000steps", "LOCAL_FRAME_FP32")]
        ex = O.uniform_state([2.0e6, 0, 100], [3, 2, 0], [0, 0, -9.81], 1000 / 60.0)
        ex_local = O.uniform_state([0, 0, 100], [3, 2, 0], [0, 0, -9.81], 1000 / 60.0)
        err_world_fp32 = abs(fp32["px"] - ex[0][0])
        err_world_fp64 = abs(fp64["px"] - ex[0][0])
        err_local_fp32 = abs(local["px"] - ex_local[0][0])
        self.assertLess(err_world_fp64, 1e-6)
        self.assertGreater(err_world_fp32, 1.0)  # FP32 world x loses the +50 m displacement
        self.assertLess(err_local_fp32, err_world_fp32 / 20.0)  # local frame fixes coordinate cancellation
        # but 1000-step FP32 accumulation still exceeds strict 1e-4 m local budget (honest finding)
        self.assertGreater(err_local_fp32, 1e-4)

    def test_rsqrt_newton_probe(self):
        p = self.summary["rsqrt_newton_probe"]
        self.assertIsNotNone(p)
        self.assertEqual(p["status"], "PASS")
        self.assertLessEqual(p["max_rel_err"], 1e-5)

    def test_gpu_not_run_and_out_of_scope_declared(self):
        self.assertEqual(self.summary["gpu_status"], "NOT_RUN")
        self.assertIn("NOT_IMPLEMENTED", self.summary["barnes_hut"])
        self.assertIn("OUT_OF_SCOPE", self.summary["relativistic"])

class TestSolver(unittest.TestCase):
    def test_thermal_budgets(self):
        s = load("solver-summary.json")["thermal"]
        self.assertEqual(s["FP64"]["verdict"], "PASS_SCOPED")
        self.assertEqual(s["FIXED_INT64_uJ"]["verdict"], "PASS_SCOPED")
        self.assertEqual(s["MIXED_FP32_FP64RES"]["verdict"], "PASS_SCOPED")
        self.assertEqual(s["FP32"]["verdict"], "FAIL_ACCURACY")
        self.assertIn("weak_heat_samesign_0.037K_10000", s["FP32"]["failed"])
        self.assertEqual(s["FP16_kJ_emulated"]["verdict"], "FAIL_ACCURACY")
        self.assertEqual(s["INT32_mJ"]["verdict"], "FAIL_ACCURACY")

    def test_rune_oracle_and_grouping(self):
        s = load("solver-summary.json")
        self.assertEqual(s["rune"]["FP64"]["verdict"], "PASS_SCOPED")
        self.assertEqual(s["rune"]["FIXED_INT64_s1000"]["verdict"], "PASS_SCOPED")
        self.assertEqual(s["rune"]["FP32"]["verdict"], "FAIL_ACCURACY")
        self.assertIn("weak_repeat_Fehu_0.1_x10000", s["rune"]["FP32"]["failed"])
        o = O.rune_chain_oracle([0, 1])
        self.assertEqual(float(o["T"]), 293.15)
        self.assertEqual(float(o["Shock"]), 80.0)
        self.assertEqual(float(O.rune_chain_oracle([0, 2])["T"]), 443.15)
        self.assertEqual(float(O.rune_chain_oracle([2, 0])["T"]), 423.15)
        self.assertEqual(float(O.rune_chain_oracle([0, 0])["T"]), 543.15)
        g = s["rune_grouping"]
        self.assertAlmostEqual(g["chain_T"], 543.15, places=6)
        self.assertAlmostEqual(g["separate_T"], 493.15, places=6)
        self.assertTrue(g["separate_ok"])

    def test_sph_known_fails_preserved(self):
        k = load("known-fails.json")
        self.assertTrue(k["known_fail_preserved"])
        self.assertEqual(k["reference"]["B2_reference"]["status"], "FAIL")
        self.assertEqual(k["reference"]["B4_reference"]["status"], "FAIL")
        for scen in ("B2_resting_bath", "B4_dam_break"):
            for kind, v in k["variants"][scen].items():
                self.assertEqual(v["status"], "FAIL", f"{scen}/{kind} promoted known FAIL")
        s = load("solver-summary.json")
        self.assertIn("FAIL_KNOWN_MODEL", s["sph"]["FP64"])
        self.assertIn("FAIL_KNOWN_MODEL", s["sph"]["FP32"])

    def test_structural_blocked_status(self):
        s = load("solver-summary.json")
        self.assertIn("BLOCKED", s["structural_status"])
        self.assertEqual(s["structural"]["FP64"]["rel_err"], 0.0)
        self.assertTrue(s["structural"]["FP64"]["crossing_ok"])
        self.assertIn("BLOCKED_SMS", s["structural"]["FP64"]["verdict"])
        # SMS solver not selected is never reported as PASS
        self.assertNotIn("PASS_SCOPED", s["structural"]["FP64"]["verdict"])

class TestMutations(unittest.TestCase):
    def test_all_required_mutations_detected(self):
        m = load("mutations-summary.json")
        required = ["overflow_silent_wrap", "dropped_rescale", "lost_remainder", "optimized_away_benchmark",
                    "wrong_unit_cm_m", "wrong_fma_rounding", "gravity_wrong_sign",
                    "gravity_missing_distance_power", "gravity_lost_small_contribution",
                    "gravity_r2_overflow", "gravity_broken_pair_symmetry"]
        for name in required:
            self.assertIn(name, m["mutations"])
            self.assertTrue(m["mutations"][name]["detected"], f"mutation not detected: {name}")
        self.assertTrue(m["all_detected"])
        self.assertEqual(m["required_mutations_total"], len(required))
        self.assertTrue(all(m["clean_path"].values()))

    def test_independent_detection_arithmetic(self):
        # re-derive key detections from independent oracles, not trusting summary only
        raw = load("mutations_raw.json")["mutations"]
        exact = O.big_product([12345, 67891, 23456, 78912, 34567])
        self.assertNotEqual(int(raw["overflow_silent_wrap"]["wrapped_hex"], 16), exact)
        self.assertEqual(raw["dropped_rescale"]["clean_end"], O.fixed_chain_oracle([12345, 67891, 23456, 78912, 34567], 1000))
        self.assertNotEqual(raw["wrong_fma_rounding"]["truncated_end"], raw["wrong_fma_rounding"]["round_nearest_end"])
        self.assertGreater(abs(raw["wrong_fma_rounding"]["fma_diff"]), 0)

if __name__ == "__main__":
    unittest.main(verbosity=2)
