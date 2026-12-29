from __future__ import annotations

import json
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from spf.knowledge import (  # noqa: E402
    contracts_data,
    describe,
    evidence,
    evidence_data,
    get_contract,
    get_guide,
    guide_names,
    known_issues,
    known_issues_data,
    list_experiments,
    processes_data,
    source_status,
)


class KnowledgeIntegrityTests(unittest.TestCase):
    def test_machine_readable_knowledge_files_valid(self) -> None:
        for p in [
            "Data/Knowledge/processes.json",
            "Data/Knowledge/contracts.json",
            "Data/Knowledge/known_issues.json",
            "Data/Knowledge/evidence.json",
            "Data/Knowledge/experiments.json",
            "Data/Knowledge/source_migration.json",
            "Data/Materials/schema.json",
            "Data/Materials/catalog-metadata.json",
            "Data/PhysicalConstants/physical_constants.json",
        ]:
            data = json.loads((ROOT / p).read_text(encoding="utf-8"))
            self.assertIsInstance(data, dict, p)

    def test_cross_references_valid(self) -> None:
        ev_ids = {e["id"] for e in evidence_data()["entries"]}
        issue_ids = {i["id"] for i in known_issues_data()["issues"]}
        contract_ids = set(contracts_data()["contracts"].keys())
        for p in processes_data()["processes"]:
            for eid in p.get("historical_evidence_ids", []):
                self.assertIn(eid, ev_ids, f"{p['id']} missing evidence {eid}")
            for bid in p.get("blocker_issue_ids", []):
                self.assertIn(bid, issue_ids, f"{p['id']} missing issue {bid}")
            for cid in p.get("applicable_contracts", []):
                self.assertIn(cid, contract_ids, f"{p['id']} missing contract {cid}")
        for cid, c in contracts_data()["contracts"].items():
            for eid in c.get("historical_evidence_ids", []):
                self.assertIn(eid, ev_ids, f"{cid} missing historical evidence {eid}")

    def test_issue_categories_and_key_findings(self) -> None:
        data = known_issues_data()
        expected = {
            "PHYSICAL_MODEL_DEFECT",
            "NUMERICAL_DEFECT",
            "ENGINE_INTEGRATION_DEFECT",
            "PERFORMANCE_LIMITATION",
            "REPRESENTATION_LIMITATION",
            "UNVERIFIED_HYPOTHESIS",
        }
        self.assertEqual(set(data["categories"]), expected)
        issues = {i["id"]: i for i in data["issues"]}
        for issue in issues.values():
            self.assertIn(issue["category"], expected)
            for key in [
                "id",
                "description",
                "affected_subsystem",
                "affected_version",
                "reproduction",
                "evidence",
                "root_cause_status",
                "known_workarounds",
                "rejected_approaches",
                "remaining_uncertainty",
            ]:
                self.assertIn(key, issue)
        self.assertEqual(issues["SPH-PRESSURE-SI-1"]["category"], "NUMERICAL_DEFECT")
        self.assertEqual(issues["SPH-PRESSURE-SI-1"]["status"], "BLOCKED")
        self.assertEqual(issues["CHAOS-COLLIDER-SWAP-WAKE"]["category"], "ENGINE_INTEGRATION_DEFECT")
        self.assertEqual(issues["TERRAIN-SUPPORT-POLICY"]["category"], "REPRESENTATION_LIMITATION")
        self.assertEqual(issues["COLLECTIVE-MATTER-UNPROVEN"]["category"], "UNVERIFIED_HYPOTHESIS")
        self.assertIn("SPH-PRESSURE-ENERGY-1", issues["SPH-PRESSURE-SI-1"]["evidence"]["decisive"])
        self.assertIn("LakeSleepReturnsMass", issues["SPH-PRESSURE-SI-1"]["evidence"]["decisive"])
        for id_ in [
            "SPH-PRESSURE-SI-1",
            "SPH-PRESSURE-ENERGY-1",
            "SPH-CFL-INSUFFICIENT",
            "SPH-RESOLUTION-CONSISTENCY-1",
            "CHAOS-COLLIDER-SWAP-WAKE",
            "TERRAIN-SUPPORT-POLICY",
            "TERRAIN-SUPPORT-BUDGET-TRANSIENT",
            "LAKE-CONTACT-TUNNEL-1",
            "REST-THERMAL-SCOPE",
            "PERSISTENCE-AM02-SCOPE",
            "COLLECTIVE-MATTER-UNPROVEN",
        ]:
            self.assertIn(id_, issues)
        # query filter works
        res = known_issues(subsystem="SPH")
        self.assertGreater(res["total"], 0)
        self.assertTrue(all("SPH" in i["affected_subsystem"] for i in res["items"]))
        res2 = known_issues(category="ENGINE_INTEGRATION_DEFECT")
        self.assertTrue(all(i["category"] == "ENGINE_INTEGRATION_DEFECT" for i in res2["items"]))

    def test_contracts_provenance_and_honesty(self) -> None:
        con = contracts_data()["contracts"]
        self.assertEqual(con["thermal_enthalpy"]["status"], "CURRENT_CORE_CONTRACT")
        self.assertEqual(con["thermal_enthalpy"]["provenance"]["source_commit"], "de595b56cc575e41d6549271fbfd3178204b9417")
        self.assertEqual(con["sph_pressure"]["status"], "HISTORICAL_RESEARCH_BLOCKED")
        self.assertEqual(con["sph_pressure"]["production_stepping"], "DISABLED")
        self.assertEqual(con["sph_pressure"]["next_physical_gate"], "SPH-PRESSURE-ENERGY-1")
        chaos = con["collision_lifecycle_chaos"]
        self.assertEqual(chaos["status"], "OBSERVED_ENGINE_BEHAVIOR_AND_BLOCKED")
        self.assertIn("A1", chaos["candidate_solutions_not_accepted_contracts"])
        self.assertIn("B", chaos["candidate_solutions_not_accepted_contracts"])
        self.assertEqual(con["physical_support_terrain"]["status"], "BLOCKED_EXPERIMENTAL")
        self.assertEqual(con["terrain_matter"]["status"], "FUTURE_DESIGN_CONTRACT_NOT_IMPLEMENTED")
        self.assertIn("Negative Z", " ".join(con["terrain_matter"]["boundaries"]))
        self.assertEqual(con["persistence"]["status"], "HISTORICAL_SCOPED_PASS_NOT_GENERAL")
        self.assertEqual(con["external_technology_registry"]["status"], "CURRENT_IMPLEMENTED_REGISTRY")
        self.assertEqual(con["representation_mapping_prototype"]["status"], "ISOLATED_PROTOTYPE_NOT_UE_VERIFIED")
        self.assertEqual(con["physical_residency_policy"]["status"], "PROTOTYPED_POLICY_NOT_UNIVERSAL_CONTRACT")
        self.assertIn("SPF-REP-1", " ".join(con["matter_representation"]["implemented_in_spf"]))
        self.assertEqual(len(get_contract()["available_contracts"]), len(con))
        self.assertEqual(get_contract("sph_pressure")["contract_id"], "sph_pressure")
        self.assertEqual(get_contract("external_technology_registry")["contract_id"], "external_technology_registry")

    def test_evidence_separates_historical_and_current(self) -> None:
        hist = evidence(kind="HISTORICAL_TERRA_RESULT")
        self.assertGreater(hist["total"], 0)
        for e in hist["items"]:
            self.assertFalse(e["transferable_to_spf"])
            self.assertIn("source_commit", e)
            self.assertIn("applicability_boundaries", e)
        current = evidence(kind="CURRENT_SPF_RESULT")
        # current SPF evidence must exist in repo after verification
        self.assertGreater(current["total"], 0)
        for e in current["items"]:
            self.assertTrue(e["transferable_to_spf"])
        ids = {e["id"] for e in current["items"]}
        for expected_id in ["SPF-REPRESENTATION-PROTOTYPE", "SPF-EXTERNAL-TECH-RESEARCH", "SPF-REFERENCE-TOOLS"]:
            self.assertIn(expected_id, ids)

    def test_guides_available_through_tool_and_files(self) -> None:
        expected = [
            "START_HERE",
            "MATTER_CONTRACT",
            "MATERIAL_GUIDE",
            "UNITS_AND_PRECISION",
            "ENERGY_CONTRACT",
            "REPRESENTATION_GUIDE",
            "CHAOS_INTEGRATION",
            "COLLISION_LIFECYCLE",
            "PHYSICAL_SUPPORT",
            "TERRAIN_MATTER",
            "PERSISTENCE_GUIDE",
            "VERIFICATION_GUIDE",
            "KNOWN_LIMITATIONS",
            "DEVELOPMENT_GUIDE",
        ]
        self.assertEqual(sorted(guide_names()), sorted(expected))
        for name in expected:
            g = get_guide(name)
            self.assertGreater(len(g["content"]), 100)
        self.assertIn("SPF", get_guide("START_HERE")["content"])

    def test_describe_exposes_architecture_and_blockers(self) -> None:
        d = describe()
        self.assertEqual(d["version"], "0.1.0")
        self.assertEqual(d["source_commit"], "de595b56cc575e41d6549271fbfd3178204b9417")
        self.assertIn("material catalog", " ".join(d["supported_subsystems"]["working_in_spf_core"]))
        self.assertGreater(len(d["known_blockers"]), 5)
        self.assertIn("SPH-PRESSURE-SI-1", {b["id"] for b in d["known_blockers"]})
        self.assertIn("spf_core_cpp", d["execution_environments"])
        self.assertIn("START_HERE", d["guides"]["available"])
        self.assertIn(d["external_technology_registry"]["gate"], {"SPF-EXTERNAL-TECH-1", "SPF-EXTERNAL-TECH-EXPAND-1"})
        self.assertEqual(d["external_technology_registry"]["summary"]["technology_count"], 26)
        self.assertIn("visual", d["external_technology_registry"]["category_legend"])
        self.assertIn("physics_reference_search", d["external_reference_tools"])

    def test_list_experiments_backend_ready(self) -> None:
        exps = list_experiments()
        self.assertTrue(exps["backend_status"]["ready"], exps["backend_status"])
        self.assertGreaterEqual(exps["count"], 5)
        for e in exps["experiments"]:
            self.assertEqual(e["availability"], "AVAILABLE")
            self.assertIn("material_id", e)
            self.assertIn("oracle", e)

    def test_source_status_readonly_and_commit(self) -> None:
        s = source_status()
        self.assertEqual(s["source_commit_copied"], "de595b56cc575e41d6549271fbfd3178204b9417")
        self.assertIn("READ-ONLY", s["source_repository_policy"])
        self.assertIn("material_catalog", {m["id"] for m in s["migrated_modules"]})


if __name__ == "__main__":
    unittest.main()
