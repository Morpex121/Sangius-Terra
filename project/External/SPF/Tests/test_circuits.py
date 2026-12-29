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

from spf.circuits import (  # noqa: E402
    ConstantHeatCapacitySink,
    CoreThermalSink,
    CoupledElectrothermalState,
    conductor_resistance,
    linear_resistance_at_temperature,
    sever_element,
    solve_dc_circuit,
)
from spf.circuits_suite import run_circuit_suite  # noqa: E402
from spf.experiments import run_allowlisted_test, run_thermal  # noqa: E402


def _C(nodes, elements, revision=1, grounds=None):
    c = {"revision": revision, "nodes": nodes, "elements": elements}
    if grounds is not None:
        c["ground_nodes"] = grounds
    return c


def _E(kind, eid, a, b, val):
    return {"id": eid, "type": kind, "node_a": a, "node_b": b, "value": val}


class CircuitsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.spec_path = ROOT / "Data/Reference/spf_dc_circuit_electrothermal_spec.json"
        cls.evidence_path = ROOT / "Evidence/spf-dc-circuit-electrothermal-1.json"
        cls.bench_path = ROOT / "Evidence/spf-dc-circuit-benchmark-raw.json"
        cls.corpus_path = ROOT / "Evidence/spf-dc-circuit-corpus.json"
        cls.spec = json.loads(cls.spec_path.read_text(encoding="utf-8"))
        cls.evidence = json.loads(cls.evidence_path.read_text(encoding="utf-8")) if cls.evidence_path.exists() else {}
        cls.live = run_circuit_suite()

    def test_predeclared_spec_units_signs_tolerances(self) -> None:
        s = self.spec
        self.assertEqual(s["gate"], "SPF-DC-CIRCUIT-ELECTROTHERMAL-1")
        self.assertTrue(s["created_before_implementation"])
        self.assertEqual(s["change_log"], [])
        self.assertEqual(s["baseline_commit"], "8d181cd0975ca89f8368b0898fbaabb07354162c")
        self.assertIn("V_a - V_b = voltage_V", s["sign_conventions"]["voltage_source"])
        self.assertIn("injects +current_A into node_a", s["sign_conventions"]["current_source"])
        self.assertIn("one reference/ground node per independent connected component", s["sign_conventions"]["node_reference"])
        self.assertIn("first-order", s["constants_and_limits"]["coupling_step_error"])
        self.assertIn("REFUSED_CONTRADICTORY_IDEAL_SOURCES", s["refusal_codes"])
        self.assertIn("REFUSED_OUT_OF_VALID_TEMPERATURE_RANGE", s["refusal_codes"])
        self.assertEqual(len(s["acceptance_matrix"]), 17)
        self.assertEqual(s["seeded_corpus"]["seed"], 20261222)
        self.assertEqual(s["seeded_corpus"]["case_count"], 32)
        self.assertIn("DEFERRED_NOT_IMPLEMENTED", s["optional_rc_transient"])
        self.assertEqual(hashlib.sha256(self.spec_path.read_bytes()).hexdigest(), self.evidence["predeclared_spec"]["sha256"])

    def test_reference_api_fixedR_guards_thermal_sever(self) -> None:
        simple = _C(["n0", "n1"], [_E("voltage_source", "v1", "n1", "n0", 10.0), _E("resistor", "r1", "n1", "n0", 2.0)])
        r = solve_dc_circuit(simple)
        self.assertTrue(r["ok"])
        self.assertEqual(r["ground_nodes_used"], ["n0"])
        self.assertAlmostEqual(r["node_voltages_V"]["n1"], 10.0, places=12)
        self.assertAlmostEqual(r["resistor_currents_A"]["r1"], 5.0, places=12)
        self.assertAlmostEqual(r["load_dissipation_W"], 50.0, places=12)
        self.assertAlmostEqual(r["voltage_source_powers_W"]["v1"], 50.0, places=12)
        self.assertEqual(r["energy_accounting"]["source_authority"], "IDEAL_EXTERNAL_DC_SOURCES_OPEN_SYSTEM")
        self.assertFalse(r["energy_accounting"]["closed_system"])
        # conductor and explicit fixture
        cr = conductor_resistance(1.68e-8, 2.0, 1.0e-6)
        self.assertTrue(cr["ok"])
        self.assertAlmostEqual(cr["resistance_ohm"], 0.0336, places=15)
        lr = linear_resistance_at_temperature(1.68e-8, 2.0, 1.0e-6, 0.00393, 293.15, 300.0, 280.0, 400.0)
        self.assertTrue(lr["ok"])
        self.assertAlmostEqual(lr["resistance_ohm"], 0.0336 * (1 + 0.00393 * 6.85), places=15)
        self.assertEqual(linear_resistance_at_temperature(1.68e-8, 2.0, 1.0e-6, 0.00393, 293.15, 500.0, 280.0, 400.0)["status"],
                         "REFUSED_OUT_OF_VALID_TEMPERATURE_RANGE")
        # topological refusals
        self.assertEqual(solve_dc_circuit(_C(["n0", "n1"], [_E("voltage_source", "v1", "n1", "n0", 1.0), _E("voltage_source", "v2", "n1", "n0", 2.0)]))["status"],
                         "REFUSED_CONTRADICTORY_IDEAL_SOURCES")
        self.assertEqual(solve_dc_circuit(_C(["n0", "n1"], [_E("voltage_source", "v1", "n1", "n0", 5.0), _E("voltage_source", "v2", "n1", "n0", 5.0)]))["status"],
                         "REFUSED_SINGULAR_IDEAL_SOURCE_LOOP")
        self.assertEqual(solve_dc_circuit(_C(["n0", "n1"], [_E("current_source", "i1", "n1", "n0", 1.0)]))["status"],
                         "REFUSED_CONTRADICTORY_IDEAL_SOURCES")
        self.assertEqual(solve_dc_circuit(simple, expected_revision=2)["status"], "REFUSED_STALE_REVISION")
        before = copy.deepcopy(simple)
        self.assertEqual(solve_dc_circuit(_C(["n0", "n1"], [_E("voltage_source", "v1", "n1", "n0", 5.0), _E("resistor", "r1", "n1", "n0", -1.0)]))["status"],
                         "REFUSED_NUMERIC_DOMAIN")
        self.assertEqual(before, simple)
        # coupling core API
        sink = CoreThermalSink("Copper", 0.2, 300.0, valid_min_K=280.0, valid_max_K=400.0)
        st = CoupledElectrothermalState(simple, sink)
        step = st.step("s1", 0.01)
        self.assertTrue(step["ok"])
        self.assertAlmostEqual(step["total_joule_heat_J"], 0.5, places=12)
        self.assertAlmostEqual(step["integrated_electrical_work_J"], 0.5, places=12)
        self.assertGreater(step["thermal_state_after"]["temperature_K"], 300.0)
        self.assertEqual(step["thermal_transfer_detail"]["thermal_api_calls_after"], 2)
        self.assertTrue(step["thermal_transfer_detail"]["thermal_api_energy_conserved"])
        replay = st.step("s1", 0.01)
        self.assertTrue(replay["idempotent_replay"])
        self.assertEqual(st.step("s1", 0.02)["status"], "REFUSED_REQUEST_ID_CONFLICT")
        # constant-C analytic and stability/runaway
        sink2 = ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0)
        st2 = CoupledElectrothermalState(simple, sink2)
        s10 = st2.step("half", 0.1)
        self.assertTrue(s10["ok"])
        self.assertAlmostEqual(st2.thermal_sink.temperature_K, 300.5, places=12)
        over = st2.step("over", 100.0)
        self.assertEqual(over["status"], "REFUSED_OUT_OF_VALID_TEMPERATURE_RANGE")
        self.assertAlmostEqual(st2.thermal_sink.temperature_K, 300.5, places=12)
        # sever
        series = _C(["n0", "n1", "n2"], [
            _E("voltage_source", "v1", "n2", "n0", 10.0), _E("resistor", "r1", "n2", "n1", 2.0),
            _E("resistor", "r2", "n1", "n0", 3.0)])
        ev = sever_element(series, "r2", expected_revision=1)
        self.assertTrue(ev["ok"])
        self.assertEqual(solve_dc_circuit(series, expected_revision=ev["new_revision"])["status"], "REFUSED_STALE_REVISION")
        broken = solve_dc_circuit(ev["circuit"], expected_revision=2)
        self.assertTrue(broken["ok"])
        self.assertAlmostEqual(broken["resistor_currents_A"]["r1"], 0.0, places=12)
        self.assertAlmostEqual(broken["load_dissipation_W"], 0.0, places=12)
        self.assertEqual(sever_element(series, "missing")["status"], "REFUSED_UNKNOWN_ELEMENT")
        # verified thermal API callable check
        thermal = run_thermal("Copper", 0.2, 300.0, 1.0, verify_oracle=True)
        self.assertTrue(thermal["verified"])
        self.assertTrue(thermal["result"]["energy_balance"]["energy_conserved"])

    def test_live_suite_and_cpp_parity(self) -> None:
        live = self.live
        self.assertEqual(live["status"], "VERIFIED", [k for k, v in live["checks"].items() if not v])
        self.assertTrue(all(live["checks"].values()))
        self.assertTrue(all(x["passed"] for x in live["acceptance_matrix"]))
        p = live["parity"]
        self.assertEqual(p["status"], "PASS")
        self.assertEqual(p["case_count"], 32)
        self.assertEqual(p["valid_cases"] + p["refusal_cases"], 32)
        self.assertEqual(p["mismatch_count"], 0)
        self.assertEqual(p["refusal_matches"], p["refusal_cases"])
        self.assertGreater(p["numeric_checks"], 450)
        self.assertLessEqual(p["max_error_to_tolerance_ratio"], 1.0)
        self.assertTrue(p["python_repeat_semantic_exact"])
        self.assertTrue(p["cpp_driver_repeat_semantic_exact"])
        self.assertTrue(all(live["negative_controls"].values()))
        cm = live["capability_matrix"]
        self.assertEqual(cm["rc_transient"], "DEFERRED_NOT_IMPLEMENTED")
        self.assertEqual(cm["ac_full_maxwell"], "NOT_IMPLEMENTED")
        self.assertEqual(cm["ngspice_external_comparator"], "NOT_RUN_NOT_INSTALLED")
        self.assertEqual(cm["production_topology_integration"], "NOT_STARTED_OFF")
        self.assertEqual(live["REFERENCE_VERIFIED_SCOPED"], "VERIFIED")
        self.assertEqual(live["NATIVE_PARITY_VERIFIED_SCOPED"], "VERIFIED")

    def test_evidence_acceptance_benchmark_and_preserved_statuses(self) -> None:
        e = self.evidence
        self.assertEqual(e["gate"], "SPF-DC-CIRCUIT-ELECTROTHERMAL-1")
        self.assertEqual(e["status"], "VERIFIED")
        self.assertEqual(e["baseline_commit_expected"], "8d181cd0975ca89f8368b0898fbaabb07354162c")
        anc = subprocess.run(["git", "-C", str(ROOT), "merge-base", "--is-ancestor",
                              "8d181cd0975ca89f8368b0898fbaabb07354162c", "HEAD"],
                             stdin=subprocess.DEVNULL, capture_output=True, check=False)
        self.assertEqual(anc.returncode, 0)
        self.assertEqual(e["predeclared_spec"]["change_log"], [])
        self.assertEqual(len(e["acceptance_matrix"]), 17)
        self.assertTrue(all(x["passed"] for x in e["acceptance_matrix"]))
        self.assertTrue(all(e["checks"].values()))
        self.assertEqual(e["parity"]["mismatch_count"], 0)
        self.assertTrue(all(e["negative_controls"].values()))
        audit = e["analytic"]["values"]["thermal_api_audit"]
        self.assertTrue(audit["callable"])
        self.assertTrue(audit["verified"])
        self.assertEqual(audit["capability_status"], "AVAILABLE_CALLABLE_EXISTING_VERIFIED_THERMAL_API")
        self.assertTrue(e["analytic"]["values"]["variable_R_T"]["orders"][0] > 0.85)
        raw = json.loads(self.bench_path.read_text(encoding="utf-8"))
        self.assertEqual(raw["gate"], "SPF-DC-CIRCUIT-ELECTROTHERMAL-1")
        self.assertEqual(raw["protocol"], {"sizes_nodes": [4, 16, 64], "warmup": 5, "repeats": 30})
        self.assertEqual(raw["ue_speedup"], "NOT_MEASURED")
        for key in ("nodes_4", "nodes_16", "nodes_64"):
            item = raw["measurements"][key]
            self.assertTrue(item["valid"])
            self.assertTrue(item["deterministic_repeat_exact"])
            self.assertEqual(len(item["raw_ms"]), 30)
            self.assertGreater(item["median_ms"], 0.0)
            self.assertGreater(item["p95_ms"], 0.0)
            self.assertGreater(item["peak_python_tracemalloc_bytes"], 0)
            self.assertLessEqual(item["max_kcl_residual_A"], 1e-9)
            self.assertLessEqual(item["max_kvl_residual_V"], 1e-9)
        corpus = json.loads(self.corpus_path.read_text(encoding="utf-8"))
        self.assertEqual(corpus["seed"], 20261222)
        self.assertEqual(len(corpus["cases"]), 32)
        self.assertEqual(e["seeded_corpus"]["case_count"], 32)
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
        res = run_allowlisted_test("dc_circuit_electrothermal")
        self.assertEqual(res["status"], "OK")
        self.assertTrue(res["passed"], res)
        check = res["checks"][0]
        self.assertEqual(check["status"], "VERIFIED")
        self.assertEqual(check["REFERENCE_VERIFIED_SCOPED"], "VERIFIED")
        self.assertEqual(check["NATIVE_PARITY_VERIFIED_SCOPED"], "VERIFIED")
        self.assertEqual(check["capability_matrix"]["rc_transient"], "DEFERRED_NOT_IMPLEMENTED")
        self.assertFalse(check["preserved_statuses"]["automatic_actuator"])
        self.assertIn("dc_circuit_electrothermal", (ROOT / "MCP/Server/server.py").read_text(encoding="utf-8"))
        self.assertIn("dc_circuit_electrothermal", (ROOT / "CLI/spf.py").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
