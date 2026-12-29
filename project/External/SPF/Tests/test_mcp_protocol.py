from __future__ import annotations

import json
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Tests"))

from _mcp_client import handshake_and_basic_calls  # noqa: E402


def payload(call_result: dict) -> dict:
    sc = call_result.get("structuredContent")
    if isinstance(sc, dict):
        return sc
    content = call_result.get("content") or []
    for item in content:
        if item.get("type") == "text":
            return json.loads(item["text"])
    raise AssertionError("no structured payload in tool result")


class McpProtocolTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.data = handshake_and_basic_calls()

    def test_initialize_and_capabilities(self) -> None:
        init = self.data["initialize"]
        self.assertEqual(init["serverInfo"]["name"], "sangius-physics-framework")
        self.assertIn("tools", init["capabilities"])
        self.assertIn("resources", init["capabilities"])
        self.assertIn("prompts", init["capabilities"])
        self.assertEqual(init["serverInfo"]["version"], "0.1.0")

    def test_tools_list_contains_required_and_working_tools(self) -> None:
        tools = self.data["tools_list"]["tools"]
        names = {t["name"] for t in tools}
        required = {
            "physics_describe",
            "material_search",
            "material_inspect",
            "material_capabilities",
            "physics_validate",
            "physics_get_contract",
            "physics_evidence",
            "physics_known_issues",
            "physics_list_experiments",
            "physics_source_status",
            "physics_reference_search",
            "physics_reference_inspect",
        }
        self.assertTrue(required.issubset(names), required - names)
        for extra in [
            "physics_get_guide",
            "physics_experiment",
            "physics_predict",
            "physics_test",
            "physics_benchmark",
            "physics_replay",
            "material_property_evaluate",
            "material_property_list",
            "physics_snapshot",
        ]:
            self.assertIn(extra, names)
        self.assertEqual(len(names), 21)
        for t in tools:
            self.assertIn("inputSchema", t)
            self.assertEqual(t["inputSchema"]["type"], "object")

    def test_tool_calls_onboarding_material_capability_and_validation(self) -> None:
        describe = payload(self.data["describe"])
        self.assertEqual(describe["version"], "0.1.0")
        self.assertIn("START_HERE", describe["guides"]["available"])
        guide = payload(self.data["guide"])
        self.assertEqual(guide["guide"], "START_HERE")
        self.assertIn("SPF", guide["content"])

        search = payload(self.data["search"])
        self.assertGreater(search["total"], 0)
        self.assertTrue(any(i["id"] == "Water" for i in search["items"]))

        inspect = payload(self.data["inspect"])
        self.assertEqual(inspect["material"]["id"], "Copper")
        self.assertEqual(inspect["parameters"]["t_boil"]["status"], "DATA_MISSING")

        caps = payload(self.data["capabilities"])
        procs = {p["process_id"]: p for p in caps["processes"]}
        sph_combo = next(
            c
            for c in procs["sph_fluid_stepping"]["combinations"]
            if c["execution_environment"] == "spf_core_cpp"
        )
        self.assertEqual(sph_combo["availability"], "BLOCKED")
        self.assertEqual(sph_combo["implementation_status"], "NOT_IMPLEMENTED")
        self.assertEqual(sph_combo["verification_status"], "NOT_PROVEN")

        valid = payload(self.data["validate_valid"])
        self.assertEqual(valid["status"], "VALID")
        self.assertTrue(valid["valid"])
        self.assertAlmostEqual(valid["predicted_state"]["after"]["temperature_K"], 350.0, places=2)

        sph = payload(self.data["validate_sph"])
        self.assertNotEqual(sph["status"], "VALID")
        self.assertFalse(sph["valid"])
        self.assertIn("SPH-PRESSURE-SI-1", " ".join(sph["reasons"]))

    def test_knowledge_and_experiment_tools(self) -> None:
        issues = payload(self.data["issues"])
        self.assertGreater(issues["total"], 0)
        ids = {i["id"] for i in issues["items"]}
        self.assertIn("SPH-PRESSURE-SI-1", ids)
        exps = payload(self.data["experiment_list"])
        self.assertTrue(exps["backend_status"]["ready"])
        self.assertGreater(exps["count"], 0)
        run = payload(self.data["experiment"])
        self.assertEqual(run["status"], "OK")
        self.assertTrue(run["verification"]["verified"])
        self.assertTrue(run["run"]["oracle_check"]["pass"])
        self.assertEqual(run["experiment"]["id"], "thermal_water_fusion_partial")
        src = payload(self.data["source_status"])
        self.assertEqual(src["source_commit_copied"], "de595b56cc575e41d6549271fbfd3178204b9417")
        refs = payload(self.data["reference_search"])
        self.assertGreaterEqual(refs["total"], 1)
        self.assertEqual(refs["registry"]["prototype"]["id"], "SPF-REP-1")
        ref_insp = payload(self.data["reference_inspect"])
        self.assertEqual(ref_insp["technology"]["id"], "sofa")
        self.assertEqual(ref_insp["prototype"]["id"], "SPF-REP-1")
        self.assertFalse(ref_insp["technology"]["code_copied"])
        rep = payload(self.data["representation_test"])
        self.assertTrue(rep["passed"])
        self.assertTrue(rep["checks"][0]["invariants"]["example_plan_matches_independent_oracle"])
        prop = payload(self.data["material_property"])
        self.assertTrue(prop["verified"])
        self.assertAlmostEqual(prop["result"]["value"], 401.0)
        self.assertEqual(prop["result"]["unit"], "W/(m*K)")
        prop_list = payload(self.data["material_property_list"])
        self.assertEqual(prop_list["function_count"], 4)
        snap = payload(self.data["physics_snapshot"])
        self.assertTrue(snap["verified"])
        self.assertTrue(snap["deterministic"])
        self.assertEqual(snap["snapshot"]["solver"]["solver_version"], "0.1.0")
        sph_ref = payload(self.data["sph_reference_test"])
        self.assertTrue(sph_ref["passed"], sph_ref)
        self.assertEqual(sph_ref["checks"][0]["case_count"], 8)
        self.assertEqual(sph_ref["checks"][0]["production_sph_stepping"], "OFF")
        sph_pe = payload(self.data["sph_pressure_energy_test"])
        self.assertTrue(sph_pe["passed"], sph_pe)
        self.assertEqual(sph_pe["checks"][0]["case_count"], 10)
        self.assertEqual(sph_pe["checks"][0]["classification"], "RESEARCH_ONLY")
        self.assertEqual(sph_pe["checks"][0]["production_sph_stepping"], "OFF")
        self.assertEqual(sph_pe["checks"][0]["clears_blockers"], [])
        sph_mix = payload(self.data["sph_mixed_resolution_test"])
        self.assertTrue(sph_mix["passed"], sph_mix)
        check_mix = sph_mix["checks"][0]
        self.assertEqual(check_mix["status"], "RESEARCH_EXECUTED")
        self.assertEqual(check_mix["research_execution_status"], "PASS")
        self.assertEqual(check_mix["production_integration"], "NOT_STARTED_OFF")
        self.assertEqual(check_mix["production_sph_stepping"], "OFF")
        self.assertEqual(check_mix["clears_blockers"], [])
        policy = payload(self.data["sph_uniform_patch_policy_test"])
        self.assertTrue(policy["passed"], policy)
        check_policy = policy["checks"][0]
        self.assertEqual(check_policy["UNIFORM_PATCH_REFERENCE_POLICY"], "VERIFIED")
        self.assertEqual(check_policy["PRODUCTION_INTEGRATION"], "NOT_STARTED_OFF")
        self.assertEqual(check_policy["PRODUCTION_SPH_STEPPING"], "OFF")
        self.assertEqual(check_policy["ACTUATOR_GRANT"], "NONE_IN_THIS_GATE")
        self.assertFalse(check_policy["automatic_actuator"])
        matter = payload(self.data["matter_separation_test"])
        self.assertTrue(matter["passed"], matter)
        check_matter = matter["checks"][0]
        self.assertEqual(check_matter["MATTER_SEPARATION_REFERENCE"], "VERIFIED")
        self.assertEqual(check_matter["PHYSICAL_CUTTING_LAW"], "NOT_MODELED")
        self.assertEqual(check_matter["PRODUCTION_INTEGRATION"], "NOT_STARTED_OFF")
        self.assertEqual(check_matter["UE_SPEEDUP"], "NOT_MEASURED")
        self.assertEqual(check_matter["ACTUATOR_GRANT"], "NONE_IN_THIS_GATE")
        self.assertFalse(check_matter["automatic_actuator"])
        sar_harden = payload(self.data["sar_contract_hardening_test"])
        self.assertTrue(sar_harden["passed"], sar_harden)
        check_harden = sar_harden["checks"][0]
        self.assertEqual(check_harden["status"], "SPF_CONTRACT_HARDENED_LOCAL")
        self.assertEqual(check_harden["contract_version"], "SPF-SAR-2.1")
        self.assertFalse(check_harden["sar_schema_match"])
        self.assertFalse(check_harden["runtime_integration"])
        self.assertEqual(check_harden["actuator_grant"], "NONE_IN_THIS_GATE")
        self.assertFalse(check_harden["automatic_actuator"])
        contract = payload(self.data["contract"])
        self.assertEqual(contract["subsystem"], "Thermodynamics / lumped material state")
        self.assertIn("enthalpy", contract["statement"].lower())
        ev = payload(self.data["evidence"])
        self.assertGreater(ev["total"], 0)
        pred = payload(self.data["predict"])
        self.assertTrue(pred["verified"])
        self.assertAlmostEqual(pred["result"]["state_after"]["temperature_K"], 350.0, delta=0.05)
        bench = payload(self.data["benchmark"])
        self.assertEqual(bench["status"], "OK")
        self.assertEqual(bench["iterations"], 1)
        replay = payload(self.data["replay"])
        self.assertTrue(replay["verified"])
        snap_restore = payload(self.data["physics_snapshot_restore"])
        self.assertTrue(snap_restore["verified"], snap_restore)
        self.assertTrue(snap_restore["result"]["replay"]["verified"])
        self.assertEqual(snap_restore["result"]["restored_state"]["phase"], "Liquid")
        self.assertEqual(len(self.data["resources_list"]["resources"]), 14)

    def test_all_21_advertised_tools_called_with_valid_or_structured_scenario(self) -> None:
        advertised = {t["name"] for t in self.data["tools_list"]["tools"]}
        called = {
            entry.get("tool")
            for entry in self.data["transcript"]
            if entry.get("direction") == "metadata" and entry.get("tool")
        }
        self.assertEqual(len(advertised), 21)
        self.assertTrue(advertised.issubset(called), sorted(advertised - called))
        self.assertFalse(payload(self.data["validate_sph"]).get("valid"))
        self.assertFalse(payload(self.data["validate_sph"]).get("status") == "VALID")
        self.assertEqual(len(self.data["prompts_list"]["prompts"]), 14)

    def test_clean_termination(self) -> None:
        close = self.data["close"]
        self.assertTrue(close["closed"])
        self.assertEqual(close["exit_code"], 0, close.get("stderr"))
        # no pollution of stdout: every server message is JSON-RPC
        for msg in self.data["messages"]:
            self.assertEqual(msg.get("jsonrpc"), "2.0")


if __name__ == "__main__":
    unittest.main()
