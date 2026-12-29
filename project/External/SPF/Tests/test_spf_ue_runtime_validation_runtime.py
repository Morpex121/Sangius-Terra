"""Tests for additive SPF-UE-RUNTIME-VALIDATION-1 R1 runtime evidence (real UE build/D3D12 run)."""
from __future__ import annotations

import hashlib
import json
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
EV = ROOT / "Evidence/spf-ue-runtime-validation-1-runtime.json"
BENCH = ROOT / "Evidence/spf-ue-runtime-validation-benchmark-raw.json"
MANIFEST = ROOT / "Evidence/spf-ue-runtime-validation-runtime-manifest.json"
PREP = ROOT / "Evidence/spf-ue-runtime-validation-1.json"
R0 = ROOT / "Evidence/spf-ue-runtime-validation-r0-ratification.json"


def sha(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


class SpfUeRuntimeValidationRuntimeTests(unittest.TestCase):
    def test_runtime_evidence_and_no_full_self_certification(self):
        ev = json.loads(EV.read_text(encoding="utf-8"))
        self.assertEqual(ev["status"], "PARTIAL_RUNTIME_VERIFIED_SCOPED")
        self.assertTrue(all(ev["checks"].values()), ev.get("checks_failed"))
        self.assertEqual(ev["baseline"]["head_at_gate"], "ec9d8811d2ded0158e923b1df05af48798ef88d0")
        self.assertEqual(ev["baseline"]["prep_commit"], "ec9d8811d2ded0158e923b1df05af48798ef88d0")
        self.assertEqual(ev["R0_ratification"]["status"], "R0_SCOPE_RATIFIED_LOCAL")
        self.assertEqual(ev["overall_verdict"]["UE_CORE_RUNTIME_VERIFIED_SCOPED"], "NOT_AWARDED_PARTIAL_SCOPE")
        self.assertIn("exact full inertia tensor handoff", " ".join(ev["overall_verdict"]["not_achieved_or_partial"]).lower())
        m = ev["status_matrix"]
        self.assertEqual(m["UE_BUILD"]["status"], "PASS")
        self.assertEqual(m["UE_CORE_PARITY"]["status"], "PASS")
        self.assertEqual(m["UE_REAL_RHI_RUN"]["status"], "PASS")
        self.assertEqual(m["UE_INTERACTIVE_DEMO"]["status"], "PASS")
        self.assertEqual(m["UE_COLLISION"]["status"], "PASS")
        self.assertEqual(m["UE_MATERIAL_INVARIANTS"]["status"], "PARTIAL")
        self.assertEqual(m["UE_CHAOS_HANDOFF"]["status"], "PARTIAL")
        self.assertEqual(m["UE_PERFORMANCE_MEASURED"]["status"], "PARTIAL")
        self.assertEqual(m["UE_STABILITY"]["status"], "PASS")
        for k in ("UE_THERMAL", "UE_SPH_DIAGNOSTIC", "UE_UNIFORM_PATCH", "UE_OPTIONAL_BACKEND", "UE_PACKAGE"):
            self.assertEqual(m[k]["status"], "NOT_RUN", k)
        self.assertEqual(m["SANITIZERS"]["status"], "PARTIAL")
        self.assertEqual(m["ISOLATION"]["status"], "PASS")
        # Real RHI evidence and screenshots present.
        self.assertTrue(any("Chosen D3D12 Adapter Id = 0" in x for x in ev["real_rhi_demo"]["adapter_lines"]))
        self.assertTrue(all(s["exists"] for s in ev["real_rhi_demo"]["screenshots"]))
        for s in ev["real_rhi_demo"]["screenshots"]:
            self.assertGreater(s["size_bytes"], 100000)
            self.assertEqual(s["sha256"], sha(ROOT / s["path"]))
        self.assertEqual(len(ev["automation"]["tests"]), 4)
        self.assertTrue(all(t["result"] == "Success" for t in ev["automation"]["tests"]))
        self.assertTrue(ev["negative_control_collision_failure"]["detected_atomic_parent_unchanged"])
        self.assertTrue(ev["R1_prep_evidence_preserved"])
        self.assertEqual(ev["preserved_statuses"]["PRODUCTION_INTEGRATION"], "NOT_STARTED_OFF")
        self.assertEqual(ev["preserved_statuses"]["PHYSICAL_CUTTING_LAW"], "NOT_MODELED")
        self.assertEqual(ev["preserved_statuses"]["UE_SPEEDUP"], "NOT_MEASURED")
        self.assertEqual(ev["preserved_statuses"]["SAR_SCHEMA_MATCH"], False)
        self.assertEqual(ev["preserved_statuses"]["GENERAL_MESH_BACKEND"], "EXPERIMENTAL")
        # Prep evidence preserved hash/status.
        prep = json.loads(PREP.read_text(encoding="utf-8"))
        self.assertEqual(prep["status"], "BLOCKED_OWNER_SLOT")
        self.assertEqual(json.loads(R0.read_text(encoding="utf-8"))["status"], "R0_SCOPE_RATIFIED_LOCAL")
        self.assertEqual(ev["owner_decision_packet_preserved"]["json_sha256"], sha(ROOT / "Evidence/spf-sar-owner-decision-packet.json"))
        self.assertEqual(ev["owner_decision_packet_preserved"]["md_path"], "SPF-SAR-OWNER-DECISION-PACKET-1.md")
        self.assertEqual(ev["owner_decision_packet_preserved"]["md_sha256"], sha(ROOT / "SPF-SAR-OWNER-DECISION-PACKET-1.md"))

    def test_benchmark_and_stability_raw_evidence(self):
        b = json.loads(BENCH.read_text(encoding="utf-8"))
        self.assertEqual(b["protocol"]["warmup"], 5)
        self.assertEqual(b["protocol"]["repeats"], 30)
        self.assertEqual(len(b["kernel_adapter_cuts"]), 5)
        for name, v in b["kernel_adapter_cuts"].items():
            self.assertEqual(v["count"], 30, name)
            self.assertEqual(len(v["raw_ms"]), 30)
            self.assertTrue(v["all_ok"])
        self.assertEqual(set(b["bounded_bodies_1_10_100"].keys()), {"1", "10", "100"})
        for k, v in b["bounded_bodies_1_10_100"].items():
            self.assertEqual(len(v["raw_ms"]), 30)
        self.assertEqual(b["frames"]["count"], 120)
        self.assertIsNotNone(b["publication_one_shot"])
        self.assertEqual(b["protocol"]["UE_SPEEDUP"], "NOT_MEASURED")
        ev = json.loads(EV.read_text(encoding="utf-8"))
        stab = ev["stability"]
        self.assertTrue(stab["cycles_complete_600"])
        self.assertEqual(stab["summary"]["done"]["cycles"], 600)
        self.assertEqual(stab["summary"]["cycles_logged"], 600)
        self.assertEqual(stab["summary"]["bad_cycles"], 0)
        self.assertEqual(stab["summary"]["errors"], [])
        self.assertEqual(stab["summary"]["done"]["fragments"], 2)

    def test_runtime_manifest_hashes(self):
        m = json.loads(MANIFEST.read_text(encoding="utf-8"))
        self.assertGreater(len(m["items"]), 20)
        host = Path("C:/Users/Hasee/Desktop/projekt/SPF-UE-Lab")
        for item in m["items"]:
            p = (ROOT / item["path"]) if item["root"] == "SPF" else (host / item["path"])
            self.assertTrue(p.is_file(), item["path"])
            self.assertEqual(sha(p), item["sha256"], item["path"])


if __name__ == "__main__":
    unittest.main()
