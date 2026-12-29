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

from spf.experiments import run_allowlisted_test  # noqa: E402
from spf.magnetostatics import (  # noqa: E402
    MU0_H_PER_M,
    MagnetostaticModel,
    boris_uniform_field_test,
    effective_polarizability_sphere,
    induced_dipole_in_source_field,
    inductance_convention,
    loop_field_at,
    magnetic_state_transfer_probe,
    make_circular_loop,
    material_response_fixture,
    mutual_induced_response,
    rotation_z,
    uniform_field_torque_energy,
    validate_dipoles,
)
from spf.magnetostatics_suite import run_magnetostatic_suite  # noqa: E402


def _dip(did, pos, moment, R=None, size=0.0):
    return {"id": did, "position_m": list(pos), "moment_body_A_m2": list(moment),
            "orientation_matrix": R or [[1, 0, 0], [0, 1, 0], [0, 0, 1]], "characteristic_size_m": size}


class MagnetostaticsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.spec_path = ROOT / "Data/Reference/spf_magnetostatic_reference_spec.json"
        cls.evidence_path = ROOT / "Evidence/spf-magnetostatic-reference-1.json"
        cls.bench_path = ROOT / "Evidence/spf-magnetostatic-benchmark-raw.json"
        cls.corpus_path = ROOT / "Evidence/spf-magnetostatic-corpus.json"
        cls.spec = json.loads(cls.spec_path.read_text(encoding="utf-8"))
        cls.evidence = json.loads(cls.evidence_path.read_text(encoding="utf-8")) if cls.evidence_path.exists() else {}
        cls.live = run_magnetostatic_suite()

    def test_predeclared_spec_units_signs_tolerances(self) -> None:
        s = self.spec
        self.assertEqual(s["gate"], "SPF-MAGNETOSTATIC-REFERENCE-1")
        self.assertTrue(s["created_before_implementation"])
        self.assertEqual(s["change_log"], [])
        self.assertEqual(s["baseline_commit"], "91db8fe92db5d5fcd39862dc76ef542a4a9e359e")
        self.assertIn("A m^2", s["units"]["magnetic_moment_m"])
        self.assertIn("T =", s["units"]["magnetic_flux_density_B"])
        self.assertIn("mu0 = 4*pi*1e-7", s["conventions"]["vacuum_permeability"])
        self.assertIn("m_ind = alpha_m H_ext", s["conventions"]["induced_dipole"])
        self.assertIn("held-current", s["conventions"]["source_accounting"])
        self.assertIn("REFUSED_INSIDE_WIRE_OR_SINGULAR", s["refusal_codes"])
        self.assertIn("REFUSED_NONLINEAR_HYSTERESIS_UNSUPPORTED", s["refusal_codes"])
        self.assertEqual(len(s["acceptance_matrix"]), 18)
        self.assertEqual(s["seeded_corpus"]["seed"], 20261221)
        self.assertEqual(s["seeded_corpus"]["case_count"], 36)
        self.assertEqual(hashlib.sha256(self.spec_path.read_bytes()).hexdigest(), self.evidence["predeclared_spec"]["sha256"])

    def test_reference_basics_loop_induced_refusals(self) -> None:
        C = MU0_H_PER_M / (4.0 * math.pi)
        one = [_dip("a", [0, 0, 0], [0, 0, 1])]
        axial = [0, 0, 2]
        res = io = __import__("spf.magnetostatics", fromlist=["dipole_field_at"]).dipole_field_at(one, axial)
        self.assertTrue(res["ok"])
        self.assertAlmostEqual(res["value_T"][2], C * 2.0 / 8.0, places=20)
        eq = __import__("spf.magnetostatics", fromlist=["dipole_field_at"]).dipole_field_at(one, [2, 0, 0])
        self.assertAlmostEqual(eq["value_T"][2], -C / 8.0, places=20)
        # near-field, far-field validity, invalid rotation, nonfinite
        self.assertEqual(__import__("spf.magnetostatics", fromlist=["dipole_field_at"]).dipole_field_at(one, [0, 0, 0])["status"], "REFUSED_NEAR_FIELD_OR_COINCIDENT")
        self.assertEqual(__import__("spf.magnetostatics", fromlist=["dipole_field_at"]).dipole_field_at([_dip("f", [0, 0, 0], [0, 0, 1], size=0.1)], [0, 0, 0.4])["status"], "REFUSED_NEAR_FIELD_DIPOLE_VALIDITY")
        bad = _dip("b", [0, 0, 0], [0, 0, 1])
        bad["orientation_matrix"] = [[2, 0, 0], [0, 1, 0], [0, 0, 1]]
        self.assertTrue(validate_dipoles([bad])[1].startswith("REFUSED_INVALID_ROTATION"))
        self.assertEqual(__import__("spf.magnetostatics", fromlist=["dipole_field_at"]).dipole_field_at([_dip("a", [0, 0, 0], [float("nan"), 0, 0])], [0, 0, 2])["status"], "REFUSED_NONFINITE")
        # body frame rotation: body +x rotated 90deg about z -> world +y
        rot = _dip("r", [0, 0, 0], [1, 0, 0], rotation_z(math.pi / 2.0))
        res_rot = __import__("spf.magnetostatics", fromlist=["dipole_field_at"]).dipole_field_at([rot], [0, 2, 0])
        self.assertTrue(res_rot["ok"])
        self.assertAlmostEqual(res_rot["value_T"][1], C * 2.0 / 8.0, places=20)
        # loop on-axis and wire refusal
        built = make_circular_loop(1.0, 128, [0, 0, 0], [0, 0, 1], 2.0)
        self.assertTrue(built["ok"])
        loop = built["loop"]
        Bl = loop_field_at([loop], [0, 0, 2.0])
        exact = MU0_H_PER_M * 2.0 / (2.0 * (1.0 + 4.0) ** 1.5)
        self.assertTrue(Bl["ok"])
        self.assertLessEqual(abs(Bl["value_T"][2] - exact) / exact, 2e-3)
        self.assertEqual(loop_field_at([loop], [1.0, 0.0, 0.0])["status"], "REFUSED_INSIDE_WIRE_OR_SINGULAR")
        self.assertEqual(loop_field_at([loop], [0, 0, 2], wire_radius_m=0.0)["status"], "REFUSED_INVALID_WIRE_RADIUS")
        # uniform field torque/energy
        uf = uniform_field_torque_energy(_dip("u", [0, 0, 0], [1, 0, 0]), [0, 0, 1])
        self.assertTrue(uf["ok"])
        self.assertEqual(uf["torque_Nm"], [0.0, -1.0, 0.0])
        self.assertAlmostEqual(uf["energy_J"], 0.0, places=15)
        self.assertEqual(uf["compensation_J"], 0.0)
        # induced weak linear and refusals
        pol = effective_polarizability_sphere(0.1, 0.01)
        self.assertTrue(pol["ok"])
        vol = 4.0 / 3.0 * math.pi * 0.1 ** 3
        self.assertAlmostEqual(pol["effective_polarizability_m3"], vol * 0.01 / (1.0 + (1.0 / 3.0) * 0.01), places=15)
        src_big = _dip("s", [0, 0, 0], [0, 0, 1.0e6])
        ind = induced_dipole_in_source_field(pol["effective_polarizability_m3"], src_big, [0, 0, 3], max_abs_H_Am=1e9)
        self.assertTrue(ind["ok"])
        self.assertGreater(ind["induced_moment_A_m2"][2], 0.0)
        self.assertLess(ind["force_N"][2], 0.0)
        self.assertLess(ind["energy_J"], 0.0)
        self.assertEqual(effective_polarizability_sphere(0.1, 0.2)["status"], "REFUSED_OUT_OF_WEAK_LINEAR_REGIME")
        self.assertEqual(material_response_fixture({"kind": "FERROMAGNETIC_HYSTERETIC"}, src_big, [0, 0, 3])["status"], "REFUSED_NONLINEAR_HYSTERESIS_UNSUPPORTED")
        self.assertEqual(material_response_fixture({"kind": "NONMAGNETIC", "volume_susceptibility": 0.0, "radius_m": 0.1}, src_big, [0, 0, 3])["force_N"], [0.0, 0.0, 0.0])
        self.assertEqual(mutual_induced_response()["status"], "REFUSED_MUTUAL_INDUCED_MOMENTS_UNSUPPORTED")
        # inductance source accounting
        indc = inductance_convention(2.0, 3.0, 0.5)
        self.assertTrue(indc["ok"] and indc["held_current_balance_ok"] and indc["held_flux_balance_ok"])
        self.assertFalse(indc["free_energy_from_field_switching"])
        # geometry transfer refusal and optional Boris
        self.assertEqual(magnetic_state_transfer_probe({"magnetization_A_per_m": [0, 0, 1]})["status"], "REFUSED_MAGNETIC_STATE_TRANSFER_UNSUPPORTED")
        T = 2.0 * math.pi
        br = boris_uniform_field_test(1.0, 1.0, [1000.0, 0, 0], [0, 0, 1.0], T / 128, 128)
        self.assertTrue(br["ok"])
        self.assertLessEqual(br["max_relative_kinetic_energy_drift"], 1e-12)
        self.assertAlmostEqual(br["analytic_gyro_radius_m"], 1000.0, places=9)
        self.assertAlmostEqual(br["analytic_gyro_period_s"], T, places=9)
        # stale revision
        m = MagnetostaticModel(one, revision=4)
        self.assertEqual(m.dipole_field_at([0, 0, 2], expected_revision=3)["status"], "REFUSED_STALE_REVISION")
        self.assertTrue(m.dipole_field_at([0, 0, 2], expected_revision=4)["ok"])

    def test_live_suite_and_cpp_parity(self) -> None:
        live = self.live
        self.assertEqual(live["status"], "VERIFIED", [k for k, v in live["checks"].items() if not v])
        self.assertTrue(all(live["checks"].values()))
        self.assertTrue(all(x["passed"] for x in live["acceptance_matrix"]))
        p = live["parity"]
        self.assertEqual(p["status"], "PASS")
        self.assertEqual(p["case_count"], 36)
        self.assertEqual(p["valid_cases"] + p["refusal_cases"], 36)
        self.assertEqual(p["mismatch_count"], 0)
        self.assertEqual(p["refusal_matches"], p["refusal_cases"])
        self.assertGreater(p["numeric_checks"], 250)
        self.assertLessEqual(p["max_error_to_tolerance_ratio"], 1.0)
        self.assertTrue(p["python_repeat_semantic_exact"])
        self.assertTrue(p["cpp_driver_repeat_semantic_exact"])
        self.assertTrue(all(live["negative_controls"].values()))
        cm = live["capability_matrix"]
        self.assertEqual(cm["finite_permanent_magnets"], "NOT_IMPLEMENTED")
        self.assertEqual(cm["magpylib_external_comparison"], "NOT_RUN_NOT_INSTALLED")
        self.assertEqual(cm["mutual_induced_moments"], "UNSUPPORTED_REFUSED")
        self.assertIn("PYTHON_REFERENCE_ONLY_OPTIONAL", cm["boris_lorentz_uniform_test_particle"])
        self.assertEqual(live["REFERENCE_VERIFIED_SCOPED"], "VERIFIED")
        self.assertEqual(live["NATIVE_PARITY_VERIFIED_SCOPED"], "VERIFIED")

    def test_evidence_acceptance_benchmark_and_preserved_statuses(self) -> None:
        e = self.evidence
        self.assertEqual(e["gate"], "SPF-MAGNETOSTATIC-REFERENCE-1")
        self.assertEqual(e["status"], "VERIFIED")
        self.assertEqual(e["baseline_commit_expected"], "91db8fe92db5d5fcd39862dc76ef542a4a9e359e")
        anc = subprocess.run(["git", "-C", str(ROOT), "merge-base", "--is-ancestor",
                              "91db8fe92db5d5fcd39862dc76ef542a4a9e359e", "HEAD"],
                             stdin=subprocess.DEVNULL, capture_output=True, check=False)
        self.assertEqual(anc.returncode, 0)
        self.assertEqual(e["predeclared_spec"]["change_log"], [])
        self.assertEqual(len(e["acceptance_matrix"]), 18)
        self.assertTrue(all(x["passed"] for x in e["acceptance_matrix"]))
        self.assertTrue(all(e["checks"].values()))
        self.assertEqual(e["parity"]["mismatch_count"], 0)
        self.assertTrue(all(e["negative_controls"].values()))
        raw = json.loads(self.bench_path.read_text(encoding="utf-8"))
        self.assertEqual(raw["gate"], "SPF-MAGNETOSTATIC-REFERENCE-1")
        self.assertEqual(raw["protocol"]["warmup"], 2)
        self.assertEqual(raw["protocol"]["repeats"], 5)
        self.assertEqual(raw["ue_speedup"], "NOT_MEASURED")
        for key in ("dipole_pair_energy_forces_N_16", "dipole_pair_energy_forces_N_64",
                    "dipole_pair_energy_forces_N_128", "loop_field_segments_16",
                    "loop_field_segments_64", "loop_field_segments_128", "induced_force_single_dipole"):
            item = raw["measurements"][key]
            self.assertEqual(len(item["raw_ms"]), 5)
            self.assertGreater(item["median_ms"], 0.0)
            self.assertGreater(item["p95_ms"], 0.0)
            self.assertGreaterEqual(item["max_ms"], item["median_ms"])
        self.assertGreater(raw["measurements"]["dipole_pair_energy_forces_N_128"]["peak_python_tracemalloc_bytes"], 0)
        corpus = json.loads(self.corpus_path.read_text(encoding="utf-8"))
        self.assertEqual(corpus["seed"], 20261221)
        self.assertEqual(len(corpus["cases"]), 36)
        self.assertEqual(e["seeded_corpus"]["case_count"], 36)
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
        non_ferro = [x for x in e["analytic"]["values"]["catalog_audit"]["metals_promoted_to_ferromagnetic"]]
        self.assertEqual(non_ferro, [])

    def test_allowlisted_cli_mcp_suite_additive(self) -> None:
        res = run_allowlisted_test("magnetostatic_reference")
        self.assertEqual(res["status"], "OK")
        self.assertTrue(res["passed"], res)
        check = res["checks"][0]
        self.assertEqual(check["status"], "VERIFIED")
        self.assertEqual(check["REFERENCE_VERIFIED_SCOPED"], "VERIFIED")
        self.assertEqual(check["NATIVE_PARITY_VERIFIED_SCOPED"], "VERIFIED")
        self.assertEqual(check["capability_matrix"]["magpylib_external_comparison"], "NOT_RUN_NOT_INSTALLED")
        self.assertFalse(check["preserved_statuses"]["automatic_actuator"])
        self.assertIn("magnetostatic_reference", (ROOT / "MCP/Server/server.py").read_text(encoding="utf-8"))
        self.assertIn("magnetostatic_reference", (ROOT / "CLI/spf.py").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
