from __future__ import annotations

import hashlib
import json
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Tools"))

import sync_spf_core_to_ue as sync  # noqa: E402


class CoreStagingTests(unittest.TestCase):
    def test_committed_staging_matches_canonical_core_exact_bytes(self) -> None:
        r = sync.check_staging()
        self.assertEqual(r, 0)
        manifest = json.loads(sync.MANIFEST.read_text(encoding="utf-8"))
        self.assertEqual(manifest["schema_version"], "1.0")
        self.assertEqual(len(manifest["entries"]), len(sync.SOURCES))
        self.assertEqual({e["canonical_source"] for e in manifest["entries"]}, set(sync.SOURCES))
        for entry in manifest["entries"]:
            src = ROOT / entry["canonical_source"]
            dst = sync.STAGING_ROOT / entry["staged_target"]
            self.assertTrue(src.is_file(), entry["canonical_source"])
            self.assertTrue(dst.is_file(), entry["staged_target"])
            src_bytes = src.read_bytes()
            dst_bytes = dst.read_bytes()
            self.assertEqual(src_bytes, dst_bytes, entry["staged_target"])
            self.assertEqual(hashlib.sha256(src_bytes).hexdigest(), entry["canonical_sha256"])
            self.assertEqual(hashlib.sha256(dst_bytes).hexdigest(), entry["staged_sha256"])
        # Critical canonical thermal translation units are staged, not formula copies.
        sources = set(sync.SOURCES)
        self.assertIn("Core/src/ThermalMaterial.cpp", sources)
        self.assertIn("Core/src/ThermalSnapshot.cpp", sources)
        self.assertIn("Core/include/spf/ThermalSnapshot.h", sources)
        # UE macro compatibility rename must remain in canonical + staged header.
        thermal_header = (ROOT / "Core/include/spf/ThermalMaterial.h").read_text(encoding="utf-8")
        self.assertIn("SPF_SMALL_NUMBER", thermal_header)
        self.assertNotIn("inline constexpr float SMALL_NUMBER", thermal_header)

    def test_check_fails_on_staged_drift(self) -> None:
        original_root = sync.STAGING_ROOT
        original_manifest = sync.MANIFEST
        try:
            with tempfile.TemporaryDirectory(prefix="spf-stage-test-") as td:
                sync.STAGING_ROOT = Path(td) / "stage"
                sync.MANIFEST = sync.STAGING_ROOT / "STAGING-MANIFEST.json"
                self.assertEqual(sync.write_staging(), 0)
                self.assertEqual(sync.check_staging(), 0)
                target = sync.STAGING_ROOT / sync.SOURCES["Core/src/ThermalMaterial.cpp"]
                target.write_bytes(target.read_bytes() + b"\n// drift\n")
                self.assertEqual(sync.check_staging(), 1)
        finally:
            sync.STAGING_ROOT = original_root
            sync.MANIFEST = original_manifest

    def test_ue_build_wrapper_checks_staging_drift_before_build(self) -> None:
        text = (ROOT / "Tools" / "build_ue_plugin.ps1").read_text(encoding="utf-8")
        self.assertIn("sync_spf_core_to_ue.py", text)
        self.assertIn("STAGING_DRIFT", text)
        self.assertIn("--check", text)
        build_cs = (ROOT / "Unreal/Plugins/SangiusPhysics/Source/SangiusPhysicsRuntime/SangiusPhysicsRuntime.Build.cs").read_text(encoding="utf-8")
        self.assertIn("SangiusCoreStaging", build_cs)
        self.assertIn("PrivateIncludePaths.Add", build_cs)


if __name__ == "__main__":
    unittest.main()
