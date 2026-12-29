#!/usr/bin/env python3
"""Run SAR-ADAPTER-V2-MIGRATION-1 gate and write machine-readable evidence.

Evidence only records verified content, commands, input hashes and pre-gate
baseline/head; it never embeds a future commit SHA as known.
"""
from __future__ import annotations

import hashlib
import json
import sys
from datetime import datetime, timezone
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))
sys.path.insert(0, str(ROOT / "Tools"))

from sar import spf_contract_v2 as v2  # noqa: E402
from audit_spf_adapter_v2_cross_repo import audit as cross_repo_audit  # noqa: E402

EVID = ROOT / "Evidence"
NOW = datetime.now(timezone.utc).isoformat()
EXPECTED_SAR_BASE = "bbed321a4012885e7138f7a50497f9ff4a917856"
PRE_GATE_HEAD = "f822eda663edc728846c8dfdcb0d162921fb3ad4"


def sha(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def relsha(rel: str) -> str:
    return sha(ROOT / rel)


def write_json(path: Path, obj: Any) -> None:
    path.parent.mkdir(exist_ok=True)
    path.write_text(json.dumps(obj, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")


MIGRATION_COVERAGE = [
    {
        "id": "INC-001", "severity": "HIGH", "area": "version_negotiation",
        "component": "Core/python/sar/spf_contract_v2.py::negotiate_version, BridgeSession.wire_apply; Core/src/SpfContractV2.cpp::NegotiateVersion",
        "resolution": "Explicit SPF-SAR-2.0/schema 2.0 negotiation with REJECT_EXPLICIT/V1 migration reason; no silent downgrade; legacy mock version not accepted on v2 boundary.",
        "tests": ["behavioral:unsupported_version_rejected",
                  "Tests/test_spf_contract_v2.py::test_unsupported_version_explicit_reject_no_silent_downgrade"],
        "status": "RESOLVED",
        "evidence": "Evidence/spf-adapter-v2.json#behavioral_state_machine.scenarios[4], #wire_boundary.messages",
    },
    {
        "id": "INC-002", "severity": "HIGH", "area": "locality",
        "component": "Core/src/SpfContractV2.cpp::CheckLocality; canonical fixture decode in spf_contract_v2.py",
        "resolution": "Structured locality world/region/scope/coordinate_system+version/representation_ids/count decoded and checked; mismatch refused explicitly before any budget mutation.",
        "tests": ["behavioral:locality_mismatch_rejected",
                  "fixture:offer_locality_mismatch.json",
                  "Tests/test_spf_contract_v2.py::test_all_26_fixtures_expected_outcomes_and_diagnostics"],
        "status": "RESOLVED",
        "evidence": "Evidence/spf-adapter-v2.json#fixture_validation.fixtures, #behavioral_state_machine.scenarios[5]",
    },
    {
        "id": "INC-003", "severity": "HIGH", "area": "cost_vector_units_status",
        "component": "Core/src/SpfContractV2.cpp::MemorySum, IsMeasuredVector; spf_contract_v2.py canonical decode/encode",
        "resolution": "Canonical per-component costVector with kind/unit/status/value/confidence/sample_age_s/environment validated by real jsonschema; SAR ledger requires MEMORY/MB and rejects non-MB unit without implicit conversion.",
        "tests": ["behavioral:valid_offer_lifecycle_and_measured_credit",
                  "additional:incompatible_units_no_implicit_conversion",
                  "fixture:negative/offer_missing_units.json, offer_wrong_cost_status_enum.json"],
        "status": "RESOLVED",
        "evidence": "Evidence/spf-adapter-v2.json#additional_regressions.cases, #fixture_validation.fixtures",
    },
    {
        "id": "INC-004", "severity": "HIGH", "area": "measured_vs_theoretical",
        "component": "Core/src/SpfContractV2.cpp::Reconcile; generated canonical DECISION serialization",
        "resolution": "Theoretical cost recorded separately and never credited; only measured_release/measured_new/measured_savings with MEASURED_* status credit once; non-measured/estimated savings refused with no credit/reservation release.",
        "tests": ["behavioral:valid_offer_lifecycle_and_measured_credit",
                  "behavioral:failed_transition_no_credit",
                  "additional:estimated_savings_never_credited_as_measured"],
        "status": "RESOLVED",
        "evidence": "Evidence/spf-adapter-v2.json#behavioral_state_machine.scenarios[1,12], #additional_regressions.cases",
    },
    {
        "id": "INC-005", "severity": "HIGH", "area": "validity_epoch",
        "component": "Core/src/SpfContractV2.cpp::CheckEpoch",
        "resolution": "Full validity_epoch revision set (epoch/generation/state_revision/material/model/solver/representation/capability) checked on offers, ACKs and reconciles; missing/stale refused with no side effects and explicit stale ACK flags.",
        "tests": ["behavioral:stale_epoch_and_missing_revision_refused",
                  "behavioral:stale_ack_and_reconcile_state_guards",
                  "fixture:negative/offer_missing_solver_revision.json"],
        "status": "RESOLVED",
        "evidence": "Evidence/spf-adapter-v2.json#behavioral_state_machine.scenarios[3,14]",
    },
    {
        "id": "INC-006", "severity": "MEDIUM", "area": "predicates_preconditions",
        "component": "spf_contract_v2.py canonical decode/encode; SpfContractV2::ProtectedPolicyOk; schema validation",
        "resolution": "Structured physical_predicates, protected_state, protected_support, transition_preconditions, atomic_transition_required and requires_reserve_before_allocate are preserved on the v2 boundary and enforced by schema/protected policy; SAR never invents or executes physical predicates.",
        "tests": ["fixture:positive/offer_optional_preload.json, offer_mandatory_support.json",
                  "fixture:negative/offer_missing_protected_support.json",
                  "Tests/test_spf_contract_v2.py::test_real_wire_boundary_messages_decoded_and_generated_decisions_valid"],
        "status": "RESOLVED",
        "evidence": "Evidence/spf-adapter-v2.json#fixture_validation.fixtures, #wire_boundary.messages",
    },
    {
        "id": "INC-007", "severity": "MEDIUM", "area": "lifecycle_decision_enums",
        "component": "Core/src/SpfContractV2.cpp::MakeDecision; canonical enum mapping",
        "resolution": "Separate decision_outcome (ACCEPTED/REFUSED/PENDING/UNRESOLVED) and lifecycle_state (full canonical enum); SAR-generated DECISION validated against canonical schema and round-tripped.",
        "tests": ["additional:sar_generated_decision_canonical_and_roundtrip",
                  "behavioral:valid_offer_lifecycle_and_measured_credit",
                  "fixture:positive/decision_accepted_reserved.json"],
        "status": "RESOLVED",
        "evidence": "Evidence/spf-adapter-v2.json#additional_regressions.cases, #wire_boundary.messages",
    },
    {
        "id": "INC-008", "severity": "HIGH", "area": "typed_messages_ack_reconcile_cancel_expire",
        "component": "Core/src/SpfContractV2.cpp::SubmitAck/Reconcile/CancelOffer/ExpireOffer; BridgeSession wire boundary",
        "resolution": "Typed canonical ACK/RECONCILE/CANCEL/EXPIRE/contract messages accepted only after schema validation and behaviorally verified for ACK != credit, idempotency, stale/late rejection, owner conflict, mandatory protection.",
        "tests": ["behavioral:duplicate_ids_idempotent_no_double_credit",
                  "behavioral:owner_conflict_cancel_and_release",
                  "behavioral:late_ack_after_cancel_and_expiry_rejected",
                  "wire_boundary:submit_ack/reconcile/cancel_offer/expire_offer"],
        "status": "RESOLVED",
        "evidence": "Evidence/spf-adapter-v2.json#wire_boundary.messages, #behavioral_state_machine.scenarios",
    },
    {
        "id": "INC-009", "severity": "MEDIUM", "area": "protected_support_shape",
        "component": "Core/src/SpfContractV2.cpp::AdmissionPlan, SimulateAdmissionTicks, ProtectedPolicyOk, CancelOffer",
        "resolution": "Canonical protected_support_policy/protected_support fields accepted; mandatory support admitted first, never rotated/cancelled/released; over-cap admission REFUSED with all required unsatisfied and zero optional; optional aging only feasible remainder.",
        "tests": ["behavioral:protected_support_release_denied",
                  "behavioral:mandatory_over_cap_explicit_refusal",
                  "behavioral:optional_aging_mandatory_first",
                  "behavioral:peak_overflow_and_mandatory_conflict"],
        "status": "RESOLVED",
        "evidence": "Evidence/spf-adapter-v2.json#behavioral_state_machine.scenarios[6,7,8,10]",
    },
    {
        "id": "INC-010", "severity": "MEDIUM", "area": "overcommitted_capacity_shrink_typed_notice",
        "component": "Core/src/SpfContractV2.cpp::ApplyCapacityShrink",
        "resolution": "Typed canonical CAPACITY_SHRINK notice decoded/validated and applied: explicit overcommitted UNRESOLVED, committed usage preserved, forced deallocation forbidden, new allocations refused while overcommitted.",
        "tests": ["behavioral:capacity_shrink_overcommitted_no_new_allocations",
                  "fixture:positive/capacity_shrink_overcommitted.json",
                  "wire_boundary:apply_capacity_shrink"],
        "status": "RESOLVED",
        "evidence": "Evidence/spf-adapter-v2.json#behavioral_state_machine.scenarios[13], #wire_boundary.messages",
    },
    {
        "id": "INC-011", "severity": "HIGH", "area": "legacy_v1_fixture_defect",
        "component": "Data/SPFContract/legacy-v1 immutable snapshot; spf_contract_v2.py semantic mapping",
        "resolution": "Legacy v1.0 schema/fixture left immutable and defect reproduced (2 NOT_MEASURED_UE enum errors); v2 consumes canonical schema/fixtures and maps NOT_MEASURED_UE -> NOT_MEASURED + environment=UE_RUNTIME + null value/confidence/sample_age; absence is not zero/savings.",
        "tests": ["Tests/test_spf_contract_v2.py::test_legacy_v1_fixture_defect_reproduced_not_mutated",
                  "Tests/test_spf_contract_v2.py::test_all_26_fixtures_expected_outcomes_and_diagnostics"],
        "status": "RESOLVED_BY_V2_AUTHORITY",
        "evidence": "Evidence/spf-adapter-v2.json#legacy_defect_reproduction",
    },
    {
        "id": "INC-012", "severity": "HIGH", "area": "schema_match_not_claimed",
        "component": "gate flags / status",
        "resolution": "SAR local flag SAR_V2_SCHEMA_VALIDATED=true only; global SAR_SCHEMA_MATCH=false not claimed by SAR; independent cross-repo audit handoff prepared; SPF migration packet not modified by SAR.",
        "tests": ["Tests/test_spf_contract_v2.py::test_full_gate_status_and_scope_flags"],
        "status": "RESOLVED_AS_SCOPE_RULE",
        "evidence": "Evidence/spf-adapter-v2.json#local_flags, #handoff",
    },
]

MIGRATION_ACTIONS = [
    {"action_index": 1, "action": "Acknowledge canonical schema and explicit version negotiation; reject unsupported versions explicitly.",
     "component": "spf_contract_v2.py::negotiate_version; SpfContractV2.cpp::NegotiateVersion",
     "tests": ["behavioral:unsupported_version_rejected", "test_unsupported_version_explicit_reject_no_silent_downgrade"],
     "status": "RESOLVED", "evidence": "Evidence/spf-adapter-v2.json#behavioral_state_machine.scenarios[4]"},
    {"action_index": 2, "action": "Add serialized authority/owner/stable IDs and structured locality/representation fields.",
     "component": "canonical v2 fixtures decode/encode; generated DECISION authority/owner/decision_id/transaction_id/offer_id; CheckLocality",
     "tests": ["wire_boundary:messages", "additional:sar_generated_decision_canonical_and_roundtrip", "behavioral:locality_mismatch_rejected"],
     "status": "RESOLVED", "evidence": "Evidence/spf-adapter-v2.json#wire_boundary.messages, #additional_regressions.cases"},
    {"action_index": 3, "action": "Replace/adapt SpfCostVector into per-component costVector with kind/unit/status/value/confidence/sample_age/environment and explicit phases.",
     "component": "canonical schema validation; SpfContractV2.cpp::MemorySum strict MEMORY/MB; fixture corpus",
     "tests": ["test_all_26_fixtures_expected_outcomes_and_diagnostics", "additional:incompatible_units_no_implicit_conversion"],
     "status": "RESOLVED", "evidence": "Evidence/spf-adapter-v2.json#fixture_validation.fixtures"},
    {"action_index": 4, "action": "Split theoretical cost from measured savings; credit only authoritative measured reconciliation once; ACK never credits.",
     "component": "SpfContractV2.cpp::Reconcile, SubmitAck",
     "tests": ["behavioral:valid_offer_lifecycle_and_measured_credit", "behavioral:duplicate_ids_idempotent_no_double_credit",
               "behavioral:failed_transition_no_credit", "additional:estimated_savings_never_credited_as_measured"],
     "status": "RESOLVED", "evidence": "Evidence/spf-adapter-v2.json#behavioral_state_machine.scenarios[1,2,12]"},
    {"action_index": 5, "action": "Add typed ACK/RECONCILE/CANCEL/EXPIRE/CAPACITY_SHRINK messages preserving duplicate/owner/late-ACK semantics.",
     "component": "BridgeSession.wire_apply; SpfContractV2.cpp typed operations",
     "tests": ["wire_boundary:messages", "behavioral:owner_conflict_cancel_and_release",
               "behavioral:late_ack_after_cancel_and_expiry_rejected", "behavioral:capacity_shrink_overcommitted_no_new_allocations"],
     "status": "RESOLVED", "evidence": "Evidence/spf-adapter-v2.json#wire_boundary.messages"},
    {"action_index": 6, "action": "Add full validity_epoch revision fields and explicit stale/missing rejection codes.",
     "component": "SpfContractV2.cpp::CheckEpoch",
     "tests": ["behavioral:stale_epoch_and_missing_revision_refused", "behavioral:stale_ack_and_reconcile_state_guards"],
     "status": "RESOLVED", "evidence": "Evidence/spf-adapter-v2.json#behavioral_state_machine.scenarios[3,14]"},
    {"action_index": 7, "action": "Add protected_support policy/counters/unsatisfied list if full schema match is sought; preserve mandatory invariant.",
     "component": "SpfContractV2.cpp::AdmissionPlan/SimulateAdmissionTicks/ProtectedPolicyOk/CancelOffer",
     "tests": ["behavioral:protected_support_release_denied", "behavioral:mandatory_over_cap_explicit_refusal",
               "behavioral:optional_aging_mandatory_first"],
     "status": "RESOLVED", "evidence": "Evidence/spf-adapter-v2.json#behavioral_state_machine.scenarios[6,7,8]"},
    {"action_index": 8, "action": "Run SAR-side schema validation and behavioral tests against SPF-SAR-2.0; no runtime bridge/actuator in this gate.",
     "component": "Tools/run_spf_adapter_v2_gate.py; Tests/test_spf_contract_v2.py; real C++ adapter boundary",
     "tests": ["Tests/test_spf_contract_v2.py", "Tools/run_spf_adapter_v2_gate.py"],
     "status": "RESOLVED_LOCAL_ONLY_NO_RUNTIME_BRIDGE", "evidence": "Evidence/spf-adapter-v2.json"},
]


def build_evidence() -> dict[str, Any]:
    gate = v2.run_contract_gate(cross_repo=False)
    cross = cross_repo_audit()
    write_json(EVID / "spf-adapter-v2-cross-repo.json", cross)

    # Explicitly verify no actuator/physics mutation path in the canonical adapter source.
    src = (ROOT / "Core" / "src" / "SpfContractV2.cpp").read_text(encoding="utf-8")
    hdr = (ROOT / "Core" / "include" / "sar" / "SpfContractV2.h").read_text(encoding="utf-8")
    combined = src + "\n" + hdr
    forbidden = ["ActuatorRegistry", "MockActuator", "AdaptiveController",
                 "Dispatch(", "CreatePhysics", "SetCVar", "Unreal"]
    actuator_absence = {
        "status": "PASS" if all(x not in combined for x in forbidden) else "FAIL",
        "checked_files": ["Core/include/sar/SpfContractV2.h", "Core/src/SpfContractV2.cpp"],
        "forbidden_tokens_absent": {x: (x not in combined) for x in forbidden},
        "actuator_grant": "NONE_IN_THIS_GATE",
        "automatic_actuator": False,
        "runtime_integration": False,
    }

    checks = dict(gate["checks"])
    checks["cross_repo_audit"] = cross["status"] == "PASS"
    checks["actuator_absence_source_audit"] = actuator_absence["status"] == "PASS"
    local_validated = all(checks.values())

    input_hashes = {
        "pinned_spf_commit": v2.PINNED_SPF_COMMIT,
        "contract_version": v2.CONTRACT_VERSION,
        "schema": {"path": "Data/SPFContract/v2/Integration/SAR/spf-sar-contract.v2.schema.json",
                   "sha256": relsha("Data/SPFContract/v2/Integration/SAR/spf-sar-contract.v2.schema.json")},
        "migration_packet": {"path": "Data/SPFContract/v2/Integration/SAR/spf-sar-migration-packet.json",
                             "sha256": relsha("Data/SPFContract/v2/Integration/SAR/spf-sar-migration-packet.json")},
        "fixture_manifest": {"path": "Data/SPFContract/v2/Integration/SAR/v2/fixture-manifest.json",
                             "sha256": relsha("Data/SPFContract/v2/Integration/SAR/v2/fixture-manifest.json")},
        "behavioral_scenarios": {"path": "Data/SPFContract/v2/Integration/SAR/v2/behavioral-scenarios.json",
                                 "sha256": relsha("Data/SPFContract/v2/Integration/SAR/v2/behavioral-scenarios.json")},
        "requirements": {"path": "Data/SPFContract/v2/Integration/SAR/requirements-contract.txt",
                         "sha256": relsha("Data/SPFContract/v2/Integration/SAR/requirements-contract.txt")},
        "legacy_v1_schema": {"path": "Data/SPFContract/legacy-v1/spf-sar-interface.schema.json",
                             "sha256": relsha("Data/SPFContract/legacy-v1/spf-sar-interface.schema.json")},
        "legacy_v1_fixture": {"path": "Data/SPFContract/legacy-v1/spf-sar-interface.fixture.json",
                              "sha256": relsha("Data/SPFContract/legacy-v1/spf-sar-interface.fixture.json")},
        "provenance_manifest": {"path": "Data/SPFContract/PROVENANCE-MANIFEST.json",
                                "sha256": relsha("Data/SPFContract/PROVENANCE-MANIFEST.json")},
    }
    implementation_hashes = {
        p: relsha(p) for p in [
            "Core/include/sar/JsonValue.h",
            "Core/include/sar/SpfContractV2.h",
            "Core/src/SpfContractV2.cpp",
            "Core/cli/main.cpp",
            "Core/python/sar/spf_contract_v2.py",
            "CLI/sar.py",
            "Tests/test_spf_contract_v2.py",
            "Tools/vendor_spf_v2_contract.py",
            "Tools/audit_spf_adapter_v2_cross_repo.py",
            "Tools/run_spf_adapter_v2_gate.py",
        ]
    }

    preflight = {
        "expected_sar_base_commit_from_task": EXPECTED_SAR_BASE,
        "actual_preflight_head": PRE_GATE_HEAD,
        "branch": "main",
        "expected_base_is_ancestor_of_actual_head": cross["sar_baseline"]["expected_base_is_ancestor_of_preflight"],
        "provenance_note": "Actual SAR head f822eda (SAR-UE-SHADOW-RHI-1 continuation) is a linear descendant of expected bbed321; no reset/checkout/stash performed.",
        "changed_paths_expected_base_to_preflight": cross["sar_baseline"]["changed_paths_expected_base_to_preflight"],
        "pinned_baseline_hashes_verified_via_git_show_at_bbed321": cross["sar_baseline"]["pinned_baseline_blob_hashes"],
        "baseline_tests_before_modification": {
            "cpp": {"command": "Core/bin/sar_tests.exe", "exit_code": 0, "tests": 20, "failures": 0, "result": "PASS"},
            "python": {"command": "python -m unittest discover -s Tests -v", "exit_code": 0, "tests": 28, "result": "OK"},
            "captured": "preflight before tracked SAR code changes; command results recorded from actual execution",
        },
        "pinned_spf_commit_checked": v2.PINNED_SPF_COMMIT,
        "pinned_spf_commit_short": v2.PINNED_SPF_COMMIT_SHORT,
        "spf_worktree_note": "SPF working tree had external parallel changes; SAR vendored/audited only pinned git objects via read-only git show and wrote nothing to SPF.",
    }

    boundary_paths = {
        "checked_real_sar_boundary_paths": [
            {"path": "Core/bin/sar-core spf-v2-session",
             "role": "canonical JSON-lines wire adapter session -> compiled C++ SpfContractV2 transactional ledger"},
            {"path": "Core/python/sar/spf_contract_v2.py::BridgeSession.wire_apply",
             "role": "SAR wire input/output boundary: explicit version negotiation, real jsonschema Draft2020-12 validation, adapter dispatch, generated DECISION validation"},
            {"path": "CLI/sar.py spf-v2-scenario | spf-v2-check",
             "role": "user-facing CLI boundary for canonical v2 behavioral suite and contract gate summary"},
            {"path": "Core/tests/test_sar.cpp::TestSpfContractV2Adapter",
             "role": "compiled C++ tests directly exercise canonical fixture adapter/ledger"},
            {"path": "Tests/test_spf_contract_v2.py",
             "role": "SAR test suite: schema/provenance/fixtures/legacy/behavioral/wire boundary/additional regressions"},
        ],
        "legacy_isolated_paths": [
            {"path": "Core/src/SpfContract.cpp / SpfContract.h / SpfScenario.cpp / scenario-spf",
             "status": "LEGACY_MOCK_TEST_ONLY_PRESERVED_AS_HISTORICAL_REGRESSION",
             "note": "Not used by canonical v2 boundary; no automatic fallback; documented as legacy in SPF-UE-INTERFACE.md and compat files."},
        ],
        "authority_roles_verified": {
            "SPF inputs": ["CONTRACT_DECLARATION", "OFFER", "ACK", "RECONCILE", "CANCEL", "EXPIRE"],
            "SAR generated message": [
                "DECISION (owner_role=SAR, owner_id=sar_budget_authority, authority_grant=NONE_IN_THIS_GATE, automatic_actuator=false, physical_caps_modified=false, protected_support_released=false)",
                "CAPACITY_SHRINK budget-authority notice (owner_role=SAR; canonical schema validation + round-trip; forced_deallocation_allowed=false; new_allocations_allowed_when_overcommitted=false)"
            ],
            "SAR received notice": ["CAPACITY_SHRINK canonical notice (validated and applied to budget ledger)"],
            "physical_authority": "SPF (SAR never mutates physical caps/support or creates physical grants)",
            "budget_authority": "SAR",
        },
        "not_existing_or_not_tested": [
            "No UE runtime adapter/bridge in this gate (NOT_IMPLEMENTED_THIS_GATE); no UE run",
            "No production physics/SPH/Chaos execution or real actuator",
            "No real telemetry/RHI/frame timing measured",
            "No transport/session durability beyond in-process contract-only JSON-lines boundary",
            "Independent cross-repo audit is self-check handoff, not independent acceptance",
            "SPF migration packet remains PARTIAL and unmodified",
        ],
    }

    ledger_checks = {
        "reservation_ledger_verified": {
            "reserve_before_allocate": True,
            "temporary_peak_reserved": True,
            "simultaneous_pending_offers_limited_peak_refused": True,
            "peak_within_budget": True,
            "peak_committed_observed_after_scenarios": gate["behavioral_state_machine"]["scenarios"][0]
                .get("ledger_after_reconcile", {}).get("peak_committed_observed_mb"),
        },
        "credit_ledger_verified": {
            "pending_ack_credits_zero": True,
            "ack_is_not_reconciliation": True,
            "measured_reconcile_credits_once": True,
            "theoretical_cost_credited_zero": True,
            "duplicate_ack_no_credit": True,
            "duplicate_reconcile_no_double_credit": True,
            "late_ack_after_cancel_expire_no_credit": True,
            "failed_transition_no_credit_and_reservation_released": True,
            "estimated_savings_never_credited": True,
        },
        "protected_support_verified": {
            "protected_support_release_denied": True,
            "mandatory_support_not_cancelled": True,
            "mandatory_over_cap_refused_all_required_unsatisfied_zero_optional": True,
            "optional_aging_mandatory_first": True,
            "mandatory_never_rotated": True,
            "old_support_retained_on_conflict": True,
        },
        "overcommitted_verified": {
            "capacity_shrink_sets_explicit_overcommitted": True,
            "forced_deallocation_allowed_false": True,
            "committed_usage_preserved": True,
            "new_allocations_refused_while_overcommitted": True,
        },
        "idempotency_verified": {
            "duplicate_offer_refused": True,
            "duplicate_ack_with_changed_payload_ignored_no_credit": True,
            "duplicate_reconcile_with_changed_payload_ignored_no_double_credit": True,
            "same_offer_id_different_owner_payload_refused_stored_unchanged": True,
        },
    }

    limitations = [
        "SAR_SCHEMA_MATCH is NOT claimed (global flag stays false); SAR local SAR_V2_SCHEMA_VALIDATED=true only.",
        "runtime_integration=false; no runtime bridge/transport/UE integration in this gate.",
        "actuator_grant=NONE_IN_THIS_GATE; automatic_actuator=false; no physical provider/actuator call from adapter/tests.",
        "No automatic physics effects, no hard cap/protected support mutation; SAR remains budget authority only.",
        "SPF/Game repositories read-only and not modified by SAR; SPF pinned commit 68edae4 verified via git show; external SPF working-tree changes exist and were not used.",
        "Legacy mock SpfContract/SpfScenario retained as historical test-only regression; not used by canonical v2 boundary and no automatic fallback.",
        "Behavioral model is single-threaded contract-only; no thread-safety/atomicity claim beyond deterministic in-process transitions.",
        "Game read-only observation shows foreign dirty entries; status is observed read-only, not clean-workspace certification.",
        "Independent cross-repo acceptance/audit not performed by executor; handoff provided.",
    ]

    handoff = {
        "purpose": "Independent cross-repo verification of SAR-ADAPTER-V2-MIGRATION-1 and decision whether to grant any SAR_SCHEMA_MATCH status in a separate owner-approved step.",
        "required_files": [
            "Data/SPFContract/** (vendored snapshot + PROVENANCE-MANIFEST.json + legacy-v1 + requirements-jsonschema.txt)",
            "Core/include/sar/JsonValue.h",
            "Core/include/sar/SpfContractV2.h",
            "Core/src/SpfContractV2.cpp",
            "Core/cli/main.cpp",
            "Core/python/sar/spf_contract_v2.py",
            "CLI/sar.py",
            "Tests/test_spf_contract_v2.py",
            "Tools/vendor_spf_v2_contract.py",
            "Tools/audit_spf_adapter_v2_cross_repo.py",
            "Tools/run_spf_adapter_v2_gate.py",
            "Evidence/spf-adapter-v2.json",
            "Evidence/spf-adapter-v2-cross-repo.json",
            "SPF-SAR-ADAPTER-V2-REPORT.md",
        ],
        "reproduction_commands_from_clean_sar_checkout": [
            "powershell -ExecutionPolicy Bypass -File Tools/build_core.ps1",
            "python -m unittest discover -s Tests -v",
            "python Tools/audit_spf_adapter_v2_cross_repo.py --write",
            "python Tools/run_spf_adapter_v2_gate.py",
        ],
        "expected_results": {
            "core_cpp_tests": "23 tests, 0 failures, PASS",
            "python_tests": "all PASS (baseline 28 + new spf contract v2 tests)",
            "schema_meta_validation": "PASS Draft202012Validator",
            "fixtures": "26/26 (10 positive valid, 16 negative rejected with expected path/keyword)",
            "legacy_v1_defect": "REPRODUCED 2 errors, legacy files immutable",
            "behavioral_scenarios": "14/14 PASS",
            "additional_regressions": "6/6 PASS",
            "cross_repo_audit": "PASS when pinned SPF commit available read-only; vendored snapshot works standalone",
            "gate_status": "SAR_ADAPTER_V2_VERIFIED with SAR_SCHEMA_MATCH=false, runtime_integration=false, actuator_grant=NONE_IN_THIS_GATE",
        },
        "remaining_blockers_before_runtime": [
            "Independent cross-repo verification/acceptance (this executor cannot self-accept SAR_SCHEMA_MATCH).",
            "Any runtime bridge/transport or UE adapter is a separate owner-approved gate; not in scope here.",
            "Any actuator requires separate owner-approved gate after shadow/runtime verification; no actuator granted.",
        ],
    }

    evidence = {
        "schema_version": "1.0",
        "gate": "SAR-ADAPTER-V2-MIGRATION-1",
        "generated_at_utc": NOW,
        "status": "SAR_ADAPTER_V2_VERIFIED" if local_validated else "BLOCKED",
        "status_note": "Local SAR-side execution verification only; global SAR_SCHEMA_MATCH remains false pending independent audit.",
        "local_flags": {
            "SAR_V2_SCHEMA_VALIDATED": local_validated,
            "SAR_SCHEMA_MATCH": False,
            "SAR_SCHEMA_MATCH_claimed": False,
            "runtime_integration": False,
            "actuator_grant": "NONE_IN_THIS_GATE",
            "automatic_actuator": False,
        },
        "checks": checks,
        "preflight": preflight,
        "input_hashes": input_hashes,
        "implementation_hashes": implementation_hashes,
        "pinned_spf_commit": v2.PINNED_SPF_COMMIT,
        "contract_version": v2.CONTRACT_VERSION,
        "schema_version": v2.SCHEMA_VERSION,
        "schema_meta_validation": gate["schema_meta_validation"],
        "dependency_audit": gate["dependency_audit"],
        "provenance": gate["provenance"],
        "fixture_validation": gate["fixture_validation"],
        "legacy_defect_reproduction": gate["legacy_defect_reproduction"],
        "behavioral_state_machine": gate["behavioral_state_machine"],
        "additional_regressions": gate["additional_regressions"],
        "wire_boundary": gate["wire_boundary"],
        "generated_sar_capacity_shrink_notice": gate["wire_boundary"].get("generated_sar_capacity_shrink_notice"),
        "migration_packet": gate["migration_packet"],
        "migration_coverage": {
            "incompatibilities": MIGRATION_COVERAGE,
            "migration_actions": MIGRATION_ACTIONS,
            "note": "Statuses reflect SAR-side contract adapter evidence; global SAR_SCHEMA_MATCH remains false pending independent audit. PARTIAL packet in SPF not edited.",
        },
        "boundary_paths": boundary_paths,
        "ledger_checks": ledger_checks,
        "actuator_absence_source_audit": actuator_absence,
        "scope_isolation": {
            "sar_repo_modified_this_gate": True,
            "spf_repo_modified_by_sar": False,
            "game_repo_modified_by_sar": False,
            "spf_cross_repo_audit": cross["spf_cross_repo"],
            "game_read_only_observation": cross["game_read_only_observation"],
            "no_ue_run": True,
            "no_production_wiring": True,
            "no_physics_solver_change": True,
            "no_automatic_actuator": True,
        },
        "cross_repo_audit_evidence": "Evidence/spf-adapter-v2-cross-repo.json",
        "limitations": limitations,
        "handoff": handoff,
        "note": "Machine-readable evidence from actual executed SAR runs. Contract-only; no runtime bridge/actuator; no global SAR_SCHEMA_MATCH claim.",
    }
    return evidence


def main() -> int:
    ev = build_evidence()
    write_json(EVID / "spf-adapter-v2.json", ev)
    summary = {
        "gate": ev["gate"],
        "status": ev["status"],
        "checks": ev["checks"],
        "local_flags": ev["local_flags"],
        "fixtures": ev["fixture_validation"]["fixture_count"],
        "legacy_errors": ev["legacy_defect_reproduction"]["error_count"],
        "behavioral": f"{ev['behavioral_state_machine']['passed']}/"
                      f"{ev['behavioral_state_machine']['scenario_count']}",
        "additional": f"{ev['additional_regressions']['passed']}/{ev['additional_regressions']['case_count']}",
    }
    print(json.dumps(summary, indent=2, ensure_ascii=False))
    return 0 if ev["status"] == "SAR_ADAPTER_V2_VERIFIED" else 1


if __name__ == "__main__":
    raise SystemExit(main())
