from __future__ import annotations

import json
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from spf.knowledge import SpfError  # noqa: E402
from spf.references import (  # noqa: E402
    inspect_reference,
    registry_meta,
    search_references,
)

VALID_STATUSES = {
    "REFERENCE_ONLY",
    "ALREADY_IMPLEMENTED",
    "ADAPTATION_CANDIDATE",
    "REUSE_CANDIDATE",
    "PROTOTYPED",
    "VERIFIED",
    "REJECTED",
}


class ExternalTechRegistryTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.path = ROOT / "EXTERNAL-TECH-REGISTRY.json"
        cls.data = json.loads(cls.path.read_text(encoding="utf-8"))
        cls.techs = cls.data["technologies"]
        cls.by_id = {t["id"]: t for t in cls.techs}

    def test_registry_schema_and_required_fields(self) -> None:
        required = [
            "id",
            "name",
            "source_urls",
            "version_or_commit",
            "license",
            "relevant_algorithm",
            "existing_spf_equivalent",
            "proposed_adaptation",
            "expected_gameplay_benefit",
            "expected_performance_benefit",
            "integration_cost",
            "known_limitations",
            "verification_requirements",
            "status",
            "code_copied",
            "attribution",
        ]
        for tech in self.techs:
            for k in required:
                self.assertIn(k, tech, f"{tech.get('id')} missing {k}")
            self.assertTrue(tech["source_urls"], tech["id"])
            self.assertIn(tech["status"], VALID_STATUSES, tech["id"])
            self.assertFalse(tech["code_copied"], tech["id"])
            self.assertFalse(tech["license"]["code_copied"], tech["id"])
            self.assertTrue(tech["license"]["name"])
            self.assertTrue(tech["source_urls"][0].startswith("http"), tech["id"])

    def test_summary_counts_and_ids(self) -> None:
        counts: dict[str, int] = {}
        for tech in self.techs:
            counts[tech["status"]] = counts.get(tech["status"], 0) + 1
        summary = self.data["summary"]
        self.assertEqual(summary["technology_count"], len(self.techs))
        for status in VALID_STATUSES:
            self.assertEqual(summary["status_counts"].get(status, 0), counts.get(status, 0), status)
        self.assertFalse(summary["code_copied_from_external_projects"])
        self.assertFalse(summary["commercial_sdks_connected"])
        self.assertFalse(summary["gpl_lgpl_code_used"])
        self.assertEqual(
            set(self.by_id),
            {
                "sofa",
                "genesis",
                "agx-dynamics",
                "pysph",
                "dualsphysics",
                "comsol-material-library",
                "moose",
                "newton",
                "noita",
                "cgal",
                "libigl",
                "shewchuk-predicates",
                "manifold",
                "jolt-physics",
                "box3d",
                "deterministic-math",
                "ue-exact-predicates",
                "ue-geometry-scripting",
                "gauntlet",
                "automated-perf-test",
                "data-validation",
                "d3d12-work-graphs",
                "rdg-async-compute",
                "shatterkit-pro",
                "aegis-save",
                "usqlite",
            },
        )
        self.assertEqual(summary["technology_count"], 26)
        self.assertEqual(summary["category_counts"]["visual"], 8)
        self.assertEqual(set(summary["category_counts"]), set(self.data["category_legend"]))

    def test_required_statuses_and_license_honesty(self) -> None:
        self.assertEqual(self.by_id["sofa"]["status"], "PROTOTYPED")
        self.assertEqual(self.by_id["agx-dynamics"]["status"], "PROTOTYPED")
        self.assertEqual(self.by_id["noita"]["status"], "PROTOTYPED")
        self.assertEqual(self.by_id["genesis"]["status"], "REFERENCE_ONLY")
        self.assertEqual(self.by_id["pysph"]["status"], "REFERENCE_ONLY")
        self.assertIn("BSD", self.by_id["pysph"]["license"]["name"])
        self.assertEqual(self.by_id["dualsphysics"]["license"]["spdx"], "LGPL-2.1")
        self.assertEqual(self.by_id["moose"]["license"]["spdx"], "LGPL-2.1")
        self.assertEqual(self.by_id["sofa"]["license"]["spdx"], "LGPL-2.1")
        self.assertEqual(self.by_id["genesis"]["license"]["spdx"], "Apache-2.0")
        self.assertEqual(self.by_id["newton"]["license"]["spdx"], "Apache-2.0")
        self.assertTrue(self.by_id["agx-dynamics"]["license"]["commercial"])
        self.assertTrue(self.by_id["comsol-material-library"]["license"]["commercial"])
        self.assertIn("GDC", self.by_id["noita"]["attribution"])
        # Documented important limitations
        self.assertIn("falling-sand", " ".join(self.by_id["noita"]["known_limitations"]).lower())
        self.assertIn("warp", " ".join(self.by_id["newton"]["known_limitations"]).lower())
        self.assertIn("license", " ".join(self.by_id["agx-dynamics"]["known_limitations"]).lower())

    def test_search_and_inspect(self) -> None:
        all_res = search_references(limit=200)
        self.assertEqual(all_res["total"], len(self.techs))
        self.assertIn("prototype", all_res["registry"])
        self.assertEqual(all_res["registry"]["prototype"]["id"], "SPF-REP-1")
        commercial = search_references(license="commercial")
        self.assertEqual(
            {i["id"] for i in commercial["items"]},
            {
                "agx-dynamics",
                "comsol-material-library",
                "cgal",
                "ue-exact-predicates",
                "ue-geometry-scripting",
                "gauntlet",
                "automated-perf-test",
                "data-validation",
                "d3d12-work-graphs",
                "rdg-async-compute",
                "shatterkit-pro",
                "aegis-save",
                "usqlite",
            },
        )
        open_source = search_references(license="open_source")
        self.assertEqual(len(open_source["items"]), 13)
        visual = search_references(category="visual")
        self.assertEqual(
            {i["id"] for i in visual["items"]},
            {
                "comsol-material-library",
                "noita",
                "libigl",
                "manifold",
                "ue-geometry-scripting",
                "d3d12-work-graphs",
                "rdg-async-compute",
                "shatterkit-pro",
            },
        )
        proto = search_references(has_prototype=True)
        self.assertEqual({i["id"] for i in proto["items"]}, {"sofa", "agx-dynamics", "noita"})
        ref = search_references(status="REFERENCE_ONLY")
        self.assertTrue(all(i["status"] == "REFERENCE_ONLY" for i in ref["items"]))
        q = search_references(query="Tait")
        self.assertIn("pysph", {i["id"] for i in q["items"]})
        self.assertIn("dualsphysics", {i["id"] for i in q["items"]})
        geo = search_references(category="geometry")
        self.assertTrue({"cgal", "libigl", "shewchuk-predicates", "manifold"}.issubset({i["id"] for i in geo["items"]}))
        self.assertTrue(all("geometry" in i["categories"] for i in geo["items"]))
        insp_cgal = inspect_reference("cgal")
        self.assertIn("GPL", insp_cgal["technology"]["license"]["name"])
        self.assertTrue(insp_cgal["technology"]["license"]["commercial"])
        self.assertFalse(insp_cgal["technology"]["code_copied"])
        # pagination
        page = search_references(limit=2, offset=1)
        self.assertEqual(page["count"], 2)
        self.assertEqual(page["total"], len(self.techs))
        self.assertTrue(page["has_more"])
        insp = inspect_reference("sofa")
        self.assertEqual(insp["technology"]["id"], "sofa")
        self.assertEqual(insp["prototype"]["id"], "SPF-REP-1")
        self.assertTrue(insp["technology"]["proposed_adaptation"])
        insp2 = inspect_reference("genesis")
        self.assertIsNone(insp2["prototype"])
        with self.assertRaises(SpfError):
            inspect_reference("nonexistent-tech")
        with self.assertRaises(SpfError):
            search_references(status="BOGUS")

    def test_registry_meta(self) -> None:
        m = registry_meta()
        self.assertIn(m["gate"], {"SPF-EXTERNAL-TECH-1", "SPF-EXTERNAL-TECH-EXPAND-1"})
        self.assertIn("PROTOTYPED", m["status_legend"])
        self.assertIn("visual", m["category_legend"])
        self.assertEqual(m["path"], "EXTERNAL-TECH-REGISTRY.json")
        self.assertEqual(m["summary"]["technology_count"], 26)


if __name__ == "__main__":
    unittest.main()
