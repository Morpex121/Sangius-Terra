from __future__ import annotations

import hashlib
import json
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from spf.matter_separation import compute_cut, make_box  # noqa: E402


class MatterSeparationCorePortTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.spec_path = ROOT / "Data/Reference/matter_separation_core_port_spec.json"
        cls.ref_spec_path = ROOT / "Data/Reference/matter_separation_spec.json"
        cls.corpus_path = ROOT / "Data/Reference/matter_separation_core_corpus.json"
        cls.evidence_path = ROOT / "Evidence/matter-separation-core-port.json"
        cls.spec = json.loads(cls.spec_path.read_text(encoding="utf-8"))
        cls.corpus = json.loads(cls.corpus_path.read_text(encoding="utf-8"))
        cls.evidence = json.loads(cls.evidence_path.read_text(encoding="utf-8")) if cls.evidence_path.exists() else {}

    def test_predeclared_spec_and_pins(self) -> None:
        spec = self.spec
        self.assertEqual(spec["gate"], "SPF-MATTER-SEPARATION-CORE-PORT-1")
        self.assertTrue(spec["created_before_implementation"])
        self.assertEqual(spec["change_log"], [])
        self.assertEqual(spec["reference_spec_sha256"], "de0cb1f71f6340b3b3ae1d08870a1e4d2ed42826a39f9d164d84c85bb820493f")
        self.assertEqual(hashlib.sha256(self.ref_spec_path.read_bytes()).hexdigest(), spec["reference_spec_sha256"])
        self.assertEqual(hashlib.sha256(self.spec_path.read_bytes()).hexdigest(), self.corpus["core_port_spec_sha256"])
        self.assertTrue(spec["tolerances"]["inherited_unchanged_from_reference"])
        self.assertEqual(spec["scope"]["geometry_scope"], "CLOSED_CONVEX_POLYHEDRON_FLAT_PLANE_NO_KERF; homogeneous or piecewise-homogeneous convex volumetric regions")
        anc = subprocess.run(["git", "-C", str(ROOT), "merge-base", "--is-ancestor", "d1b8a17", "HEAD"],
                             stdin=subprocess.DEVNULL, capture_output=True, check=False)
        self.assertEqual(anc.returncode, 0)
        anc2 = subprocess.run(["git", "-C", str(ROOT), "merge-base", "--is-ancestor", "b5b0c35", "HEAD"],
                              stdin=subprocess.DEVNULL, capture_output=True, check=False)
        self.assertEqual(anc2.returncode, 0)

    def test_predeclared_corpus_counts_seed_and_families(self) -> None:
        c = self.corpus
        self.assertEqual(c["gate"], "SPF-MATTER-SEPARATION-CORE-PORT-1")
        self.assertEqual(c["seed"], 20261216)
        self.assertEqual(c["reference_spec_sha256"], "de0cb1f71f6340b3b3ae1d08870a1e4d2ed42826a39f9d164d84c85bb820493f")
        self.assertGreaterEqual(c["partition_ok_count"], 100)
        self.assertGreaterEqual(c["non_partition_count"], 30)
        self.assertEqual(c["case_count"], c["partition_ok_count"] + c["non_partition_count"])
        self.assertEqual(c["case_count"], len(c["cases"]))
        self.assertEqual(len({x["case_id"] for x in c["cases"]}), c["case_count"])
        fams = set(c["families"])
        for required in ("historical_valid", "boundary", "invalid"):
            self.assertIn(required, fams)
        self.assertTrue(any(f.startswith("seeded_valid_") for f in fams))
        self.assertIn("deterministic", c["generation"].lower())
        self.assertIn("no result-based filtering", c["generation"].lower())
        # Each case has same-input record and expected reference output.
        for case in c["cases"]:
            self.assertIn("snapshot", case["input"])
            self.assertIn("operation", case["input"])
            self.assertIn("status", case["expected"])
            self.assertEqual(case["known_materials"], ["Water", "Copper"])
        # Historical names present.
        ids = {x["case_id"] for x in c["cases"]}
        for hid in ("hist_cube_central", "hist_cube_offcenter", "hist_cube_x_third", "hist_tetra_oblique",
                    "hist_mixed_y04", "hist_mixed_boundary", "hist_sequential_child_cut"):
            self.assertIn(hid, ids)

    def test_evidence_status_checks_native_debug_and_sanitizer(self) -> None:
        e = self.evidence
        self.assertTrue(e, "Evidence/matter-separation-core-port.json missing; run verify_all/gate")
        self.assertEqual(e["gate"], "SPF-MATTER-SEPARATION-CORE-PORT-1")
        self.assertEqual(e["status"], "VERIFIED", e.get("checks"))
        self.assertEqual(e["CORE_PORT"], "VERIFIED")
        self.assertTrue(all(e["checks"].values()), [k for k, v in e["checks"].items() if not v])
        self.assertEqual(e["predeclared_spec"]["change_log"], [])
        self.assertTrue(e["predeclared_spec"]["created_before_implementation"])
        self.assertEqual(e["pins_preflight"]["reference_spec_sha256"], "de0cb1f71f6340b3b3ae1d08870a1e4d2ed42826a39f9d164d84c85bb820493f")
        self.assertEqual(e["build"]["release_native_tests"]["fail_count"], 0)
        self.assertGreaterEqual(e["build"]["release_native_tests"]["pass_count"], 72)
        self.assertEqual(e["build"]["debug_native_tests"]["fail_count"], 0)
        self.assertGreaterEqual(e["build"]["debug_native_tests"]["pass_count"], 72)
        self.assertEqual(e["build"]["sanitizer"]["status"], "NOT_RUN")
        self.assertIn("reason", e["build"]["sanitizer"])
        self.assertEqual(e["build"]["compiler_toolchain"]["warning_count_observed"], 0)

    def test_parity_and_negative_controls_evidence(self) -> None:
        e = self.evidence
        p = e["parity"]
        self.assertEqual(p["status"], "PASS")
        self.assertGreaterEqual(p["case_count"], 130)
        self.assertGreaterEqual(p["partition_ok_cases"], 100)
        self.assertGreaterEqual(p["non_partition_cases"], 30)
        self.assertEqual(p["mismatch_count"], 0)
        self.assertGreaterEqual(p["numeric_checks"], 40000)
        self.assertLessEqual(p["max_error_to_tolerance_ratio"], 1.0)
        self.assertGreater(p["max_error_to_tolerance_ratio"], 0.0)
        self.assertEqual(p["python_reproduces_corpus_expected_cases"], p["case_count"])
        self.assertTrue(p["bitwise_driver_repeat_same_toolchain"])
        self.assertTrue(p["python_repeat_semantic_exact"])
        self.assertEqual(p["ledger_replay"]["status"], "PASS")
        nc = p["negative_controls_detected"]
        for key in ("missing_part", "wrong_inertia", "wrong_com", "wrong_mass", "wrong_status",
                    "wrong_child_id", "wrong_temperature", "wrong_internal_energy", "wrong_local_material_swap"):
            self.assertTrue(nc.get(key), key)
        # Worst parity error record has actual absolute error and tolerance.
        worst = p["worst_parity_errors_vs_tolerance"]
        self.assertTrue(worst and worst[0]["tolerance"] > 0 and worst[0]["ratio"] <= 1.0)

    def test_benchmark_evidence_and_raw_protocol(self) -> None:
        e = self.evidence
        b = e["benchmark"]
        self.assertEqual(b["status"], "MEASURED")
        self.assertEqual(b["UE_SPEEDUP"], "NOT_MEASURED")
        fixtures = {f["fixture"]: f for f in b["fixtures"]}
        for name in ("prism_4_sides", "prism_16_sides", "prism_64_sides", "piecewise_regions_16", "sequential_two_cuts_16"):
            self.assertIn(name, fixtures)
            self.assertTrue(fixtures[name]["python_correct"])
            self.assertTrue(fixtures[name]["cpp_correct"])
            self.assertGreater(fixtures[name]["python_median_ms"], 0)
            self.assertGreater(fixtures[name]["cpp_median_ms"], 0)
            self.assertGreater(fixtures[name]["cpp_p95_ms"], 0)
        raw = json.loads((ROOT / "Evidence/matter-separation-core-benchmark-raw.json").read_text(encoding="utf-8"))
        self.assertEqual(raw["status"], "MEASURED")
        self.assertEqual(raw["gate"], "SPF-MATTER-SEPARATION-CORE-PORT-1")
        self.assertEqual(raw["protocol"]["warmup_per_fixture"], 5)
        self.assertEqual(raw["protocol"]["repetitions_per_fixture"], 30)
        for item in raw["python_raw"]:
            self.assertEqual(len(item["raw_core_ms"]), 30)
        for item in raw["cpp_raw"]:
            self.assertEqual(len(item["raw_core_ms"]), 30)
        self.assertEqual(len(raw["full_path_json_io"]), 5)
        self.assertFalse(raw["environment"]["ue_runtime_measured"])
        self.assertEqual(raw["environment"]["UE_SPEEDUP"], "NOT_MEASURED")

    def test_acceptance_matrix_historical_mapping_and_exact_ids(self) -> None:
        e = self.evidence
        ids = [m["id"] for m in e["acceptance_matrix"]]
        self.assertEqual(len(ids), 11)
        for letter in "ABCDEFGHIJK":
            self.assertTrue(any(x.startswith(letter + "_") for x in ids), letter)
        self.assertTrue(all(m["passed"] for m in e["acceptance_matrix"]))
        for m in e["acceptance_matrix"]:
            self.assertTrue(m["historical_matrix_ref"])
            self.assertTrue(m["evidence"])
        # Proposal/child IDs exact parity checked; spot-check cube central deterministic ID against known reference value.
        cube = make_box(0, 1, 0, 1, 0, 1)
        water = {"material_id": "Water", "phase": "Liquid", "density_kg_m3": 1000.0, "temperature_K": 300.0,
                 "specific_internal_energy_J_per_kg": 100.0, "specific_charge_C_per_kg": 0.002}
        snap = {"schema_version": "1.0", "body_id": "cube", "snapshot_id": "cube_snap", "origin_m": [0, 0, 0],
                "geometry": cube, "state": {"homogeneous": water}, "linear_velocity_m_s": [0.2, -0.1, 0.05],
                "angular_velocity_rad_s": [0.1, 0.2, -0.15], "lineage": []}
        op = {"operation_id": "central", "plane": {"point_m": [0.5, 0, 0], "normal": [1, 0, 0]}}
        py = compute_cut(snap, op)
        req = {"case_id": "spot", "mode": "cut", "snapshot": snap, "operation": op, "known_materials": ["Water", "Copper"]}
        proc = subprocess.run([str(ROOT / "Core/bin/spf-matter-separation-driver.exe")],
                              input=(json.dumps(req, separators=(",", ":")) + "\n").encode("utf-8"),
                              capture_output=True, timeout=60)
        self.assertEqual(proc.returncode, 0)
        cpp = json.loads(proc.stdout.decode("utf-8").splitlines()[0])
        self.assertEqual(cpp["status"], "PARTITION_OK")
        self.assertEqual(cpp["proposal_id"], py["proposal_id"])
        self.assertEqual(cpp["ledger"]["child_ids"], py["ledger"]["child_ids"])
        for pyp, cpp_part in zip(py["parts"], cpp["parts"]):
            self.assertEqual(cpp_part["child_id"], pyp["child_id"])
            self.assertAlmostEqual(cpp_part["volume_m3"], pyp["volume_m3"], places=12)
            self.assertAlmostEqual(cpp_part["mass_kg"], pyp["mass_kg"], places=9)

    def test_preserved_statuses_read_only_and_uniform_patch_report(self) -> None:
        e = self.evidence
        ps = e["preserved_statuses"]
        self.assertEqual(ps["MATTER_SEPARATION_REFERENCE"], "VERIFIED")
        self.assertEqual(ps["PHYSICAL_CUTTING_LAW"], "NOT_MODELED")
        self.assertEqual(ps["GENERAL_MESH_BACKEND"], "EXPERIMENTAL")
        self.assertEqual(ps["PRODUCTION_INTEGRATION"], "NOT_STARTED_OFF")
        self.assertEqual(ps["PRODUCTION_SPH_STEPPING"], "OFF")
        self.assertEqual(ps["MIXED_RESOLUTION_SUPPORT"], "MIXED_RESOLUTION_UNSUPPORTED")
        self.assertEqual(ps["UE_SPEEDUP"], "NOT_MEASURED")
        self.assertEqual(ps["ACTUATOR_GRANT"], "NONE_IN_THIS_GATE")
        self.assertFalse(ps["automatic_actuator"])
        self.assertEqual(ps["SAR_migration"], "PARTIAL")
        self.assertFalse(ps["SAR_SCHEMA_MATCH"])
        self.assertTrue(e["workspace_read_only_audit_after"]["Game"]["read_only"])
        self.assertTrue(e["workspace_read_only_audit_after"]["SAR"]["read_only"])
        self.assertFalse(e["workspace_read_only_audit_after"]["Game"]["spf_modified"])
        self.assertFalse(e["workspace_read_only_audit_after"]["SAR"]["spf_modified"])
        uniform = e["pins_preflight"]["previous_uniform_patch_gate"]
        self.assertTrue(uniform["commit"])
        self.assertEqual(uniform["UNIFORM_PATCH_REFERENCE_POLICY"], "VERIFIED")
        self.assertEqual(uniform["MIXED_RESOLUTION_SUPPORT"], "MIXED_RESOLUTION_UNSUPPORTED")
        self.assertEqual(uniform["PRODUCTION_INTEGRATION"], "NOT_STARTED_OFF")
        self.assertEqual(uniform["PRODUCTION_SPH_STEPPING"], "OFF")
        self.assertEqual(uniform["ACTUATOR_GRANT"], "NONE_IN_THIS_GATE")
        self.assertFalse(uniform["automatic_actuator"])
        self.assertIn("Reference policy only", uniform["limits"][0])


if __name__ == "__main__":
    unittest.main()
