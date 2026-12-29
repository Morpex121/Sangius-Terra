from __future__ import annotations

import csv
import hashlib
import json
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from spf.catalog import MaterialCatalog  # noqa: E402
from spf.knowledge import SpfError  # noqa: E402


class CatalogIntegrityTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.cat = MaterialCatalog()
        cls.csv_path = ROOT / "Data" / "Materials" / "materials.csv"
        cls.raw_bytes = cls.csv_path.read_bytes()
        with cls.csv_path.open("r", encoding="utf-8-sig", newline="") as f:
            cls.rows = list(csv.DictReader(f))
        cls.ref_copy = json.loads((ROOT / "Evidence" / "reference-copy.json").read_text(encoding="utf-8"))

    def test_catalog_hash_matches_source_commit_copy(self) -> None:
        self.assertEqual(
            hashlib.sha256(self.raw_bytes).hexdigest(),
            self.ref_copy["material_catalog"]["sha256"],
        )
        self.assertEqual(self.cat.metadata["sha256"], self.ref_copy["material_catalog"]["sha256"])
        self.assertEqual(self.cat.metadata["source_commit"], "de595b56cc575e41d6549271fbfd3178204b9417")

    def test_full_catalog_loaded_without_loss(self) -> None:
        # Data-count-free: expected count derived from independent CSV reader.
        self.assertEqual(len(self.cat.rows()), len(self.rows))
        self.assertEqual(self.cat.metadata["row_count"], len(self.rows))
        ids = [r["id"] for r in self.rows]
        self.assertEqual(len(ids), len(set(ids)))
        self.assertEqual({r["id"] for r in self.cat.rows()}, set(ids))
        # category set derived from CSV, not pinned in code
        expected_cats: dict[str, int] = {}
        for r in self.rows:
            expected_cats[r["category"]] = expected_cats.get(r["category"], 0) + 1
        self.assertEqual(self.cat.categories(), dict(sorted(expected_cats.items(), key=lambda kv: (-kv[1], kv[0]))))
        # individual field identity check for sample rows across categories
        by_id = {r["id"]: r for r in self.rows}
        for mid in ["Water", "Copper", "Granite", "Quartz", "Iron"]:
            rec = self.cat.get(mid)
            self.assertIsNotNone(rec)
            raw = by_id[mid]
            self.assertEqual(rec["name"], raw["name"])
            self.assertEqual(rec["category"], raw["category"])
            self.assertAlmostEqual(rec["numeric"]["density"], float(raw["density"]))
            self.assertEqual(rec["numeric"]["t_boil"], float(raw["t_boil"]))

    def test_pagination_covers_entire_catalog(self) -> None:
        total = len(self.cat.rows())
        seen: list[str] = []
        offset = 0
        page = 500
        while True:
            res = self.cat.search(limit=page, offset=offset)
            self.assertEqual(res["total"], total)
            seen.extend(item["id"] for item in res["items"])
            if not res["has_more"]:
                break
            offset += page
        self.assertEqual(len(seen), total)
        self.assertEqual(len(set(seen)), total)
        self.assertEqual(set(seen), {r["id"] for r in self.cat.rows()})

    def test_search_by_id_name_category_and_flags(self) -> None:
        exact = self.cat.search(id_exact="Water")
        self.assertEqual(exact["total"], 1)
        self.assertEqual(exact["items"][0]["id"], "Water")
        # Russian display name search (data-driven: expected matches derived from raw CSV)
        rus_query = "Вода пресная"
        expected_rus = {r["id"] for r in self.rows if rus_query.casefold() in r["name"].casefold()}
        rus = self.cat.search(name=rus_query, limit=500)
        self.assertEqual(rus["total"], len(expected_rus))
        self.assertEqual({i["id"] for i in rus["items"]}, expected_rus)
        self.assertIn("Water", expected_rus)
        metal = self.cat.search(category="Metal", limit=500)
        self.assertEqual(metal["total"], self.cat.categories()["Metal"])
        self.assertTrue(all(i["category"] == "Metal" for i in metal["items"]))
        freezable = self.cat.search(flags=["freezable"], limit=500)
        self.assertGreater(freezable["total"], 0)
        self.assertTrue(all("freezable" in i["flags"] for i in freezable["items"]))

    def test_numeric_property_filter(self) -> None:
        res = self.cat.search(filters={"density": {"min": 8000, "max": 10000}}, limit=500)
        self.assertGreater(res["total"], 0)
        for item in res["items"]:
            self.assertGreaterEqual(item["density_kg_m3"], 8000)
            self.assertLessEqual(item["density_kg_m3"], 10000)
        # filtered result count matches independent CSV filtering
        expected = sum(
            1
            for r in self.rows
            if 8000 <= float(r["density"] or 0) <= 10000
        )
        self.assertEqual(res["total"], expected)

    def test_inspect_reports_units_missing_and_source(self) -> None:
        copper = self.cat.inspect("Copper")
        self.assertEqual(copper["material"]["id"], "Copper")
        self.assertEqual(copper["parameters"]["density"]["unit"], "kg/m^3")
        self.assertEqual(copper["parameters"]["t_boil"]["status"], "DATA_MISSING")
        self.assertIn("t_boil", copper["missing_parameters"])
        self.assertEqual(copper["source"]["commit"], self.ref_copy["source_commit"])
        self.assertGreater(copper["source"]["line"], 1)
        water = self.cat.inspect("water")
        self.assertEqual(water["material"]["id"], "Water")
        self.assertEqual(water["parameters"]["t_melt"]["value"], 273.0)

    def test_unknown_material_structured_error(self) -> None:
        with self.assertRaises(KeyError):
            self.cat.inspect("DefinitelyNotAMaterialXYZ")

    def test_rejects_unknown_filter_field(self) -> None:
        with self.assertRaises(ValueError):
            self.cat.search(filters={"no_such_column_min": 1})


if __name__ == "__main__":
    unittest.main()
