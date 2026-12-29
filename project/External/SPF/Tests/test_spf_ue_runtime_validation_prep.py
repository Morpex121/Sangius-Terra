"""Tests for SPF-UE-RUNTIME-VALIDATION-1 R0 ratification and R1 preparation (no UE build/run)."""
from __future__ import annotations

import hashlib
import json
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SPEC = ROOT / "Data/Reference/spf_ue_runtime_validation_spec.json"
R0_EVIDENCE = ROOT / "Evidence/spf-ue-runtime-validation-r0-ratification.json"
R1_EVIDENCE = ROOT / "Evidence/spf-ue-runtime-validation-1.json"
PACKET = ROOT / "Evidence/spf-sar-owner-decision-packet.json"
REGISTER = ROOT / "Integration/SAR/spf-sar-normative-decision-register-2.json"
TEMPLATE = ROOT / "Unreal/SPF-UE-Lab"
HOST = Path("C:/Users/Hasee/Desktop/projekt/SPF-UE-Lab")


def sha(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


class SpfUeRuntimeValidationPrepTests(unittest.TestCase):
    def test_spec_and_r0_ratification(self):
        spec = json.loads(SPEC.read_text(encoding="utf-8"))
        self.assertTrue(spec["created_before_implementation"])
        self.assertEqual(spec["change_log"], [])
        self.assertEqual(spec["baseline"]["spf_pin_required"], "4ccfd92a27baabb7b06f8727b4ebc393cb555c4f")
        self.assertEqual(spec["baseline"]["r0_ratification_commit"], "5128b6dae5fc4d0a18c5dc225128e23d07cbd25c")
        self.assertEqual(spec["slot_policy"]["heavy_ue_work_requires_separate_explicit_owner_slot_for"], "SPF-UE-Lab")
        self.assertTrue(spec["slot_policy"]["absence_of_foreign_processes_is_not_permission"])
        r0 = json.loads(R0_EVIDENCE.read_text(encoding="utf-8"))
        self.assertEqual(r0["status"], "R0_SCOPE_RATIFIED_LOCAL")
        self.assertTrue(all(r0["checks"].values()), r0.get("checks_failed"))
        self.assertEqual(r0["baseline"]["head"], "4ccfd92a27baabb7b06f8727b4ebc393cb555c4f")
        self.assertEqual(r0["baseline"]["NEW_SPF_PIN"], None)
        self.assertEqual(r0["owner_slot_for_ue_heavy_work"]["status"], "BLOCKED_OWNER_SLOT")
        self.assertEqual(r0["ratified_scope"]["production_integration"], "NOT_STARTED_OFF")
        self.assertEqual(r0["ratified_scope"]["heterogeneous_nonconvex_physical"], "NOT ratified; remains explicitly REFUSED_HETEROGENEOUS_VOLUME_TRANSFER_UNPROVEN")
        self.assertTrue(r0["no_ue_build_or_run_performed"])

    def test_decision_packet_readonly(self):
        p = json.loads(PACKET.read_text(encoding="utf-8"))
        self.assertEqual(p["status"], "READ_ONLY_OWNER_DECISION_PREP_NOT_NORMATIVE_PUBLICATION")
        self.assertEqual(p["source_register"]["sha256"], sha(REGISTER))
        self.assertEqual(p["source_register"]["register_status"], "BLOCKED_OWNER_DECISION")
        self.assertTrue(p["no_register_modification"] and p["no_new_normative_pin"] and p["no_normative_publication"])
        self.assertIsNone(p["source_register"]["register_new_pin"])
        self.assertEqual(p["current_canonical_pin"]["commit"], "433341086bc3736dafd903958c085bda9c60a774")
        ids = [e["id"] for e in p["policy_decisions_required"]]
        self.assertEqual(ids, ["F-02", "F-04", "F-05", "F-06", "F-07", "F-09", "F-10", "F-11", "F-12", "F-13"])
        for e in p["policy_decisions_required"]:
            for k in ("minimal_reproducer", "exact_current_clause_and_fixture", "all_alternatives",
                      "register_recommendation", "recommendation_reason", "consequences", "breaking_and_compatibility", "acceptance_test"):
                self.assertIn(k, e, e["id"])
            self.assertTrue(e["all_alternatives"])
        self.assertEqual([e["id"] for e in p["non_policy_defect_clarifications"]], ["F-01", "F-03", "F-08"])
        self.assertEqual(p["preserved_flags"]["SAR_SCHEMA_MATCH"], False)
        self.assertEqual(p["preserved_flags"]["SAR_migration"], "PARTIAL")

    def test_r1_evidence_blocked_owner_slot_no_fake_pass(self):
        ev = json.loads(R1_EVIDENCE.read_text(encoding="utf-8"))
        self.assertEqual(ev["status"], "BLOCKED_OWNER_SLOT")
        self.assertEqual(ev["owner_slot_status"], "BLOCKED_OWNER_SLOT")
        self.assertFalse(ev["owner_slot_preflight"]["allocated"])
        self.assertEqual(ev["R1_ue_validation"]["UE_CORE_RUNTIME_VERIFIED_SCOPED"], "NOT_ACHIEVED_BLOCKED_OWNER_SLOT")
        self.assertTrue(all(ev["checks"].values()), ev.get("checks_failed"))
        m = ev["status_matrix"]
        self.assertEqual(m["SPF_NATIVE_REGRESSION"]["status"], "PASS")
        for k in ("UE_BUILD", "UE_CORE_PARITY", "UE_MATERIAL_INVARIANTS", "UE_CHAOS_HANDOFF", "UE_COLLISION",
                  "UE_REAL_RHI_RUN", "UE_INTERACTIVE_DEMO", "UE_OPTIONAL_BACKEND", "UE_PERFORMANCE_MEASURED", "UE_STABILITY"):
            self.assertEqual(m[k]["status"], "BLOCKED_OWNER_SLOT", k)
        for k in ("UE_THERMAL", "UE_SPH_DIAGNOSTIC", "UE_UNIFORM_PATCH", "UE_PACKAGE"):
            self.assertEqual(m[k]["status"], "NOT_RUN", k)
        self.assertEqual(m["SANITIZERS"]["status"], "PARTIAL")
        self.assertEqual(m["ISOLATION"]["status"], "PASS")
        self.assertTrue(ev["preserved_statuses"])
        self.assertEqual(ev["preserved_statuses"]["PRODUCTION_INTEGRATION"], "NOT_STARTED_OFF")
        self.assertEqual(ev["preserved_statuses"]["UE_SPEEDUP"], "NOT_MEASURED")
        self.assertEqual(ev["preserved_statuses"]["SAR_SCHEMA_MATCH"], False)
        # Source template exists and staged host (if present in this environment) matches manifest.
        self.assertTrue((TEMPLATE / "SPFUELab.uproject").is_file())
        self.assertTrue((TEMPLATE / "Source/SPFUELab/Public/SangiusMatterRuntimeAdapter.h").is_file())
        self.assertTrue((TEMPLATE / "Source/SPFUELab/Private/SangiusMatterLabGameMode.cpp").is_file())
        self.assertTrue((TEMPLATE / "Source/SPFUELab/Private/SangiusMatterLabTests.cpp").is_file())
        self.assertTrue((ROOT / "Tools/prepare_spf_ue_lab.py").is_file())
        self.assertTrue((ROOT / "Tools/build_spf_ue_lab.ps1").is_file())
        if (HOST / "HostManifest.json").is_file():
            hm = json.loads((HOST / "HostManifest.json").read_text(encoding="utf-8"))
            self.assertEqual(hm["spf_pinned_commit"], "4ccfd92a27baabb7b06f8727b4ebc393cb555c4f")
            self.assertEqual(hm["r0_ratification_commit"], "5128b6dae5fc4d0a18c5dc225128e23d07cbd25c")
            self.assertEqual(hm["status"], "HOST_PREPARED_SOURCE_ONLY_BLOCKED_OWNER_SLOT")
            self.assertTrue(hm["no_ue_build_or_run_performed"])


if __name__ == "__main__":
    unittest.main()
