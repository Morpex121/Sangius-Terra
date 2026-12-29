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

from spf.electrostatics import (  # noqa: E402
    ElectrostaticModel,
    coulomb_constant,
    electric_field_at,
    force_on_source,
    forces_and_pair_energy,
    pair_energy,
    potential_at,
    work_by_field_isolated_pair,
    work_by_field_on_test_charge,
)
from spf.electrostatics_suite import run_electrostatic_suite  # noqa: E402
from spf.experiments import run_allowlisted_test  # noqa: E402


class ElectrostaticsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.spec_path = ROOT / "Data/Reference/spf_electrostatic_reference_spec.json"
        cls.evidence_path = ROOT / "Evidence/spf-electrostatic-reference-1.json"
        cls.bench_path = ROOT / "Evidence/spf-electrostatic-benchmark-raw.json"
        cls.corpus_path = ROOT / "Evidence/spf-electrostatic-corpus.json"
        cls.spec = json.loads(cls.spec_path.read_text(encoding="utf-8"))
        cls.evidence = json.loads(cls.evidence_path.read_text(encoding="utf-8")) if cls.evidence_path.exists() else {}
        cls.live = run_electrostatic_suite()

    def test_spec_predeclared_scope_units_and_guards(self) -> None:
        s = self.spec
        self.assertEqual(s["gate"], "SPF-ELECTROSTATIC-REFERENCE-1")
        self.assertTrue(s["created_before_implementation"])
        self.assertEqual(s["change_log"], [])
        self.assertEqual(s["baseline_commit"], "2e1223852a0838055bff9133cf60bbcff97e5e7b")
        self.assertIn("stationary point charges", s["scope"]["model"])
        self.assertIn("self-force", s["scope"]["self_terms"])
        self.assertEqual(s["conventions"]["potential_gauge"], "phi(|r|->infinity)=0; phi(r)=k q/|r-r_source| for each source, superposition")
        self.assertIn("epsilon0", s["conventions"]["coulomb_constant"])
        self.assertGreater(s["tolerances"]["abs_tol_default"], 0.0)
        self.assertGreater(s["tolerances"]["rel_tol_default"], 0.0)
        self.assertIn("REFUSED_NEAR_FIELD_OR_COINCIDENT", s["refusal_codes"])
        self.assertEqual(len(s["acceptance_matrix"]), 14)
        self.assertEqual(s["benchmark"]["sizes_N"], [16, 128, 512])
        self.assertEqual(s["seeded_corpus"]["seed"], 20261220)
        self.assertEqual(hashlib.sha256(self.spec_path.read_bytes()).hexdigest(), self.evidence["predeclared_spec"]["sha256"])

    def test_reference_analytic_basics_and_refusals(self) -> None:
        k = coulomb_constant(1.0)
        pair = [
            {"id": "a", "charge_C": 1.0, "position_m": [0.0, 0.0, 0.0]},
            {"id": "b", "charge_C": -1.0, "position_m": [1.0, 0.0, 0.0]},
        ]
        r = forces_and_pair_energy(pair)
        self.assertTrue(r["ok"])
        self.assertAlmostEqual(r["total_potential_energy_J"], -k, delta=1e-3)
        self.assertAlmostEqual(r["net_force_per_source_N"]["a"][0], k, delta=1e-3)
        self.assertAlmostEqual(r["net_force_per_source_N"]["b"][0], -k, delta=1e-3)
        self.assertEqual(r["self_terms"], "EXCLUDED")
        self.assertAlmostEqual(sum(r["net_force_per_source_N"]["a"]), k, delta=1e-3)
        self.assertEqual(sum(r["net_force_per_source_N"]["b"]), -k)
        # zero charge and no self terms
        alone = [{"id": "only", "charge_C": 5.0, "position_m": [0.0, 0.0, 0.0]}]
        self.assertEqual(force_on_source(alone, "only")["force_N"], [0.0, 0.0, 0.0])
        self.assertEqual(pair_energy(alone)["total_potential_energy_J"], 0.0)
        # near-field / coincidence refusal, no clipping
        for res in (
            potential_at(pair, [0.0, 0.0, 0.0]),
            potential_at(pair, [1.0 + 1e-7, 0.0, 0.0]),
            potential_at(pair, [0.0, 0.0, 0.0], near_field_radius_m=1e-6),
            potential_at([{"id": "a", "charge_C": 1.0, "position_m": [0, 0, 0]},
                          {"id": "b", "charge_C": 1.0, "position_m": [0, 0, 0]}], [5.0, 0.0, 0.0]),
        ):
            self.assertEqual(res["status"], "REFUSED_NEAR_FIELD_OR_COINCIDENT")
            self.assertNotIn("value_V", res)
        self.assertEqual(electric_field_at(pair, [0.0, 0.0, 0.0])["status"], "REFUSED_NEAR_FIELD_OR_COINCIDENT")
        # dielectric scaling and invalid
        u1 = pair_energy(pair, epsilon_r=1.0)["total_potential_energy_J"]
        u25 = pair_energy(pair, epsilon_r=2.5)["total_potential_energy_J"]
        self.assertAlmostEqual(u25 * 2.5, u1, delta=1e-3)
        self.assertEqual(pair_energy(pair, epsilon_r=0.0)["status"], "REFUSED_INVALID_EPSILON_R")
        self.assertEqual(pair_energy(pair, epsilon_r=-1.0)["status"], "REFUSED_INVALID_EPSILON_R")
        self.assertEqual(potential_at(pair, [2.0, 0.0, 0.0], epsilon_r=float("inf"))["status"], "REFUSED_INVALID_EPSILON_R")
        # nonfinite and budget
        self.assertEqual(potential_at(pair, [float("nan"), 0.0, 0.0])["status"], "REFUSED_NONFINITE")
        self.assertEqual(potential_at([{"id": "a", "charge_C": float("inf"), "position_m": [0, 0, 0]}],
                                      [1.0, 0.0, 0.0])["status"], "REFUSED_NONFINITE")
        many = [{"id": f"s{i}", "charge_C": 1.0, "position_m": [float(i), 0.0, 0.0]} for i in range(4)]
        self.assertEqual(pair_energy(many, max_sources=3)["status"], "REFUSED_BUDGET_EXCEEDED")
        # work and isolated pair accounting
        w = work_by_field_on_test_charge([{"id": "a", "charge_C": 1.0, "position_m": [0, 0, 0]}],
                                         0.5, [2.0, 0.0, 0.0], [4.0, 0.0, 0.0])
        iso = work_by_field_isolated_pair(0.5, 1.0, 2.0, 4.0)
        self.assertTrue(w["ok"] and iso["ok"])
        self.assertAlmostEqual(w["work_by_field_J"], iso["work_by_field_J"], places=12)
        self.assertAlmostEqual(w["work_by_external_agent_J"], -w["work_by_field_J"], places=12)
        self.assertFalse(w["energy_accounting"]["closed_system"])
        self.assertTrue(iso["energy_accounting"]["closed_system"])
        self.assertEqual(w["energy_accounting"]["compensation_J"], 0.0)
        # stale revision
        model = ElectrostaticModel(pair, revision=4)
        self.assertEqual(model.potential_at([2.0, 0.0, 0.0], expected_revision=3)["status"], "REFUSED_STALE_REVISION")
        self.assertTrue(model.potential_at([2.0, 0.0, 0.0], expected_revision=4)["ok"])

    def test_live_suite_and_cpp_differential_parity(self) -> None:
        live = self.live
        self.assertEqual(live["status"], "VERIFIED", [k for k, v in live["checks"].items() if not v])
        self.assertTrue(all(live["checks"].values()))
        self.assertTrue(all(x["passed"] for x in live["acceptance_matrix"]))
        p = live["parity"]
        self.assertEqual(p["status"], "PASS")
        self.assertEqual(p["case_count"], 40)
        self.assertEqual(p["valid_cases"] + p["refusal_cases"], 40)
        self.assertEqual(p["mismatch_count"], 0)
        self.assertEqual(p["refusal_matches"], p["refusal_cases"])
        self.assertGreater(p["numeric_checks"], 100)
        self.assertLessEqual(p["max_error_to_tolerance_ratio"], 1.0)
        self.assertTrue(p["python_repeat_semantic_exact"])
        self.assertTrue(p["cpp_driver_repeat_bitwise_text"])
        self.assertTrue(all(live["negative_controls"].values()))
        self.assertEqual(live["REFERENCE_VERIFIED_SCOPED"], "VERIFIED")
        self.assertEqual(live["NATIVE_PARITY_VERIFIED_SCOPED"], "VERIFIED")

    def test_evidence_acceptance_benchmark_and_preserved_statuses(self) -> None:
        e = self.evidence
        self.assertEqual(e["gate"], "SPF-ELECTROSTATIC-REFERENCE-1")
        self.assertEqual(e["status"], "VERIFIED")
        self.assertEqual(e["baseline_commit_expected"], "2e1223852a0838055bff9133cf60bbcff97e5e7b")
        anc = subprocess.run(["git", "-C", str(ROOT), "merge-base", "--is-ancestor",
                              "2e1223852a0838055bff9133cf60bbcff97e5e7b", "HEAD"],
                             stdin=subprocess.DEVNULL, capture_output=True, check=False)
        self.assertEqual(anc.returncode, 0)
        self.assertEqual(e["predeclared_spec"]["change_log"], [])
        self.assertEqual(len(e["acceptance_matrix"]), 14)
        self.assertTrue(all(x["passed"] for x in e["acceptance_matrix"]))
        self.assertTrue(all(e["checks"].values()))
        self.assertEqual(e["parity"]["mismatch_count"], 0)
        self.assertTrue(all(e["negative_controls"].values()))
        raw = json.loads(self.bench_path.read_text(encoding="utf-8"))
        self.assertEqual(raw["gate"], "SPF-ELECTROSTATIC-REFERENCE-1")
        self.assertEqual(raw["protocol"], {"sizes_N": [16, 128, 512], "warmup_per_size": 2, "repeats_per_size": 5})
        self.assertEqual(raw["ue_speedup"], "NOT_MEASURED")
        for n in ("16", "128", "512"):
            meas = raw["measurements"][n]
            self.assertEqual(meas["N"], int(n))
            for op in ("potential_and_field_queries_at_N_points", "pair_energy_O_N2", "net_force_all_charges_O_N2"):
                item = meas["operations"][op]
                self.assertEqual(len(item["raw_ms"]), 5)
                self.assertGreater(item["median_ms"], 0.0)
                self.assertGreater(item["p95_ms"], 0.0)
                self.assertGreaterEqual(item["max_ms"], item["median_ms"])
            self.assertGreater(meas["peak_python_tracemalloc_bytes_pair_energy_call"], 0)
        corpus = json.loads(self.corpus_path.read_text(encoding="utf-8"))
        self.assertEqual(corpus["seed"], 20261220)
        self.assertEqual(len(corpus["cases"]), 40)
        self.assertEqual(e["seeded_corpus"]["case_count"], 40)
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
        app = e["applicability"]
        self.assertEqual(app["self_terms"], "EXCLUDED")
        self.assertIn("conductors/surface charge redistribution", app["unsupported"])
        self.assertIn("radiation/electrodynamic retardation", app["unsupported"])

    def test_allowlisted_cli_mcp_suite_additive(self) -> None:
        res = run_allowlisted_test("electrostatic_reference")
        self.assertEqual(res["status"], "OK")
        self.assertTrue(res["passed"], res)
        check = res["checks"][0]
        self.assertEqual(check["status"], "VERIFIED")
        self.assertEqual(check["REFERENCE_VERIFIED_SCOPED"], "VERIFIED")
        self.assertEqual(check["NATIVE_PARITY_VERIFIED_SCOPED"], "VERIFIED")
        self.assertFalse(check["preserved_statuses"]["automatic_actuator"])
        self.assertIn("electrostatic_reference", (ROOT / "MCP/Server/server.py").read_text(encoding="utf-8"))
        self.assertIn("electrostatic_reference", (ROOT / "CLI/spf.py").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
