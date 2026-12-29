from __future__ import annotations

import hashlib
import json
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class ManifestTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.path = ROOT / "SOURCE-MANIFEST.json"
        cls.manifest = json.loads(cls.path.read_text(encoding="utf-8"))
        cls.entries = cls.manifest["entries"]

    def test_manifest_required_fields_and_hashes(self) -> None:
        required = [
            "target_path",
            "source_repository",
            "source_commit",
            "source_path",
            "sha256",
            "dependencies",
            "implementation_status",
            "confirmation_status",
            "known_limitations",
            "local_changes",
        ]
        self.assertGreater(len(self.entries), 900)
        seen = set()
        for e in self.entries:
            for k in required:
                self.assertIn(k, e)
            tp = e["target_path"]
            self.assertNotIn(tp, seen)
            seen.add(tp)
            target = ROOT / tp
            self.assertTrue(target.is_file(), tp)
            self.assertEqual(hashlib.sha256(target.read_bytes()).hexdigest(), e["sha256"], tp)

    def test_manifest_catalog_and_source_commit(self) -> None:
        self.assertEqual(self.manifest["source_commit"], "de595b56cc575e41d6549271fbfd3178204b9417")
        cat = self.manifest["summary"]["catalog"]
        actual = hashlib.sha256((ROOT / "Data" / "Materials" / "materials.csv").read_bytes()).hexdigest()
        self.assertEqual(cat["sha256"], actual)
        self.assertEqual(cat["target_path"], "Data/Materials/materials.csv")
        self.assertEqual(cat["row_count"], self.manifest["summary"]["catalog"]["unique_id_count"])
        self.assertEqual(self.manifest["summary"]["reference_committed_files"], 898)
        # 23 historical/research files from the reference-copy snapshot + owner historical
        # artifact and its provenance record (owner file: 77,358 bytes, sha256 163952c0...).
        self.assertEqual(self.manifest["summary"]["external_research_files"], 25)

    def test_adapted_core_provenance(self) -> None:
        by_target = {e["target_path"]: e for e in self.entries}
        h = by_target["Core/include/spf/ThermalMaterial.h"]
        c = by_target["Core/src/ThermalMaterial.cpp"]
        self.assertEqual(h["source_path"], "Game/Source/Game/Materials/MaterialProfile.h")
        self.assertEqual(c["source_path"], "Game/Source/Game/Materials/MaterialProfile.cpp")
        self.assertEqual(c["source_commit"], "de595b56cc575e41d6549271fbfd3178204b9417")
        self.assertEqual(c["implementation_status"], "IMPLEMENTED")
        self.assertEqual(c["confirmation_status"], "CORE_VERIFIED")
        self.assertTrue(c["local_changes"])
        csv_e = by_target["Data/Materials/materials.csv"]
        self.assertEqual(csv_e["source_path"], "Game/docs/data/materials.csv")
        self.assertEqual(csv_e["local_changes"], [])
        self.assertEqual(csv_e["implementation_status"], "DATA_SOURCE_UNMODIFIED")

    def test_excluded_and_research_policy(self) -> None:
        text = " ".join(self.manifest["excluded_policy"]).lower()
        self.assertIn("content", text)
        self.assertIn("screenshot", text)
        self.assertIn("credentials", text)
        ext = [e for e in self.entries if e["provenance_class"] == "HISTORICAL_RESEARCH_UNMODIFIED"]
        self.assertEqual(len(ext), 24)
        for e in ext:
            self.assertIsNone(e["source_commit"])
            self.assertEqual(e["confirmation_status"], "HISTORICAL_NOT_CURRENT_VERIFICATION")
        owner = next(e for e in ext if e["target_path"].startswith("HistoricalResearch/OwnerHistorical/"))
        self.assertEqual(owner["sha256"], "163952c0f4a59dd39458364ab64c7ef412682806cb0fc617a170e789eaa0b697")
        self.assertEqual(owner["size_bytes"], 77358)
        self.assertEqual(owner["local_changes"], [])
        prov = next(e for e in self.entries if e["provenance_class"] == "OWNER_HISTORICAL_PROVENANCE_RECORD")
        self.assertEqual(prov["confirmation_status"], "HASH_VERIFIED_IN_MANIFEST_GENERATION")
        # Source isolation policy states READ-ONLY
        self.assertIn("READ-ONLY", self.manifest["source_isolation_policy"])


if __name__ == "__main__":
    unittest.main()
