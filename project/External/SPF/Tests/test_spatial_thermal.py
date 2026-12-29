from __future__ import annotations
import hashlib, json, math, subprocess, sys, tempfile, unittest
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))
from spf.spatial_thermal import ThermalGraphState, simulate_conduction, split_cell_conservative  # noqa: E402
from spf.spatial_thermal_suite import run_spatial_thermal_suite, _slab  # noqa: E402
from spf.experiments import run_allowlisted_test  # noqa: E402


class SpatialThermalTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.spec_path = ROOT / "Data/Reference/spf_spatial_thermal_conduction_spec.json"
        cls.evidence_path = ROOT / "Evidence/spf-spatial-thermal-conduction-1.json"
        cls.bench_path = ROOT / "Evidence/spf-spatial-thermal-conduction-benchmark-raw.json"
        cls.corpus_path = ROOT / "Evidence/spf-spatial-thermal-conduction-corpus.json"
        cls.spec = json.loads(cls.spec_path.read_text(encoding="utf-8"))
        cls.evidence = json.loads(cls.evidence_path.read_text(encoding="utf-8")) if cls.evidence_path.exists() else {}
        cls.live = run_spatial_thermal_suite()

    def test_predeclared_spec_scope(self):
        s = self.spec
        self.assertEqual(s["gate"], "SPF-SPATIAL-THERMAL-CONDUCTION-1")
        self.assertTrue(s["created_before_implementation"])
        self.assertEqual(s["change_log"], [])
        self.assertEqual(s["baseline_commit"], "d737d47a310926d629fcc4bb116c65addcd1e052")
        self.assertEqual(s["seeded_corpus"]["seed"], 20261230)
        self.assertEqual(len(s["acceptance_matrix"]), 16)
        self.assertEqual(hashlib.sha256(self.spec_path.read_bytes()).hexdigest(), self.live["spec_sha256"])
        self.assertEqual(s["preserved_flags"]["MIXED_RESOLUTION_SUPPORT"], "MIXED_RESOLUTION_UNSUPPORTED")

    def test_reference_conduction_ledger_phase_and_refusals(self):
        r = simulate_conduction(_slab(2, 300.0, 400.0, 10.0, 10.0, 1))
        self.assertTrue(r["ok"])
        self.assertAlmostEqual(r["final_temperature_K"][0], 310.0, places=9)
        self.assertAlmostEqual(r["final_temperature_K"][1], 390.0, places=9)
        self.assertAlmostEqual(r["total_internal_energy_J"], r["initial_total_internal_energy_J"], places=8)
        self.assertAlmostEqual(r["energy_residual_J"], 0.0, places=9)
        self.assertEqual(r["compensation_J"], 0.0)
        flux = simulate_conduction({"graph_type": "1d_slab", "cells": [_slab(1)["cells"][0]], "edges": [],
                                    "boundary_conditions": [{"type": "flux", "cell": 0, "heat_flux_W_per_m2": 100.0, "area_m2": 1.0}],
                                    "steps": 1, "dt_s": 10.0})
        self.assertTrue(flux["ok"])
        self.assertAlmostEqual(flux["final_temperature_K"][0], 301.0, places=9)
        self.assertAlmostEqual(flux["external_reservoir_energy_change_J"], -1000.0, places=9)
        # phase plateau Water
        w = {"graph_type": "1d_slab", "cells": [{"mass_kg": 0.001, "volume_m3": 1e-6, "material_id": "Water",
              "initial_temperature_K": 273.0, "thermal_conductivity_W_per_m_K": 0.6, "valid_temperature_range_K": [250.0, 400.0]}],
             "edges": [], "boundary_conditions": [{"type": "flux", "cell": 0, "heat_flux_W_per_m2": 100.0, "area_m2": 1.0}],
             "steps": 1, "dt_s": 1.0}
        rw = simulate_conduction(w)
        self.assertTrue(rw["ok"])
        self.assertAlmostEqual(rw["final_temperature_K"][0], 273.0, places=2)
        self.assertLess(rw["final_solid_fraction"][0], 1.0)
        self.assertAlmostEqual(rw["delta_total_internal_energy_J"], 100.0, places=1)
        self.assertEqual(simulate_conduction({**_slab(2), "graph_type": "spatial_fem"})["status"], "REFUSED_UNSUPPORTED_GRAPH_TYPE")
        bad = _slab(2); bad["cells"][0].pop("thermal_conductivity_W_per_m_K", None)
        bad["edges"] = [{"i": 0, "j": 1, "area_m2": 0.01, "length_i_m": 0.1, "length_j_m": 0.1}]
        self.assertEqual(simulate_conduction(bad)["status"], "REFUSED_THERMAL_CONDUCTIVITY_UNKNOWN")
        self.assertEqual(simulate_conduction({**_slab(2), "steps": 0})["status"], "REFUSED_BUDGET_EXCEEDED")

    def test_state_journal_topology_rollback_and_split_guard(self):
        p = _slab(2, 300.0, 400.0, 10.0, 1.0, 1)
        s = ThermalGraphState(p)
        a = s.step("a", 1.0); snap = s.state_dict()
        self.assertTrue(a["ok"])
        self.assertTrue(s.step("a", 1.0)["idempotent_replay"])
        self.assertEqual(s.step("a", 2.0)["status"], "REFUSED_REQUEST_ID_CONFLICT")
        self.assertEqual(s.step("b", 1.0, expected_revision=1)["status"], "REFUSED_STALE_REVISION")
        self.assertEqual(s.state_dict(), snap)
        self.assertEqual(s.set_topology([{"i": 0, "j": 5, "G_W_per_K": 1.0}], [], expected_revision=s.revision)["status"], "REFUSED_UNKNOWN_CELL")
        self.assertEqual(s.state_dict(), snap)
        self.assertEqual(s.set_topology([{"i": 0, "j": 1, "G_W_per_K": 20.0}], [], expected_revision=s.revision)["status"], "OK")
        self.assertEqual(s.revision, 3)
        parent = {"volume_m3": 1.0, "mass_kg": 2.0, "internal_energy_J": 600.0, "temperature_K": 300.0, "material_id": "Copper"}
        sp = split_cell_conservative(parent, [{"volume_m3": 0.4, "temperature_K": 300.0, "material_id": "Copper"},
                                              {"volume_m3": 0.6, "temperature_K": 300.0, "material_id": "Copper"}])
        self.assertTrue(sp["ok"])
        self.assertAlmostEqual(sum(c["mass_kg"] for c in sp["children"]), 2.0, places=12)
        self.assertAlmostEqual(sum(c["internal_energy_J"] for c in sp["children"]), 600.0, places=9)
        self.assertEqual(split_cell_conservative(parent, [{"volume_m3": 0.4, "temperature_K": 310.0, "material_id": "Copper"},
                                                          {"volume_m3": 0.6, "temperature_K": 300.0, "material_id": "Copper"}])["status"],
                         "REFUSED_HETEROGENEOUS_SPLIT_NOT_SUPPORTED")

    def test_live_suite_parity_capability_and_negative_controls(self):
        l = self.live
        self.assertEqual(l["status"], "VERIFIED", [k for k, v in l["checks"].items() if not v])
        p = l["parity"]
        self.assertEqual(p["status"], "PASS")
        self.assertEqual((p["case_count"], p["valid_cases"], p["refusal_cases"], p["mismatch_count"]), (52, 40, 12, 0))
        self.assertGreater(p["numeric_checks"], 500)
        self.assertLessEqual(p["max_error_to_tolerance_ratio"], 1.0)
        self.assertEqual(l["SPATIAL_THERMAL_CONDUCTION_REFERENCE"], "VERIFIED_SCOPED")
        self.assertEqual(l["SPATIAL_THERMAL_CONDUCTION_NATIVE_PARITY"], "VERIFIED_SCOPED")
        self.assertEqual(l["THERMAL_GRAPH_STATE_JOURNAL"], "VERIFIED_SCOPED_PYTHON")
        self.assertEqual(l["THERMAL_GRAPH_NATIVE_TRANSACTION_PARITY"], "NOT_CLAIMED")
        self.assertTrue(all(l["analytic"]["values"]["A15_negative_checks"].values()))

    def test_evidence_benchmark_native_sanitizer_preserved(self):
        e = self.evidence
        self.assertTrue(e, "Gate A evidence missing")
        self.assertEqual(e["gate"], "SPF-SPATIAL-THERMAL-CONDUCTION-1")
        self.assertEqual(e["status"], "VERIFIED")
        self.assertEqual(e["baseline_commit_expected"], "d737d47a310926d629fcc4bb116c65addcd1e052")
        self.assertEqual(e["predeclared_spec"]["change_log"], [])
        self.assertTrue(all(x["passed"] for x in e["acceptance_matrix"]))
        self.assertTrue(all(e["checks"].values()))
        self.assertEqual(e["parity"]["mismatch_count"], 0)
        self.assertTrue(e["native_build"]["release_tests"]["passed"])
        self.assertTrue(e["native_build"]["debug_tests"]["passed"])
        self.assertEqual(e["native_build"]["release_tests"]["pass_count"], e["native_build"]["debug_tests"]["pass_count"])
        self.assertGreaterEqual(e["native_build"]["release_tests"]["pass_count"], 26)
        self.assertIn(e["sanitizer_attempts"]["asan"]["status"], ("PASS", "NOT_RUN"))
        self.assertIn(e["sanitizer_attempts"]["ubsan"]["status"], ("PASS", "NOT_RUN"))
        self.assertEqual(e["SPATIAL_THERMAL_CONDUCTION_REFERENCE"], "VERIFIED_SCOPED")
        self.assertEqual(e["SPATIAL_THERMAL_CONDUCTION_NATIVE_PARITY"], "VERIFIED_SCOPED")
        self.assertEqual(e["THERMAL_GRAPH_STATE_JOURNAL"], "VERIFIED_SCOPED_PYTHON")
        raw = json.loads(self.bench_path.read_text(encoding="utf-8"))
        self.assertEqual(raw["gate"], "SPF-SPATIAL-THERMAL-CONDUCTION-1")
        self.assertEqual(raw["protocol"]["warmup"], 5)
        self.assertEqual(raw["protocol"]["repeats"], 30)
        self.assertEqual(raw["ue_speedup"], "NOT_MEASURED")
        for k in ("thermal_assembly_validation_10000_cells", "thermal_step_active_10000_cells",
                  "thermal_step_idle_equilibrium_10000_cells", "thermal_mapping_verified_copper_100_cells"):
            self.assertIn(k, raw["native_in_process"]["cases"])
        self.assertIn("cli_thermal_graph_subprocess_1_protocol", raw["cli_subprocess"]["cases"])
        for section in ("native_in_process", "python_stage", "cli_subprocess"):
            for item in raw[section]["cases"].values():
                self.assertTrue(item["valid"]); self.assertTrue(item["deterministic_repeat_exact"])
                self.assertEqual(len(item["raw_ms"]), 30); self.assertGreater(item["median_ms"], 0.0)
                self.assertIn("memory_metric_label", item)
        corpus = json.loads(self.corpus_path.read_text(encoding="utf-8"))
        self.assertEqual(corpus["seed"], 20261230)
        self.assertEqual(len(corpus["cases"]), 52)
        ps = e["preserved_statuses"]
        self.assertEqual(ps["MIXED_RESOLUTION_SUPPORT"], "MIXED_RESOLUTION_UNSUPPORTED")
        self.assertEqual(ps["PHYSICAL_CUTTING_LAW"], "NOT_MODELED")
        self.assertFalse(ps["automatic_actuator"])
        self.assertTrue(e["historical_evidence_manifest"]["preexisting_tracked_evidence_unchanged"])
        self.assertEqual(e["archive_reproducibility"]["status"], "PASS")

    def test_allowlisted_cli_mcp_and_subprocess(self):
        res = run_allowlisted_test("spatial_thermal_conduction")
        self.assertEqual(res["status"], "OK")
        self.assertTrue(res["passed"], res)
        c = res["checks"][0]
        self.assertEqual(c["status"], "VERIFIED")
        self.assertEqual(c["SPATIAL_THERMAL_CONDUCTION_REFERENCE"], "VERIFIED_SCOPED")
        self.assertIn("spatial_thermal_conduction", (ROOT / "MCP/Server/server.py").read_text(encoding="utf-8"))
        with tempfile.TemporaryDirectory() as td:
            p = Path(td) / "p.json"; p.write_text(json.dumps(_slab(2)), encoding="utf-8")
            cp = subprocess.run([sys.executable, "-X", "utf8", str(ROOT / "CLI/spf.py"), "--compact",
                                 "thermal-graph-simulate", "--protocol-file", str(p)],
                                stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", timeout=60)
            self.assertEqual(cp.returncode, 0, cp.stderr)
            self.assertTrue(json.loads(cp.stdout)["ok"])


if __name__ == "__main__": unittest.main()
