#!/usr/bin/env python3
"""Build SPF-SAR-CONTRACT-HARDENING-1 (SPF-SAR-2.1) canonical artifacts.

This script never touches SAR or Game. Pinned legacy v1.0 and SPF-SAR-2.0
artifacts stay byte-identical in history; v2.1 is published separately in
Integration/SAR/v2.1/ with explicit versioning, semantic rules, fixtures,
behavioral scenarios, trace matrix and migration packet.
"""
from __future__ import annotations

import copy
import hashlib
import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Tools"))
import build_sar_contract_v2 as old  # noqa: E402

SAR_DIR = ROOT / "Integration" / "SAR"
V21_DIR = SAR_DIR / "v2.1"
POS_DIR = V21_DIR / "fixtures" / "positive"
NEG_DIR = V21_DIR / "fixtures" / "negative"
RAW_DIR = V21_DIR / "fixtures" / "raw_invalid"
SCHEMA_PATH = SAR_DIR / "spf-sar-contract.v2.1.schema.json"
RESULT_SCHEMA_PATH = SAR_DIR / "spf-sar-operation-result.v2.1.schema.json"
SEMANTIC_PATH = SAR_DIR / "spf-sar-semantic-spec.v2.1.json"
MIGRATION_PATH = SAR_DIR / "spf-sar-migration-packet.v2.1.json"
MANIFEST_PATH = V21_DIR / "fixture-manifest.json"
BEHAVIORAL_PATH = V21_DIR / "behavioral-scenarios.json"
TRACE_PATH = V21_DIR / "trace-matrix.json"

SCHEMA_VERSION = "2.1"
CONTRACT_VERSION = "SPF-SAR-2.1"
MAX_SAFE_INT = 9007199254740991
SAR_AUDITED_TARGET = "e08ef546598be8f220457fa54bff06a95493d32f"
SAR_HISTORICAL_BASELINE = "bbed321a4012885e7138f7a50497f9ff4a917856"
SPF_CONTRACT_BASELINE = "68edae4ad49508b4877595a1544a983bade03a01"
SPF_SOURCE_SNAPSHOT = "de595b56cc575e41d6549271fbfd3178204b9417"


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: Path) -> str:
    return sha256_bytes(path.read_bytes())


def write_json(path: Path, obj: object) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    # Canonical deterministic formatting; repository uses * -text so bytes stay exact.
    path.write_bytes((json.dumps(obj, indent=2, ensure_ascii=False, sort_keys=False) + "\n").encode("utf-8"))


def write_raw(path: Path, data: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)


def build_schema() -> dict:
    schema = copy.deepcopy(old.build_schema())
    schema["$id"] = "https://sangius.local/spf/sar-contract.v2.1.schema.json"
    schema["title"] = "SPF <-> SAR canonical wire contract v2.1 hardened (SPF-SAR-2.1)"
    schema["description"] = (
        "Canonical hardened contract v2.1 for SPF physical admissibility / read-only physical hard caps and SAR "
        "budget/adaptation messages. Contract-only: ACTUATOR_GRANT=NONE_IN_THIS_GATE, automatic_actuator=false, "
        "no runtime integration. Schema validates form only; mandatory normative semantic layer "
        "(Integration/SAR/spf-sar-semantic-spec.v2.1.json) enforces authority, strict JSON, locality/epoch, "
        "transaction identity, lifecycle, accounting/overcommit and mandatory admission rules."
    )
    props = schema["properties"]
    props["schema_version"]["const"] = SCHEMA_VERSION
    props["contract_version"]["const"] = CONTRACT_VERSION
    props["created_at_ms"] = {"type": "integer", "minimum": 0, "maximum": MAX_SAFE_INT}
    props["deadline_ms"]["maximum"] = 1.0e308
    props["expired_at_ms"] = {"type": "integer", "minimum": 0, "maximum": MAX_SAFE_INT}
    props["acknowledged_generation"]["maximum"] = MAX_SAFE_INT
    props["acknowledged_state_revision"]["maximum"] = MAX_SAFE_INT
    # Optional truthful-overcommit fields on canonical DECISION output.
    props["overcommitted"] = {"type": "boolean"}
    props["overcommit_reason"] = {"type": "string"}
    props["capacity_domain"] = {"const": "SAR_BUDGET"}
    defs = schema["$defs"]
    defs["locality"]["properties"]["count"]["maximum"] = MAX_SAFE_INT
    defs["validityEpoch"]["properties"]["generation"]["maximum"] = MAX_SAFE_INT
    defs["validityEpoch"]["properties"]["state_revision"]["maximum"] = MAX_SAFE_INT
    defs["versionNegotiation"]["properties"]["supported_versions"]["contains"] = {"const": SCHEMA_VERSION}
    defs["versionNegotiation"]["properties"]["minimum_required_version"] = {"const": SCHEMA_VERSION}
    # Reject out-of-domain numeric tokens structurally too (parser is primary gate).
    def cap_numbers(node: object) -> None:
        if isinstance(node, dict):
            if node.get("type") == "number":
                node["maximum"] = 1.0e308
            for v in node.values():
                cap_numbers(v)
        elif isinstance(node, list):
            for v in node:
                cap_numbers(v)
    cap_numbers(schema)
    # Message-specific hardening inside allOf entries.
    for rule in schema["allOf"]:
        t = rule.get("if", {}).get("properties", {}).get("message_type", {}).get("const")
        then = rule.get("then", {})
        if t == "OFFER":
            then["allOf"] = [
                {
                    "if": {"properties": {"scope": {"const": "MANDATORY_SUPPORT"}}, "required": ["scope"]},
                    "then": {"properties": {"mandatory_support": {"const": True}}},
                },
                {
                    "if": {"properties": {"scope": {"enum": ["OPTIONAL_PRELOAD", "OPTIONAL_VISUAL", "OPTIONAL_QUALITY", "PHYSICS_REQUEST"]}}, "required": ["scope"]},
                    "then": {"properties": {"mandatory_support": {"const": False}}},
                },
            ]
        elif t == "CAPACITY_SHRINK":
            then["required"] = list(then["required"]) + ["capacity_domain", "physical_caps_modified"]
            then["properties"]["capacity_domain"] = {"const": "SAR_BUDGET"}
            then["properties"]["physical_caps_modified"] = {"const": False}
    return schema


def build_result_schema() -> dict:
    return {
        "$schema": "https://json-schema.org/draft/2020-12/schema",
        "$id": "https://sangius.local/spf/sar-operation-result.v2.1.schema.json",
        "title": "SPF-SAR-2.1 typed operation result (diagnostic reference output, NOT a wire message)",
        "description": "Separately typed result/ledger diagnostics; never masqueraded as wire message. Canonical DECISION/CAPACITY_SHRINK wire outputs are validated against the main v2.1 schema in wire_output.",
        "type": "object",
        "additionalProperties": False,
        "required": [
            "status", "reason", "operation", "message_type", "side_effects", "credits_resource",
            "credit_applied", "offer_id", "transaction_id", "lifecycle_state",
            "reservation_released_mb", "measured_savings_credited_mb", "theoretical_cost_credited_mb",
            "overcommitted", "overcommit_reason", "duplicate", "physical_caps_modified",
            "protected_support_released", "automatic_actuator", "accounted_dimensions",
            "wire_output", "details"
        ],
        "properties": {
            "status": {
                "enum": [
                    "ACCEPTED", "REFUSED", "REJECTED_EXPLICIT", "UNRESOLVED",
                    "ACCEPTED_OVERCOMMITTED_TRUTHFUL", "DUPLICATE_NOOP"
                ]
            },
            "reason": {"type": "string", "minLength": 1},
            "operation": {"type": "string", "minLength": 1},
            "message_type": {"anyOf": [{"type": "string", "minLength": 1}, {"type": "null"}]},
            "side_effects": {"type": "boolean"},
            "credits_resource": {"type": "boolean"},
            "credit_applied": {"type": "boolean"},
            "offer_id": {"anyOf": [{"type": "string", "minLength": 1}, {"type": "null"}]},
            "transaction_id": {"anyOf": [{"type": "string", "minLength": 1}, {"type": "null"}]},
            "lifecycle_state": {"anyOf": [{"type": "string", "minLength": 1}, {"type": "null"}]},
            "reservation_released_mb": {"type": "integer", "minimum": 0, "maximum": MAX_SAFE_INT},
            "measured_savings_credited_mb": {"type": "integer", "minimum": 0, "maximum": MAX_SAFE_INT},
            "theoretical_cost_credited_mb": {"const": 0},
            "overcommitted": {"type": "boolean"},
            "overcommit_reason": {"type": "string"},
            "duplicate": {"type": "boolean"},
            "physical_caps_modified": {"const": False},
            "protected_support_released": {"const": False},
            "automatic_actuator": {"const": False},
            "accounted_dimensions": {"type": "array", "minItems": 1, "items": {"type": "string", "minLength": 1}},
            "wire_output": {"anyOf": [{"type": "object"}, {"type": "null"}]},
            "details": {"type": "object"},
        },
    }


def comp(kind, unit, status, value=None, confidence=None, sample_age_s=None, environment=None, measurement_source=None):
    return {
        "kind": kind, "unit": unit, "status": status, "value": value,
        "confidence": confidence, "sample_age_s": sample_age_s,
        "environment": environment, "measurement_source": measurement_source,
    }


def estimate(kind, unit, value, conf=0.6, env="STANDALONE"):
    return comp(kind, unit, "SYNTHETIC_ESTIMATE", value, conf, None, env, "synthetic_model")


def measured(kind, unit, value, env="STANDALONE", status="MEASURED_STANDALONE", age=0.1):
    return comp(kind, unit, status, value, 0.95, age, env, "authoritative_provider_sample")


def not_measured(kind, unit, env="UE_RUNTIME"):
    return comp(kind, unit, "NOT_MEASURED", None, None, None, env, None)


def unknown_cost(kind, unit):
    return comp(kind, unit, "UNKNOWN", None, None, None, "UNKNOWN", None)


def not_applicable(kind, unit):
    return comp(kind, unit, "NOT_APPLICABLE", None, None, None, "NOT_APPLICABLE", None)


def base_envelope(message_type, message_id, owner_role="SPF", owner_id="spf_owner", created_at_ms=100):
    return {
        "schema_version": SCHEMA_VERSION,
        "contract_version": CONTRACT_VERSION,
        "message_type": message_type,
        "message_id": message_id,
        "created_at_ms": created_at_ms,
        "owner": {"owner_id": owner_id, "owner_role": owner_role},
        "authority": {
            "physical_authority": "SPF",
            "budget_authority": "SAR",
            "authority_grant": "NONE_IN_THIS_GATE",
            "automatic_actuator": False,
        },
        "validity_epoch": {
            "epoch": "epoch-2026-12-16-v21",
            "generation": 3,
            "state_revision": 7,
            "material_revision": "de595b56cc575e41d6549271fbfd3178204b9417:3400",
            "model_revision": "spf-model-0.1.0",
            "solver_revision": "spf-core-0.1.0",
            "representation_revision": "physical-residency-1",
            "capability_revision": "core-capabilities-1.0",
        },
        "locality": {
            "scope": "REGION", "world_id": "sangius_terra", "region_id": "region_test",
            "coordinate_system": "SPF_WORLD", "coordinate_system_version": "v1",
            "representation_ids": ["physical_support", "thermal", "visual"],
            "count": 1, "ids": ["cell_0001"],
        },
        "version_negotiation": {
            "supported_versions": [SCHEMA_VERSION],
            "minimum_required_version": SCHEMA_VERSION,
            "unsupported_version_behavior": "REJECT_EXPLICIT",
            "silent_downgrade_allowed": False,
        },
    }


def default_resource_vector():
    return {
        "estimated": [
            estimate("CPU_TIME", "ms", 1.0, 0.6),
            estimate("GPU_TIME", "ms", 1.5, 0.55),
            estimate("MEMORY", "MB", 800.0, 0.7),
            estimate("WORK_UNITS", "work_units", 120.0, 0.5),
        ],
        "theoretical": [estimate("MEMORY", "MB", 250.0, 0.4)],
        "measured": [not_measured("MEMORY", "MB", "UE_RUNTIME")],
        "temporary_peak": [estimate("MEMORY", "MB", 800.0, 0.7)],
        "old_resource_release": [estimate("MEMORY", "MB", 1000.0, 0.65)],
        "new_resource_resident": [estimate("MEMORY", "MB", 800.0, 0.7)],
    }


def make_offer(offer_id="offer_A", transaction_id="txn_A", message_id="msg_offer_A"):
    m = base_envelope("OFFER", message_id, "SPF", "spf_owner", 100)
    m.update({
        "offer_id": offer_id, "transaction_id": transaction_id,
        "allowed_option_id": "optional.preload.next_cell", "scope": "OPTIONAL_PRELOAD",
        "mandatory_support": False,
        "physical_predicates": [
            {"id": "mandatory_support_admitted", "expression": "mandatory_support.admission_status == ADMITTED", "required": True},
            {"id": "finite_inputs", "expression": "finite(peak_memory_MB) && peak_memory_MB >= 0", "required": True},
        ],
        "protected_state": ["matter:Water", "state_revision:7"],
        "protected_support": ["required_physical_support", "collider_identity"],
        "transition_preconditions": [
            "mandatory support admitted first", "reserve temporary peak before allocation",
            "atomic transition; no partial publication",
        ],
        "atomic_transition_required": True, "requires_reserve_before_allocate": True,
        "deadline_ms": 5100, "resource_vector": default_resource_vector(),
        "soft_targets": [{
            "resource_kind": "CPU_TIME", "unit": "ms", "value": 33.3,
            "source": "SAR_BUDGET_OFFER", "is_hard_limit": False,
        }],
        "lifecycle_state": "REQUESTED",
    })
    return m


def make_declaration():
    m = base_envelope("CONTRACT_DECLARATION", "msg_decl_1", "SPF", "spf_contract_authority", 50)
    m["locality"] = {
        "scope": "WORLD", "world_id": "sangius_terra", "region_id": None,
        "coordinate_system": "SPF_WORLD", "coordinate_system_version": "v1",
        "representation_ids": ["physical_support", "thermal", "visual"], "count": 1,
    }
    m.update({
        "hard_resource_caps": [
            {"resource_kind": "MEMORY", "unit": "MB", "value": 6144, "read_only_physical_cap": True,
             "note": "Project fixture/budget input, not a universal SPF law."},
            {"resource_kind": "WORK_UNITS", "unit": "chunks", "value": 40, "read_only_physical_cap": True,
             "note": "Project fixture required support cap; optional-only aging."},
        ],
        "soft_targets": [
            {"resource_kind": "CPU_TIME", "unit": "ms", "value": 33.3, "source": "SAR_BUDGET_OFFER", "is_hard_limit": False},
            {"resource_kind": "MEMORY", "unit": "MB", "value": 6144, "source": "SPF_POLICY", "is_hard_limit": False},
        ],
        "protected_support_policy": {
            "mandatory_support_never_rotated": True, "mandatory_support_never_released": True,
            "optional_aging_policy": "OPTIONAL_PRELOAD_ONLY_NEVER_REQUIRED",
            "mandatory_over_cap_behavior": "REFUSE_EXPLICITLY_REPORT_ALL_REQUIRED_UNSATISFIED",
            "optional_requires_mandatory_admitted": True,
        },
        "lifecycle_policy": {
            "ack_is_not_reconciliation": True, "pending_or_ack_credits_resource": False,
            "reconcile_requires_authoritative_provider": True,
            "duplicate_ids_idempotent_no_extra_credit": True,
            "theoretical_cost_not_credited": True,
            "overcommitted_shrink_forbids_forced_deallocation_and_new_allocations": True,
            "late_ack_and_cancel_rejected": True,
        },
    })
    return m


def make_mandatory_offer():
    m = make_offer("offer_M", "txn_M", "msg_offer_M")
    m.update({
        "allowed_option_id": "mandatory.required_support_preserve", "scope": "MANDATORY_SUPPORT",
        "mandatory_support": True,
        "protected_state": ["required_physical_support", "collider_identity", "matter_revision"],
        "protected_support": ["required_physical_support", "collider_identity"],
        "transition_preconditions": ["mandatory support never rotated or released", "old support retained on conflict"],
    })
    m["resource_vector"]["temporary_peak"] = [estimate("MEMORY", "MB", 0.0, 0.5)]
    m["resource_vector"]["estimated"] = [estimate("CPU_TIME", "ms", 0.5, 0.6), estimate("MEMORY", "MB", 0.0, 0.7)]
    return m


def make_offer_unknown_cost():
    m = make_offer("offer_U", "txn_U", "msg_offer_U")
    m.update({"allowed_option_id": "optional.visual.decorative", "scope": "OPTIONAL_VISUAL"})
    m["resource_vector"] = {
        "estimated": [
            estimate("CPU_TIME", "ms", 1.0, 0.6), unknown_cost("GPU_TIME", "ms"),
            not_measured("MEMORY", "MB", "UE_RUNTIME"), not_applicable("WORK_UNITS", "work_units"),
        ],
        "theoretical": [estimate("MEMORY", "MB", 0.2, 0.4)],
        "measured": [not_measured("MEMORY", "MB", "UE_RUNTIME")],
        "temporary_peak": [estimate("MEMORY", "MB", 100.0, 0.7)],
        "old_resource_release": [not_measured("MEMORY", "MB", "UE_RUNTIME")],
        "new_resource_resident": [estimate("MEMORY", "MB", 100.0, 0.7)],
    }
    m.pop("soft_targets", None)
    return m


def make_offer_safe_int():
    m = make_offer("offer_I", "txn_I", "msg_offer_I")
    m["created_at_ms"] = MAX_SAFE_INT
    return m


def make_decision():
    m = base_envelope("DECISION", "msg_decision_A", "SPF", "spf_authority", 120)
    m.update({
        "decision_id": "dec_A", "offer_id": "offer_A", "transaction_id": "txn_A",
        "decision_outcome": "ACCEPTED", "lifecycle_state": "RESERVED",
        "reason": "reserved_peak_transitional", "physical_caps_modified": False,
        "protected_support_released": False, "automatic_actuator": False,
        "unsatisfied_required": [],
        "reserved_peak": [estimate("MEMORY", "MB", 800.0, 0.7)],
    })
    return m


def make_decision_truthful_overcommit():
    m = make_decision()
    m.update({
        "message_id": "msg_decision_oc", "decision_id": "dec_OC",
        "decision_outcome": "UNRESOLVED", "lifecycle_state": "APPLIED_RECONCILED",
        "reason": "AUTHORITATIVE_ACTUAL_OVER_CAP", "overcommitted": True,
        "overcommit_reason": "AUTHORITATIVE_ACTUAL_OVER_CAP",
    })
    return m


def make_ack():
    m = base_envelope("ACK", "msg_ack_A", "SPF", "spf_applier", 140)
    m.update({
        "ack_id": "ack_A1", "offer_id": "offer_A", "transaction_id": "txn_A",
        "ack_status": "APPLIED_ACK_AWAITING_RECONCILE",
        "lifecycle_state": "APPLIED_ACK_AWAITING_RECONCILE",
        "credits_resource": False, "acknowledged_generation": 3, "acknowledged_state_revision": 7,
        "message": "ACK accepted pending reconciliation; no resource credit yet",
    })
    return m


def make_reconcile():
    m = base_envelope("RECONCILE", "msg_reconcile_A", "SPF", "spf_authority", 160)
    m.update({
        "reconcile_id": "rec_A1", "offer_id": "offer_A", "transaction_id": "txn_A",
        "authoritative_provider": "SPF",
        "measured_release": [measured("MEMORY", "MB", 1000.0)],
        "measured_new": [measured("MEMORY", "MB", 800.0)],
        "measured_savings": [measured("MEMORY", "MB", 200.0)],
        "theoretical_cost": [estimate("MEMORY", "MB", 250.0, 0.4)],
        "credits_resource": True, "double_credit_allowed": False,
        "lifecycle_state": "APPLIED_RECONCILED",
    })
    return m


def make_reconcile_ue():
    m = make_reconcile()
    m.update({
        "message_id": "msg_reconcile_ue", "reconcile_id": "rec_UE1", "offer_id": "offer_A",
        "owner": {"owner_id": "ue_chaos_authority", "owner_role": "UE_CHAOS"},
        "authoritative_provider": "UE_CHAOS",
        "measured_release": [measured("MEMORY", "MB", 1000.0, "UE_RUNTIME", "MEASURED_UE")],
        "measured_new": [measured("MEMORY", "MB", 800.0, "UE_RUNTIME", "MEASURED_UE")],
        "measured_savings": [measured("MEMORY", "MB", 200.0, "UE_RUNTIME", "MEASURED_UE")],
    })
    return m


def make_cancel():
    m = base_envelope("CANCEL", "msg_cancel_A", "SPF", "spf_owner", 180)
    m.update({
        "cancel_id": "cancel_A1", "offer_id": "offer_A", "transaction_id": "txn_A",
        "requested_by_owner_id": "spf_owner", "cancel_reason": "optional_cancel_by_owner",
        "mandatory_support_cancellable": False, "releases_reservation": True,
    })
    return m


def make_expire():
    m = base_envelope("EXPIRE", "msg_expire_A", "SPF", "spf_authority", 5200)
    m.update({
        "expiry_id": "expire_A1", "offer_id": "offer_A", "transaction_id": "txn_A",
        "expired_at_ms": 5100, "releases_reservation": True, "reason": "deadline_elapsed",
        "lifecycle_state": "EXPIRED",
    })
    return m


def make_shrink():
    m = base_envelope("CAPACITY_SHRINK", "msg_shrink_1", "SAR", "sar_budget_authority", 200)
    m.update({
        "notice_id": "shrink_1",
        "new_cap": [estimate("MEMORY", "MB", 5600.0, 0.9)],
        "current_committed": [measured("MEMORY", "MB", 5800.0)],
        "forced_deallocation_allowed": False,
        "new_allocations_allowed_when_overcommitted": False,
        "overcommitted_behavior": "UNRESOLVED_EXPLICIT_NO_FORCED_DEALLOCATION_SAFE_RELEASES_ONLY",
        "capacity_domain": "SAR_BUDGET", "physical_caps_modified": False,
    })
    return m


def write_fixtures() -> list[dict]:
    positive = {
        "contract_declaration.json": ("Contract declaration v2.1: version 2.1 negotiation, hard caps, protected support and lifecycle policies.", make_declaration()),
        "offer_optional_preload.json": ("Valid optional preload offer v2.1 with structured locality/epoch/cost vectors.", make_offer()),
        "offer_mandatory_support.json": ("Valid mandatory support offer v2.1: mandatory flag matches scope; protected required support.", make_mandatory_offer()),
        "offer_unknown_cost.json": ("Valid offer with explicit UNKNOWN/NOT_MEASURED/NOT_APPLICABLE cost components (null, not zero).", make_offer_unknown_cost()),
        "offer_safe_integer_boundary.json": ("Valid offer at maximum safe integer boundary 9007199254740991 (exact roundtrip).", make_offer_safe_int()),
        "decision_accepted_reserved.json": ("Valid SPF DECISION accepting reservation; no caps/support mutation/actuator.", make_decision()),
        "decision_truthful_overcommit.json": ("Valid truthful overcommit DECISION: explicit overcommitted flag with UNRESOLVED outcome after authoritative measured actual > cap.", make_decision_truthful_overcommit()),
        "ack_applied_pending_reconcile.json": ("Valid ACK applied pending reconciliation; credits_resource=false.", make_ack()),
        "reconcile_measured_once.json": ("Valid authoritative SPF STANDALONE reconciliation with measured release/new/savings.", make_reconcile()),
        "reconcile_measured_ue_provider.json": ("Valid authoritative UE_CHAOS UE_RUNTIME reconciliation (provider/environment correlated).", make_reconcile_ue()),
        "cancel_optional.json": ("Valid optional cancellation request by offer owner.", make_cancel()),
        "expire_optional.json": ("Valid optional expiry by trusted SPF expiry authority.", make_expire()),
        "capacity_shrink_overcommitted.json": ("Valid SAR budget CAPACITY_SHRINK notice with capacity_domain=SAR_BUDGET, physical_caps_modified=false and current_committed including pending reserve.", make_shrink()),
    }
    fixtures = []
    for name, (purpose, doc) in positive.items():
        rel = f"Integration/SAR/v2.1/fixtures/positive/{name}"
        write_json(ROOT / rel, doc)
        fixtures.append({"path": rel, "expected_valid": True, "kind": "parsed_json", "purpose": purpose})

    base_offer = make_offer()

    def add_neg(name, purpose, doc, path_frag, keyword=""):
        rel = f"Integration/SAR/v2.1/fixtures/negative/{name}"
        write_json(ROOT / rel, doc)
        fixtures.append({
            "path": rel, "expected_valid": False, "kind": "parsed_json", "purpose": purpose,
            "expected_error_path_contains": path_frag, "expected_keyword_contains": keyword,
        })

    d = copy.deepcopy(base_offer)
    del d["resource_vector"]["estimated"][0]["unit"]
    add_neg("offer_missing_units.json", "Missing unit in cost component must fail schema.", d, "resource_vector/estimated/0", "required")
    d = copy.deepcopy(base_offer)
    d["resource_vector"]["estimated"][1] = comp("GPU_TIME", "ms", "UNKNOWN", 0.0, None, None, "UNKNOWN", None)
    add_neg("offer_unknown_cost_with_number.json", "UNKNOWN cost with numeric value must fail (absence != 0).", d, "value", "")
    d = copy.deepcopy(base_offer)
    d["resource_vector"]["measured"][0]["status"] = "NOT_MEASURED_UE"
    add_neg("offer_wrong_cost_status_enum.json", "Legacy NOT_MEASURED_UE is outside v2.1 cost status enum.", d, "status", "enum")
    d = copy.deepcopy(base_offer)
    d["contract_version"] = "SPF-SAR-2.0"
    add_neg("offer_unsupported_version.json", "Unsupported contract version must fail schema const and be explicitly rejected.", d, "contract_version", "const")
    d = copy.deepcopy(base_offer)
    d["locality"]["region_id"] = None
    add_neg("offer_locality_mismatch.json", "REGION locality without region_id violates locality structure.", d, "region_id", "")
    d = copy.deepcopy(base_offer)
    del d["validity_epoch"]["solver_revision"]
    add_neg("offer_missing_solver_revision.json", "Validity epoch must carry full revisions.", d, "validity_epoch", "required")
    d = copy.deepcopy(base_offer)
    d["protected_support"] = []
    add_neg("offer_missing_protected_support.json", "Protected support declaration required non-empty.", d, "protected_support", "minItems")
    d = copy.deepcopy(base_offer)
    d["soft_targets"] = [{"resource_kind": "CPU_TIME", "unit": "ms", "value": 33.3, "source": "SAR_BUDGET_OFFER", "is_hard_limit": True}]
    add_neg("offer_soft_target_as_hard_limit.json", "Soft target cannot be marked hard limit.", d, "is_hard_limit", "const")
    d = copy.deepcopy(base_offer)
    d["resource_vector"]["estimated"][0]["value"] = -1.0
    add_neg("offer_negative_cost_value.json", "Negative cost value must fail.", d, "value", "")
    d = copy.deepcopy(base_offer)
    d["unexpected_extra_field"] = "bypass"
    add_neg("offer_extra_field.json", "additionalProperties=false must reject unexpected fields.", d, "", "additionalProperties")
    d = copy.deepcopy(base_offer)
    d["authority"]["physical_authority"] = "SAR"
    add_neg("offer_authority_physical_sar.json", "Physical authority must remain SPF; SAR cannot claim it.", d, "physical_authority", "const")
    d = copy.deepcopy(base_offer)
    d["scope"] = "MANDATORY_SUPPORT"
    add_neg("offer_scope_mandatory_flag_mismatch.json", "MANDATORY_SUPPORT scope requires mandatory_support=true.", d, "mandatory_support", "const")
    d = copy.deepcopy(base_offer)
    d["created_at_ms"] = MAX_SAFE_INT + 2
    add_neg("offer_integer_out_of_safe_range.json", "Integer beyond 2^53-1 violates explicit safe integer domain.", d, "created_at_ms", "maximum")
    d = make_decision()
    d["protected_support_released"] = True
    add_neg("decision_releases_protected_support.json", "Decision cannot release protected support.", d, "protected_support_released", "const")
    d = make_decision()
    d["automatic_actuator"] = True
    add_neg("decision_automatic_actuator_true.json", "Decision cannot grant automatic actuator.", d, "automatic_actuator", "const")
    d = make_ack()
    d["credits_resource"] = True
    add_neg("ack_credits_resource.json", "ACK cannot credit resource.", d, "credits_resource", "const")
    d = make_reconcile()
    d["double_credit_allowed"] = True
    add_neg("reconcile_double_credit_allowed.json", "Reconcile cannot allow double credit.", d, "double_credit_allowed", "const")
    d = make_reconcile()
    d["measured_release"][0] = not_measured("MEMORY", "MB", "UE_RUNTIME")
    add_neg("reconcile_unmeasured_release.json", "Measured release must be measured.", d, "measured_release", "")
    d = make_shrink()
    d["forced_deallocation_allowed"] = True
    add_neg("capacity_shrink_forced_deallocation.json", "Shrink cannot allow forced deallocation.", d, "forced_deallocation_allowed", "const")
    d = make_shrink()
    d["new_allocations_allowed_when_overcommitted"] = True
    add_neg("capacity_shrink_new_allocations_allowed.json", "Overcommitted state forbids new allocations.", d, "new_allocations_allowed_when_overcommitted", "const")
    d = make_shrink()
    d["capacity_domain"] = "SPF_PHYSICAL_CAP"
    add_neg("capacity_shrink_wrong_domain.json", "CAPACITY_SHRINK is SAR budget domain only; cannot claim SPF physical cap authority.", d, "capacity_domain", "const")
    d = make_shrink()
    del d["physical_caps_modified"]
    add_neg("capacity_shrink_missing_physical_caps_flag.json", "Shrink must explicitly declare physical_caps_modified=false.", d, "", "required")
    d = make_shrink()
    d["physical_caps_modified"] = True
    add_neg("capacity_shrink_physical_caps_true.json", "SAR budget notice cannot modify physical caps.", d, "physical_caps_modified", "const")

    # Raw textual negative fixtures (strict JSON/UTF-8 parser negative cases) + positive raw counter.
    raw_cases: list[tuple[str, bytes, str, str]] = [
        ("leading_zero.json", b'{"schema_version": 01}', "JSON_SYNTAX_ERROR", "non-standard leading zero numeric token"),
        ("trailing_dot.json", b'{"schema_version": 1.}', "JSON_SYNTAX_ERROR", "non-standard trailing decimal point"),
        ("extreme_exponent.json", b'{"created_at_ms": 1e999}', "NONFINITE_NUMBER", "overflow to infinity / null prohibited"),
        ("nan_literal.json", b'{"created_at_ms": NaN}', "NONFINITE_NUMBER", "NaN literal rejected"),
        ("infinity_literal.json", b'{"created_at_ms": Infinity}', "NONFINITE_NUMBER", "Infinity literal rejected"),
        ("duplicate_key_root.json", b'{"offer_id":"offer_A","offer_id":"offer_B"}', "DUPLICATE_JSON_KEY", "duplicate keys at root rejected"),
        ("duplicate_key_nested.json", b'{"locality":{"world_id":"a","world_id":"b"}}', "DUPLICATE_JSON_KEY", "duplicate keys nested rejected"),
        ("invalid_utf8.json", b'{"owner":{"owner_id":"x\xff"}}', "INVALID_UTF8", "invalid UTF-8 raw bytes rejected"),
        ("lone_surrogate.json", b'{"owner":{"owner_id":"spf_\\ud800owner"}}', "LONE_SURROGATE", "lone UTF-16 surrogate escape rejected"),
        ("utf8_bom.json", b'\xef\xbb\xbf{"schema_version":"2.1"}', "UTF8_BOM_NOT_ALLOWED", "UTF-8 BOM rejected"),
        ("trailing_garbage.json", b'{"schema_version":"2.1"} trailing', "TRAILING_DATA", "trailing data after JSON value rejected"),
        ("deep_nesting.json", (b'[' * 80) + b'0' + (b']' * 80), "JSON_DEPTH_EXCEEDED", "excessive nesting depth rejected"),
        ("integer_out_of_safe_range.json", b'{"created_at_ms":9007199254740993}', "INTEGER_OUT_OF_SAFE_RANGE", "integer >2^53-1 explicitly rejected (domain documented)"),
        ("positive_safe_integer.json", json.dumps(make_offer_safe_int(), separators=(",", ":"), ensure_ascii=False).encode("utf-8"), "NO_ERROR", "positive raw control: valid offer at max safe integer exact roundtrip"),
    ]
    for name, data, code, purpose in raw_cases:
        rel = f"Integration/SAR/v2.1/fixtures/raw_invalid/{name}"
        write_raw(ROOT / rel, data)
        fixtures.append({
            "path": rel, "expected_valid": code == "NO_ERROR", "kind": "raw_text",
            "expected_parse_error_code": code, "purpose": purpose,
            "sha256": sha256_bytes(data),
        })

    write_json(MANIFEST_PATH, {
        "schema_version": "2.1",
        "contract_version": CONTRACT_VERSION,
        "note": "All parsed_json fixtures validated by real jsonschema Draft202012Validator; raw_text fixtures validated by the strict RFC-compatible JSON parser before schema. Content hashes are in file_sha256_values and gate evidence.",
        "fixture_count": len(fixtures),
        "positive_count": sum(1 for f in fixtures if f["expected_valid"]),
        "negative_count": sum(1 for f in fixtures if not f["expected_valid"]),
        "fixtures": fixtures,
    })
    return fixtures


# ------------------------- Normative semantic spec -------------------------

def build_semantic_spec() -> dict:
    rules = [
        ("A-01", "boundary", "Every external entrypoint (raw JSON lines CLI and Python wire boundary) MUST run strict JSON parse, v2.1 JSON Schema validation and semantic validation before any ledger mutation. Internal helper methods are not public wire boundaries.", "reference apply_wire; SAR executable conformance C-01", "raw JSON bytes/text/dict + trusted session identity", "REFUSED/REJECTED before mutation, no ledger change"),
        ("A-02", "boundary", "Operation -> message_type is an exact table: submit_offer=OFFER, submit_ack=ACK, reconcile=RECONCILE, cancel_offer=CANCEL, expire_offer=EXPIRE, apply_capacity_shrink=CAPACITY_SHRINK, declare_contract=CONTRACT_DECLARATION. Any other pair is OP_MESSAGE_TYPE_MISMATCH.", "semantic layer route guard", "operation name + parsed message_type", "REFUSED OP_MESSAGE_TYPE_MISMATCH, no mutation"),
        ("A-03", "outputs", "Every canonical mutation output is validated: operation results against spf-sar-operation-result.v2.1.schema.json; DECISION/CAPACITY_SHRINK wire_output against main v2.1 schema. Diagnostic results are separate typed objects and never masqueraded as wire messages.", "result schema + main schema validation in reference gate", "result/wire_output object", "schema valid; invalid output is a gate failure"),
        ("B-01", "authority", "Payload owner must equal trusted session context identity and identity/role must be allowed for that message_type: CONTRACT_DECLARATION/SPF spf_contract_authority; OFFER/SPF spf_owner; DECISION/SPF spf_authority; ACK/SPF spf_applier; RECONCILE/SPF spf_authority or UE_CHAOS ue_chaos_authority; CANCEL/SPF spf_owner; EXPIRE/SPF spf_authority; CAPACITY_SHRINK/SAR sar_budget_authority. owner_id string alone never proves authority; runtime session authentication is a future runtime boundary and is not implemented here.", "semantic layer authority table", "payload.owner + trusted sender identity", "REFUSED UNTRUSTED_SESSION_IDENTITY / OWNER_TRUSTED_CONTEXT_MISMATCH / OWNER_NOT_ALLOWED_FOR_MESSAGE_TYPE"),
        ("B-02", "authority", "Authority block must keep physical_authority=SPF, budget_authority=SAR, authority_grant=NONE_IN_THIS_GATE, automatic_actuator=false. SPF/SAR/UE_CHAOS roles cannot be self-assigned; CAPACITY_SHRINK is SAR_BUDGET domain only and physical_caps_modified=false.", "schema consts + semantic layer", "authority/owner/capacity_domain fields", "SCHEMA_VALIDATION_FAILED or REFUSED AUTHORITY_FIELD_INVALID"),
        ("B-03", "authority", "ACK is an execution report and never credits resource. ACK owner must be trusted SPF applier for the bound offer/transaction. RECONCILE owner_role must equal authoritative_provider and owner_id must be trusted for that provider.", "semantic layer", "ACK/RECONCILE owner, provider, offer binding", "REFUSED NON_AUTHORITATIVE_MEASUREMENT / RECONCILE_PROVIDER_OWNER_ROLE_MISMATCH"),
        ("B-04", "authority", "Only authoritative measured source for the environment may credit: provider SPF -> MEASURED_STANDALONE + environment STANDALONE; provider UE_CHAOS -> MEASURED_UE + environment UE_RUNTIME. Estimates/theoretical/NOT_MEASURED/UNKNOWN/APPLICABLE never credit; NOT_MEASURED is not 0.", "semantic layer provider/environment table", "RECONCILE authoritative_provider + measured_* components", "REFUSED PROVIDER_ENVIRONMENT_MISMATCH / NON_AUTHORITATIVE_MEASUREMENT, no credit"),
        ("B-05", "authority", "CANCEL requires trusted owner identity equal to offer owner and requested_by_owner_id; EXPIRE may be initiated only by trusted SPF expiry authority; mandatory support is never cancellable or expirable.", "semantic layer lifecycle guard", "CANCEL/EXPIRE owner, requested_by_owner_id, offer state/flags", "REFUSED OWNER_CONFLICT_CANCEL_REFUSED / MANDATORY_SUPPORT_NOT_CANCELLABLE / MANDATORY_SUPPORT_NOT_EXPIRABLE"),
        ("C-01", "locality", "Transaction-bound messages (OFFER/ACK/RECONCILE/CANCEL/EXPIRE/locality inside offer) compare full locality to trusted current transaction locality: exact scope, world_id, region_id, coordinate_system, coordinate_system_version, representation_ids as order-insensitive unique set, count, and ids as order-insensitive unique set. Any mismatch fails closed.", "semantic layer locality validator", "message.locality vs trusted expected locality", "REFUSED LOCALITY_MISMATCH_<FIELD>"),
        ("C-02", "locality", "Scope/count/ids consistency: count must equal expected count; if ids is present len(ids)==count and sorted set equality; CELL/BODY/SINGLE_MATERIAL require non-empty ids; ids order is canonicalized only for comparison. scope must equal expected scope (e.g., CELL vs REGION refused).", "schema + semantic layer", "locality.scope/count/ids with expected", "REFUSED LOCALITY_MISMATCH_SCOPE/COUNT/IDS"),
        ("C-03", "locality", "CAPACITY_SHRINK is a resource-domain capacity notice, not a body-bound transaction message: it compares locality to trusted declared budget-domain locality (may be WORLD/REGION domain scope) and is not forced to equal a body scope. Wrong domain locality still fails closed.", "semantic layer domain locality", "CAPACITY_SHRINK.locality vs trusted domain locality", "REFUSED LOCALITY_MISMATCH_<FIELD> or accepted domain notice"),
        ("C-04", "epoch", "Full validity_epoch (epoch, generation, state_revision, material/model/solver/representation/capability revisions) must equal trusted current epoch on every message type including CANCEL/EXPIRE/CAPACITY_SHRINK. Trusted SPF context owns current epoch; payload never updates it. Missing/stale/mismatch refused no mutation.", "semantic layer epoch validator", "message.validity_epoch vs trusted expected_epoch", "REFUSED MISSING_VALIDITY_EPOCH_REVISION_<FIELD> / STALE_VALIDITY_EPOCH_OR_REVISION_<FIELD>"),
        ("C-05", "epoch", "Recovery after epoch change: trusted SPF authority may perform refresh_epoch (monotonic generation/revision) without dropping offers/reservations; stale messages remain refused, and legitimate cancel/expire/reconcile/ack must be reissued under the new current epoch. No physical confirmation is invented.", "semantic layer trusted refresh_epoch + reissued messages", "refresh_epoch(new_epoch) trusted + new messages", "REFUSED stale before refresh; ACCEPTED after trusted refresh + reissue, obligations preserved"),
        ("D-01", "transaction", "Stable IDs bind offer_id/transaction_id/decision_id/ack_id/reconcile_id/cancel_id/expiry_id/notice_id plus owner, locality and epoch. offer_id unique per session; one offer_id has one transaction_id. ACK/RECONCILE/CANCEL/EXPIRE must match offer_id and transaction_id of the bound offer.", "semantic layer identity bindings", "IDs and bound offer record", "REFUSED TRANSACTION_ID_MISMATCH / UNKNOWN_OFFER / ID_CONFLICT_CHANGED_PAYLOAD"),
        ("D-02", "transaction", "Exact replay of an accepted message ID with identical canonical semantic fingerprint returns DUPLICATE_NOOP/same result with zero state mutation. Same ID with changed payload or owner is ID_CONFLICT_CHANGED_PAYLOAD refused no mutation. Fingerprint includes canonical number normalization and full semantic payload including owner/locality/epoch.", "semantic layer fingerprint/idempotency store", "ID + canonical fingerprint vs stored", "DUPLICATE_NOOP (no mutation) / REFUSED ID_CONFLICT_CHANGED_PAYLOAD"),
        ("D-03", "transaction", "notice_id is tracked in the same replay/conflict namespace: duplicate exact notice is no-op; duplicate notice_id with changed new_cap/current_committed/owner/epoch is conflict refused, capacity unchanged.", "semantic layer notice_id store", "CAPACITY_SHRINK notice_id + fingerprint", "DUPLICATE_NOOP or REFUSED ID_CONFLICT_CHANGED_PAYLOAD"),
        ("E-01", "lifecycle", "Legal transitions: REQUESTED->RESERVED on reserve; RESERVED->PENDING on mark_pending; RESERVED or PENDING -> APPLIED_ACK_AWAITING_RECONCILE on ACK APPLIED; RESERVED or PENDING -> FAILED/REFUSED on ACK FAILED/REFUSED; APPLIED_ACK_AWAITING_RECONCILE -> APPLIED_RECONCILED on valid RECONCILE; REQUESTED/RESERVED/PENDING -> CANCELLED (optional owner cancel); REQUESTED/RESERVED/PENDING -> EXPIRED (optional trusted expiry). ACK in RESERVED is explicitly allowed (not ambiguous).", "semantic layer transition table", "message + offer lifecycle_state", "ACCEPTED transition with exact state/mutation or REFUSED state guard"),
        ("E-02", "lifecycle", "Terminal states APPLIED_RECONCILED, FAILED, CANCELLED, EXPIRED, REFUSED, UNRESOLVED are immutable: new CANCEL/EXPIRE/ACK/RECONCILE cannot reopen or overwrite them. Exact replay of original accepted message ID returns DUPLICATE_NOOP without state change. Late ACK after terminal is rejected, no credit.", "semantic layer terminal guard + replay", "terminal offer + new message", "REFUSED ALREADY_TERMINAL / LATE_ACK_AFTER_TERMINAL_STATE; no mutation"),
        ("E-03", "lifecycle", "Failed/refused ACK is not credit; it releases reservation of the unexecuted operation only. For mandatory offers it never releases existing physical/protected support: state becomes FAILED/REFUSED, protected_support_released=false, mandatory_admitted preserved, and failed mandatory requirements are explicitly recorded in ledger failed_mandatory_requirements.", "semantic layer mandatory failed ACK handler", "mandatory offer + ACK FAILED/REFUSED", "ACCEPTED failure state, reservation released, existing support retained, unsatisfied mandatory recorded, no credit"),
        ("F-01", "accounting", "Supported ledger dimension is exactly MEMORY/MB in v2.1. Accounting vectors (temporary_peak, old_resource_release, new_resource_resident, measured_release/new/savings, new_cap, current_committed, hard resource caps used for accounting) containing unsupported kind/unit (e.g. CPU_TIME, GPU_TIME, GB) fail closed UNSUPPORTED_RESOURCE_DIMENSION; they are never silently ignored or summed. Descriptive estimated/theoretical may carry other kinds but are never credited or treated as supported accounting.", "semantic layer accounting validator", "resource vectors/caps", "REFUSED UNSUPPORTED_RESOURCE_DIMENSION or explicit accounted_dimensions=['MEMORY/MB']"),
        ("F-02", "accounting", "Accounting quantities are non-negative finite integer-valued numbers (800 and 800.0 are numerically equal and normalized to 800; fractional e.g. 0.5 fails FRACTIONAL_RESOURCE_UNSUPPORTED). No hidden epsilon: all accounting comparisons and sums are exact integers. Non-accounting fractional costs follow finite binary64 parse domain and canonical numeric equality/fingerprint only.", "strict parser + semantic accounting validator", "resource component value", "REFUSED FRACTIONAL_RESOURCE_UNSUPPORTED / NEGATIVE_OR_INVALID_RESOURCE_VALUE"),
        ("F-03", "accounting", "Ledger formula: pending_reserved_total = sum(reserved_peak) of offers in RESERVED/PENDING/APPLIED_ACK_AWAITING_RECONCILE; committed_total=committed_steady; available=cap-committed_steady-pending_reserved_total; peak_observed=max(historical_peak, committed_steady+pending_reserved_total). Reserve allowed only if matched reservation fits; overcommitted is derived as committed_steady+pending_reserved_total > cap, recomputed after every mutation (no sticky flag).", "semantic layer derived accounting", "session ledger state", "deterministic ledger numbers; overcommitted derived"),
        ("F-04", "accounting", "current_committed in CAPACITY_SHRINK is authoritative total committed including active pending reserves: it must equal committed_steady + pending_reserved_total exactly at current epoch; mismatch fails closed no mutation. Overlap/reservation accounting is deterministic sequential single-threaded in-process; concurrent/crash consistency is outside this gate.", "semantic layer shrink guard", "CAPACITY_SHRINK.current_committed vs ledger", "ACCEPTED if equal; REFUSED CURRENT_COMMITTED_MISMATCH otherwise"),
        ("G-01", "overcommit", "CAPACITY_SHRINK must be SAR budget domain, new_cap <= current cap, forced_deallocation_allowed=false, new_allocations_allowed_when_overcommitted=false. Overcommit never forces deallocation; new offers/reserves rejected while derived overcommitted. After any safe release (cancel/expire/failed ACK/reservation release) derived overcommit clears iff committed_steady+pending_reserved_total <= cap.", "semantic layer shrink + recompute", "shrink/release mutations", "UNRESOLVED/ACCEPTED explicit overcommit; cleared on recovery; new allocation allowed when within cap"),
        ("G-02", "overcommit", "Authoritative measured ACTUAL usage above cap on RECONCILE is truthful observed data: it is accepted, not discarded and not reported under-cap. Ledger committed becomes committed-release+new, overcommitted=true with reason AUTHORITATIVE_ACTUAL_OVER_CAP, peak_observed updated, result/decision status ACCEPTED_OVERCOMMITTED_TRUTHFUL/UNRESOLVED, new allocations forbidden; recovery only when later valid mutation satisfies formula. Non-authoritative/invalid measurements are refused with no mutation and never override actuals.", "semantic layer reconcile overcommit policy", "valid authoritative RECONCILE vs invalid/non-authoritative", "valid truthful overcommit accepted with flag; invalid refused no mutation"),
        ("H-01", "mandatory", "Mandatory admission runs on the real wire path. Required/admitted data comes from trusted SPF context (read-only mandatory required ids/count/cap), not payload flags. If mandatory_required > cap: mandatory OFFER is explicitly REFUSED MANDATORY_REQUIRED_OVER_HARD_CAP with all required unsatisfied, zero optional admitted, no offer/reservation/caps mutation; optional offers/reservations refused OPTIONAL_REQUIRES_MANDATORY_SUPPORT_ADMITTED. Existing mandatory support is never force-released.", "semantic layer submit_offer/reserve mandatory gate", "trusted mandatory_required/admitted + OFFER", "REFUSED explicit unsatisfied list/zero optional/no reserve; positive under-cap admitted"),
        ("H-02", "mandatory", "scope=MANDATORY_SUPPORT iff mandatory_support=true; optional scopes require false. Mismatch refused (schema+semantic). Mandatory offers cannot be cancelled or expired. Mandatory reserve peak overflow yields UNRESOLVED_MANDATORY_SUPPORT_CONFLICT_OLD_SUPPORT_RETAINED with old support retained and no forced release.", "schema conditional + semantic layer", "OFFER scope/mandatory_support/reserve conflict", "SCHEMA_VALIDATION_FAILED or REFUSED/UNRESOLVED explicit"),
        ("I-01", "strict_json", "Strict RFC-compatible UTF-8 JSON only: no BOM, valid UTF-8, no invalid/lone surrogates, no duplicate keys at any depth, no NaN/Infinity/nonfinite, no overflow to null, no trailing data, max depth 64, max document bytes 1048576, canonical numbers only (no leading zero/trailing dot). Every rejection is explicit typed parser error before schema/mutation.", "strict_json_parser", "raw bytes/text or Python object", "REJECTED_EXPLICIT with parser error code (INVALID_UTF8/UTF8_BOM_NOT_ALLOWED/DUPLICATE_JSON_KEY/NONFINITE_NUMBER/LONE_SURROGATE/JSON_SYNTAX_ERROR/TRAILING_DATA/JSON_DEPTH_EXCEEDED/INTEGER_OUT_OF_SAFE_RANGE)"),
        ("I-02", "strict_json", "Integer domain is signed/unsigned safe JSON integers within [0, 9007199254740991] for unsigned fields/[-9007199254740991, 9007199254740991] generally; token 9007199254740993 is explicitly rejected INTEGER_OUT_OF_SAFE_RANGE rather than rounded; max safe 9007199254740991 roundtrips exactly in canonical outputs. Nonfinite Python floats in dict inputs are rejected NONFINITE_NUMBER; canonical encode uses allow_nan=false.", "strict_json_parser + numeric domain validator", "integer/number tokens and Python dict numeric values", "explicit rejection or exact roundtrip; no silent rounding/coercion"),
        ("I-03", "strict_json", "Fractional resource accounting values policy: only integer-valued numbers accepted (800.0 equivalent to 800) for MEMORY/MB ledger quantities; fractional values refused. Equality of payload fingerprints uses canonical numeric normalization (integral floats normalized; finite short roundtrip otherwise) and exact field equality, no hidden epsilon.", "semantic accounting validator + fingerprint canonicalization", "resource values / replay payloads", "REFUSED FRACTIONAL_RESOURCE_UNSUPPORTED or canonical replay equality/conflict"),
    ]
    return {
        "schema_version": "1.0",
        "contract_version": CONTRACT_VERSION,
        "schema_version_target": SCHEMA_VERSION,
        "gate": "SPF-SAR-CONTRACT-HARDENING-1",
        "status": "NORMATIVE_LOCAL_HARDENED_PENDING_SAR_ADOPTION",
        "authority": {
            "physical_authority": "SPF",
            "budget_authority": "SAR",
            "authority_grant": "NONE_IN_THIS_GATE",
            "automatic_actuator": False,
        },
        "enforcement_layers": {
            "strict_json_parser": "Core/python/spf/sar_contract_v21.py::strict_parse_json / validate_python_object",
            "json_schema_v2_1": "Integration/SAR/spf-sar-contract.v2.1.schema.json (Draft 2020-12, real jsonschema 4.26.0)",
            "result_schema_v2_1": "Integration/SAR/spf-sar-operation-result.v2.1.schema.json",
            "reference_state_machine": "Core/python/spf/sar_contract_v21.py::ContractSession (independent reference; not copied from SAR)",
        },
        "operation_message_type_table": {
            "submit_offer": "OFFER", "submit_ack": "ACK", "reconcile": "RECONCILE",
            "cancel_offer": "CANCEL", "expire_offer": "EXPIRE",
            "apply_capacity_shrink": "CAPACITY_SHRINK", "declare_contract": "CONTRACT_DECLARATION",
        },
        "trusted_owner_table": {
            "CONTRACT_DECLARATION": [{"owner_id": "spf_contract_authority", "owner_role": "SPF"}],
            "OFFER": [{"owner_id": "spf_owner", "owner_role": "SPF"}],
            "DECISION": [{"owner_id": "spf_authority", "owner_role": "SPF"}],
            "ACK": [{"owner_id": "spf_applier", "owner_role": "SPF"}],
            "RECONCILE": [
                {"owner_id": "spf_authority", "owner_role": "SPF", "authoritative_provider": "SPF"},
                {"owner_id": "ue_chaos_authority", "owner_role": "UE_CHAOS", "authoritative_provider": "UE_CHAOS"},
            ],
            "CANCEL": [{"owner_id": "spf_owner", "owner_role": "SPF"}],
            "EXPIRE": [{"owner_id": "spf_authority", "owner_role": "SPF"}],
            "CAPACITY_SHRINK": [{"owner_id": "sar_budget_authority", "owner_role": "SAR"}],
        },
        "provider_environment_table": {
            "SPF": {"measurement_status": "MEASURED_STANDALONE", "environment": "STANDALONE", "owner_role": "SPF"},
            "UE_CHAOS": {"measurement_status": "MEASURED_UE", "environment": "UE_RUNTIME", "owner_role": "UE_CHAOS"},
        },
        "lifecycle_transitions": [
            {"from": "REQUESTED", "operation": "reserve_offer", "to": "RESERVED", "guard": "budget fit and not overcommitted"},
            {"from": "RESERVED", "operation": "mark_pending", "to": "PENDING", "guard": "trusted local SPF transition"},
            {"from": "RESERVED", "operation": "submit_ack APPLIED", "to": "APPLIED_ACK_AWAITING_RECONCILE", "guard": "trusted SPF applier, transaction/locality/epoch match"},
            {"from": "PENDING", "operation": "submit_ack APPLIED", "to": "APPLIED_ACK_AWAITING_RECONCILE", "guard": "trusted SPF applier, transaction/locality/epoch match"},
            {"from": "RESERVED/PENDING", "operation": "submit_ack FAILED/REFUSED", "to": "FAILED/REFUSED", "guard": "releases unexecuted reservation only; mandatory support retained and failed requirements recorded"},
            {"from": "APPLIED_ACK_AWAITING_RECONCILE", "operation": "reconcile", "to": "APPLIED_RECONCILED", "guard": "authoritative measured provider/env, exact transaction match, no double credit; truthful overcommit flag if over cap"},
            {"from": "REQUESTED/RESERVED/PENDING", "operation": "cancel_offer", "to": "CANCELLED", "guard": "optional only, offer owner trusted match, releases reservation"},
            {"from": "REQUESTED/RESERVED/PENDING", "operation": "expire_offer", "to": "EXPIRED", "guard": "optional only, trusted SPF expiry authority, releases reservation"},
            {"from": "terminal", "operation": "any new transition", "to": "same terminal", "guard": "rejected ALREADY_TERMINAL; exact replay of original accepted ID is DUPLICATE_NOOP only"},
        ],
        "terminal_states": ["APPLIED_RECONCILED", "FAILED", "CANCELLED", "EXPIRED", "REFUSED", "UNRESOLVED"],
        "ambiguity_resolutions": {
            "A-01_ack_in_reserved": "Explicitly allowed: ACK APPLIED/FAILED/REFUSED may arrive while offer is RESERVED or PENDING; from REQUESTED refused ACK_NOT_EXPECTED_IN_STATE; terminal/stale late ACK refused.",
            "A-02_mandatory_failed_ack": "Mandatory offer failed/refused ACK releases only the unexecuted operation's provisional reservation; existing physical/protected support is never released (protected_support_released=false, mandatory_admitted unchanged) and failed mandatory requirements are recorded explicitly in ledger failed_mandatory_requirements; no credit.",
            "A-03_provider_environment": "SPF -> MEASURED_STANDALONE + STANDALONE; UE_CHAOS -> MEASURED_UE + UE_RUNTIME; owner_role must equal authoritative_provider; mismatches refused no credit.",
            "A-04_current_committed": "CAPACITY_SHRINK.current_committed includes active pending reservations and must equal committed_steady + pending_reserved_total exactly; mismatch CURRENT_COMMITTED_MISMATCH. CAPACITY_SHRINK locality is resource-domain locality, not body locality.",
            "A-05_output_schemas": "Operation results have separate strict schema; DECISION/CAPACITY_SHRINK wire outputs validated against main schema; no diagnostic object masquerades as wire message.",
            "A-06_resource_dimensions": "Supported ledger dimension is MEMORY/MB only; unsupported CPU/GPU/other kinds or units in accounting phases fail closed; estimated/theoretical descriptive components are not credited.",
            "A-07_concurrency_crash": "Reference ledger is sequential single-threaded in-process; thread-safety, crash consistency and production atomicity are explicitly excluded/not claimed. UE shadow legacy adapter remains unchanged and not connected to v2/v2.1.",
            "A-08_legacy_shadow": "Unreal legacy legacy SpfContract/SpfScenario shadow adapter is outside this contract-only gate; no runtime bridge/actuator claimed.",
        },
        "strict_json_policy": {
            "encoding": "UTF-8 strict, no BOM",
            "duplicate_keys": "reject at any depth (DUPLICATE_JSON_KEY)",
            "nonfinite_literals": "reject NaN/Infinity (NONFINITE_NUMBER)",
            "surrogates": "reject lone/invalid surrogates (LONE_SURROGATE)",
            "numeric_domain": {
                "integer_range_signed": [-MAX_SAFE_INT, MAX_SAFE_INT],
                "integer_range_unsigned": [0, MAX_SAFE_INT],
                "out_of_range": "INTEGER_OUT_OF_SAFE_RANGE (9007199254740993 explicitly rejected; 9007199254740991 exact roundtrip)",
                "non_integer": "finite IEEE-754 binary64; nonfinite/overflow rejected; accounting quantities must be integer-valued",
                "resource_fractional": "FRACTIONAL_RESOURCE_UNSUPPORTED for accounting vectors",
                "equality": "exact numeric equality after canonical normalization (integral floats normalized to int); no hidden epsilon",
            },
            "limits": {"max_document_bytes": 1048576, "max_depth": 64},
        },
        "rules": [
            {"id": rid, "area": area, "rule": rule, "enforced_by": by, "input_context": ctx, "expected_result": exp}
            for rid, area, rule, by, ctx, exp in rules
        ],
    }


# ------------------------- Behavioral scenarios data -------------------------

TRUSTED_EPOCH = {
    "epoch": "epoch-2026-12-16-v21", "generation": 3, "state_revision": 7,
    "material_revision": "de595b56cc575e41d6549271fbfd3178204b9417:3400",
    "model_revision": "spf-model-0.1.0", "solver_revision": "spf-core-0.1.0",
    "representation_revision": "physical-residency-1", "capability_revision": "core-capabilities-1.0",
}
TRUSTED_LOCALITY = {
    "scope": "REGION", "world_id": "sangius_terra", "region_id": "region_test",
    "coordinate_system": "SPF_WORLD", "coordinate_system_version": "v1",
    "representation_ids": ["physical_support", "thermal", "visual"],
    "count": 1, "ids": ["cell_0001"],
}
SENDERS = {
    "spf_contract_authority": {"owner_id": "spf_contract_authority", "owner_role": "SPF", "trusted": True},
    "spf_owner": {"owner_id": "spf_owner", "owner_role": "SPF", "trusted": True},
    "spf_authority": {"owner_id": "spf_authority", "owner_role": "SPF", "trusted": True},
    "spf_applier": {"owner_id": "spf_applier", "owner_role": "SPF", "trusted": True},
    "ue_chaos_authority": {"owner_id": "ue_chaos_authority", "owner_role": "UE_CHAOS", "trusted": True},
    "sar_budget_authority": {"owner_id": "sar_budget_authority", "owner_role": "SAR", "trusted": True},
}


def trusted_context(overrides=None):
    ctx = {
        "expected_epoch": copy.deepcopy(TRUSTED_EPOCH),
        "expected_locality": copy.deepcopy(TRUSTED_LOCALITY),
        "expected_domain_locality": copy.deepcopy(TRUSTED_LOCALITY),
        "mandatory_required_count": 20,
        "mandatory_required_ids": None,
        "mandatory_cap": 40,
        "initial_committed_mb": 5000,
        "initial_cap_mb": 6144,
        "supported_accounting_kinds": ["MEMORY"],
        "supported_accounting_units": ["MB"],
    }
    if overrides:
        for k, v in overrides.items():
            ctx[k] = copy.deepcopy(v)
    return ctx


def pset(path, value):
    return {"op": "set", "path": path, "value": value}


def pdel(path):
    return {"op": "delete", "path": path}


def step(op, fixture=None, patch=None, sender="spf_authority", expect=None, args=None, raw_fixture=None):
    item = {"operation": op, "sender": copy.deepcopy(SENDERS[sender]) if isinstance(sender, str) else sender}
    if raw_fixture:
        item["raw_fixture"] = raw_fixture
    elif fixture:
        item["fixture"] = fixture
        if patch:
            item["patch"] = patch
    if args is not None:
        item["args"] = args
    if expect is not None:
        item["expect"] = expect
    return item


def exp(status, reason_contains="", side_effects=None, snapshot_unchanged=None, **kw):
    d = {"status": status, "reason_contains": reason_contains}
    if side_effects is not None:
        d["side_effects"] = side_effects
    if snapshot_unchanged is not None:
        d["snapshot_unchanged"] = snapshot_unchanged
    d.update(kw)
    return d


def build_scenarios() -> dict:
    OFF = "positive/offer_optional_preload.json"
    ACK = "positive/ack_applied_pending_reconcile.json"
    REC = "positive/reconcile_measured_once.json"
    CAN = "positive/cancel_optional.json"
    EXP = "positive/expire_optional.json"
    SHR = "positive/capacity_shrink_overcommitted.json"
    MAND = "positive/offer_mandatory_support.json"

    scenarios = []

    def add(sid, title, findings, clauses, steps, final_expect=None, ctx=None, kind="state_machine", conformance_checks=None):
        scenarios.append({
            "id": sid, "kind": kind, "title": title, "findings": findings, "clauses": clauses,
            "trusted_context": trusted_context(ctx), "steps": steps,
            "final_expect": final_expect or {},
            "conformance_checks": conformance_checks or [],
        })

    # D-01 boundary: schema-invalid offer rejected by wire boundary; positive valid accepted.
    add("D01_wire_boundary_schema_invalid_offer_rejected", "Raw/schema-invalid offer rejected before ledger; valid counterpart accepted", ["D-01"], ["A-01", "A-03"],
        [
            step("submit_offer", "negative/offer_extra_field.json", sender="spf_owner",
                 expect=exp("REFUSED", "SCHEMA_VALIDATION_FAILED", False, True)),
            step("submit_offer", "negative/offer_authority_physical_sar.json", sender="spf_owner",
                 expect=exp("REFUSED", "SCHEMA_VALIDATION_FAILED", False, True)),
            step("submit_offer", OFF, sender="spf_owner",
                 expect=exp("ACCEPTED", "OFFER_REGISTERED", True, False, lifecycle_state="REQUESTED", wire_output_required=True)),
        ],
        {"offers_state": {"offer_A": "REQUESTED"}, "pending_reserved_total_mb": 0})

    # D-02 route/owner bypass.
    add("D02_route_op_message_type_mismatch_rejected", "CANCEL applied as EXPIRE op rejected by op/message_type table; rogue owner cancel refused", ["D-02"], ["A-02", "B-01", "B-05"],
        [
            step("submit_offer", OFF, sender="spf_owner", expect=exp("ACCEPTED", "OFFER_REGISTERED", True, False)),
            step("reserve_offer", args={"offer_id": "offer_A"}, sender="spf_authority", expect=exp("ACCEPTED", "RESERVED", True, False)),
            step("expire_offer", CAN, patch=[pset("owner.owner_id", "rogue_owner"), pset("requested_by_owner_id", "rogue_owner")], sender="spf_authority",
                 expect=exp("REFUSED", "OP_MESSAGE_TYPE_MISMATCH", False, True)),
            step("cancel_offer", CAN, patch=[pset("owner.owner_id", "rogue_owner"), pset("requested_by_owner_id", "rogue_owner")], sender=SENDERS["spf_owner"],
                 expect=exp("REFUSED", "OWNER_TRUSTED_CONTEXT_MISMATCH", False, True)),
            step("cancel_offer", CAN, sender="spf_owner", expect=exp("ACCEPTED", "CANCELLED", True, False, lifecycle_state="CANCELLED")),
        ],
        {"offers_state": {"offer_A": "CANCELLED"}, "pending_reserved_total_mb": 0, "overcommitted": False})

    # D-03 stale epoch + wrong locality on CANCEL/EXPIRE/SHRINK.
    add("D03_stale_epoch_wrong_locality_all_messages_rejected", "CANCEL/EXPIRE/CAPACITY_SHRINK stale epoch or wrong locality refused no mutation", ["D-03"], ["C-01", "C-03", "C-04"],
        [
            step("submit_offer", OFF, sender="spf_owner", expect=exp("ACCEPTED", "OFFER_REGISTERED", True, False)),
            step("reserve_offer", args={"offer_id": "offer_A"}, sender="spf_authority", expect=exp("ACCEPTED", "RESERVED", True, False)),
            step("cancel_offer", CAN, patch=[pset("validity_epoch.state_revision", 6)], sender="spf_owner",
                 expect=exp("REFUSED", "STALE_VALIDITY_EPOCH_OR_REVISION", False, True)),
            step("expire_offer", EXP, patch=[pset("locality.world_id", "other_world")], sender="spf_authority",
                 expect=exp("REFUSED", "LOCALITY_MISMATCH_WORLD", False, True)),
            step("cancel_offer", CAN, patch=[pset("validity_epoch.state_revision", 6)], sender="spf_owner",
                 expect=exp("REFUSED", "STALE_VALIDITY_EPOCH_OR_REVISION", False, True)),
            step("apply_capacity_shrink", SHR, patch=[pset("locality.region_id", "other_region")], sender="sar_budget_authority",
                 expect=exp("REFUSED", "LOCALITY_MISMATCH_REGION", False, True)),
            step("apply_capacity_shrink", SHR, patch=[pset("validity_epoch.generation", 2)], sender="sar_budget_authority",
                 expect=exp("REFUSED", "STALE_VALIDITY_EPOCH_OR_REVISION", False, True)),
        ],
        {"offers_state": {"offer_A": "RESERVED"}, "cap_mb": 6144, "pending_reserved_total_mb": 800, "committed_steady_mb": 5000})

    # D-04 locality scope/count/ids.
    add("D04_locality_scope_count_ids_mismatch_rejected", "Scope/count/ids mismatches rejected; exact locality positive accepted", ["D-04"], ["C-01", "C-02"],
        [
            step("submit_offer", OFF, patch=[pset("locality.scope", "CELL")], sender="spf_owner",
                 expect=exp("REFUSED", "LOCALITY_MISMATCH_SCOPE", False, True)),
            step("submit_offer", OFF, patch=[pset("locality.count", 999)], sender="spf_owner",
                 expect=exp("REFUSED", "LOCALITY_MISMATCH_COUNT", False, True)),
            step("submit_offer", OFF, patch=[pset("locality.ids", ["other_cell"])], sender="spf_owner",
                 expect=exp("REFUSED", "LOCALITY_MISMATCH_IDS", False, True)),
            step("submit_offer", OFF, sender="spf_owner", expect=exp("ACCEPTED", "OFFER_REGISTERED", True, False)),
        ],
        {"offers_state": {"offer_A": "REQUESTED"}})

    # D-05 transaction ID mismatch.
    add("D05_ack_reconcile_wrong_transaction_rejected", "ACK/RECONCILE with foreign transaction_id refused; matching transaction accepted", ["D-05"], ["D-01", "B-03"],
        [
            step("submit_offer", OFF, sender="spf_owner", expect=exp("ACCEPTED", "OFFER_REGISTERED")),
            step("reserve_offer", args={"offer_id": "offer_A"}, sender="spf_authority", expect=exp("ACCEPTED", "RESERVED", True, False)),
            step("submit_ack", ACK, patch=[pset("transaction_id", "txn_OTHER")], sender="spf_applier",
                 expect=exp("REFUSED", "TRANSACTION_ID_MISMATCH", False, True)),
            step("submit_ack", ACK, sender="spf_applier", expect=exp("ACCEPTED", "ACK_ACCEPTED", True, False, lifecycle_state="APPLIED_ACK_AWAITING_RECONCILE", credits_resource=False)),
            step("reconcile", REC, patch=[pset("transaction_id", "txn_OTHER"), pset("reconcile_id", "rec_bad")], sender="spf_authority",
                 expect=exp("REFUSED", "TRANSACTION_ID_MISMATCH", False, True, credit_applied=False)),
            step("reconcile", REC, sender="spf_authority", expect=exp("ACCEPTED", "RECONCILED", True, False, credit_applied=True, measured_savings_credited_mb=200)),
        ],
        {"offers_state": {"offer_A": "APPLIED_RECONCILED"}, "measured_credits_mb": 200, "committed_steady_mb": 4800})

    # D-06 terminal guards + legal terminal idempotence.
    add("D06_terminal_states_not_reopened", "Terminal states immutable for new transitions; exact replay no-op", ["D-06"], ["E-02", "D-02"],
        [
            step("submit_offer", OFF, sender="spf_owner", expect=exp("ACCEPTED", "OFFER_REGISTERED")),
            step("reserve_offer", args={"offer_id": "offer_A"}, sender="spf_authority", expect=exp("ACCEPTED", "RESERVED")),
            step("mark_pending", args={"offer_id": "offer_A"}, sender="spf_authority", expect=exp("ACCEPTED", "PENDING", True, False)),
            step("submit_ack", ACK, sender="spf_applier", expect=exp("ACCEPTED", "ACK_ACCEPTED", True, False)),
            step("reconcile", REC, sender="spf_authority", expect=exp("ACCEPTED", "RECONCILED", True, False, credit_applied=True)),
            step("cancel_offer", CAN, patch=[pset("cancel_id", "cancel_after_rec")], sender="spf_owner",
                 expect=exp("REFUSED", "ALREADY_TERMINAL", False, True)),
            step("expire_offer", EXP, patch=[pset("expiry_id", "expire_after_rec")], sender="spf_authority",
                 expect=exp("REFUSED", "ALREADY_TERMINAL", False, True)),
            step("reconcile", REC, sender="spf_authority",
                 expect=exp("DUPLICATE_NOOP", "DUPLICATE_EXACT_REPLAY_NOOP", False, True, credit_applied=False, duplicate=True)),
            # second offer cancelled then new expire refused; repeated new expire refused
            step("submit_offer", OFF, patch=[pset("offer_id", "offer_B"), pset("transaction_id", "txn_B"), pset("message_id", "msg_offer_B")], sender="spf_owner",
                 expect=exp("ACCEPTED", "OFFER_REGISTERED", True, False)),
            step("reserve_offer", args={"offer_id": "offer_B"}, sender="spf_authority", expect=exp("ACCEPTED", "RESERVED", True, False)),
            step("cancel_offer", CAN, patch=[pset("offer_id", "offer_B"), pset("transaction_id", "txn_B"), pset("cancel_id", "cancel_B1"), pset("message_id", "msg_cancel_B1")], sender="spf_owner",
                 expect=exp("ACCEPTED", "CANCELLED", True, False, lifecycle_state="CANCELLED")),
            step("expire_offer", EXP, patch=[pset("offer_id", "offer_B"), pset("transaction_id", "txn_B"), pset("expiry_id", "expire_B2"), pset("message_id", "msg_expire_B2")], sender="spf_authority",
                 expect=exp("REFUSED", "ALREADY_TERMINAL", False, True)),
        ],
        {"offers_state": {"offer_A": "APPLIED_RECONCILED", "offer_B": "CANCELLED"}, "measured_credits_mb": 200})

    # D-07 overcommitted recovery.
    add("D07_overcommitted_recovery_after_safe_release", "Derived overcommitted clears after safe reservation release; new allocation allowed within cap", ["D-07"], ["F-03", "G-01"],
        [
            step("submit_offer", OFF, sender="spf_owner", expect=exp("ACCEPTED", "OFFER_REGISTERED")),
            step("reserve_offer", args={"offer_id": "offer_A"}, sender="spf_authority", expect=exp("ACCEPTED", "RESERVED", True, False)),
            step("apply_capacity_shrink", SHR, sender="sar_budget_authority",
                 expect=exp("UNRESOLVED", "UNRESOLVED_EXPLICIT_NO_FORCED_DEALLOCATION_SAFE_RELEASES_ONLY", True, False, overcommitted=True)),
            step("submit_offer", OFF, patch=[pset("offer_id", "offer_B"), pset("transaction_id", "txn_B"), pset("message_id", "msg_offer_B")], sender="spf_owner",
                 expect=exp("REFUSED", "OVERCOMMITTED_NO_NEW_ALLOCATIONS", False, True)),
            step("cancel_offer", CAN, sender="spf_owner",
                 expect=exp("ACCEPTED", "CANCELLED", True, False, overcommitted=False)),
            step("submit_offer", OFF, patch=[pset("offer_id", "offer_B"), pset("transaction_id", "txn_B"), pset("message_id", "msg_offer_B")], sender="spf_owner",
                 expect=exp("ACCEPTED", "OFFER_REGISTERED", True, False)),
        ],
        {"offers_state": {"offer_A": "CANCELLED", "offer_B": "REQUESTED"}, "cap_mb": 5600, "committed_steady_mb": 5000, "pending_reserved_total_mb": 0, "overcommitted": False})

    # D-08 truthful overcommit on authoritative reconcile; non-authoritative invalid refused.
    add("D08_reconcile_truthful_actual_over_cap", "Authoritative actual above cap accepted truthfully with overcommit flag; invalid/non-authoritative refused no mutation", ["D-08"], ["B-04", "F-03", "G-02"],
        [
            step("submit_offer", OFF, sender="spf_owner", expect=exp("ACCEPTED", "OFFER_REGISTERED")),
            step("reserve_offer", args={"offer_id": "offer_A"}, sender="spf_authority", expect=exp("ACCEPTED", "RESERVED", True, False)),
            step("mark_pending", args={"offer_id": "offer_A"}, sender="spf_authority", expect=exp("ACCEPTED", "PENDING", True, False)),
            step("submit_ack", ACK, sender="spf_applier", expect=exp("ACCEPTED", "ACK_ACCEPTED", True, False)),
            step("reconcile", REC, patch=[pset("measured_release", [measured("MEMORY", "MB", 0.0)]), pset("measured_new", [estimate("MEMORY", "MB", 2000.0, 0.8)])], sender="spf_authority",
                 expect=exp("REFUSED", "SCHEMA_VALIDATION_FAILED", False, True)),
            step("reconcile", REC, patch=[pset("measured_new", [measured("MEMORY", "MB", 2000.0, "UE_RUNTIME", "MEASURED_UE")])], sender="spf_authority",
                 expect=exp("REFUSED", "PROVIDER_ENVIRONMENT_MISMATCH", False, True)),
            step("reconcile", REC, patch=[pset("measured_release", [measured("MEMORY", "MB", 0.0)]), pset("measured_new", [measured("MEMORY", "MB", 2000.0)]), pset("measured_savings", [measured("MEMORY", "MB", 0.0)])], sender="spf_authority",
                 expect=exp("ACCEPTED_OVERCOMMITTED_TRUTHFUL", "AUTHORITATIVE_ACTUAL_OVER_CAP", True, False, overcommitted=True, credit_applied=True)),
        ],
        {"offers_state": {"offer_A": "APPLIED_RECONCILED"}, "committed_steady_mb": 7000, "cap_mb": 6144, "pending_reserved_total_mb": 0, "overcommitted": True})

    # D-09 mandatory over cap wire path.
    add("D09_mandatory_over_cap_wire_refusal", "Mandatory over cap refused on wire path with all unsatisfied and zero optional; positive under-cap admitted", ["D-09"], ["H-01", "H-02"],
        [
            step("submit_offer", MAND, sender="spf_owner",
                 expect=exp("REFUSED", "MANDATORY_REQUIRED_OVER_HARD_CAP", False, True, wire_output_decision_outcome="REFUSED")),
            step("submit_offer", OFF, sender="spf_owner",
                 expect=exp("REFUSED", "OPTIONAL_REQUIRES_MANDATORY_SUPPORT_ADMITTED", False, True)),
        ],
        {"offers_state": {}, "pending_reserved_total_mb": 0},
        ctx={"mandatory_required_count": 60, "mandatory_cap": 40})

    add("D09b_mandatory_under_cap_positive_admitted", "Mandatory offer under cap accepted and reserved; protected support preserved", ["D-09"], ["H-01", "H-02"],
        [
            step("submit_offer", MAND, sender="spf_owner", expect=exp("ACCEPTED", "OFFER_REGISTERED", True, False)),
            step("reserve_offer", args={"offer_id": "offer_M"}, sender="spf_authority", expect=exp("ACCEPTED", "RESERVED", True, False)),
            step("cancel_offer", CAN, patch=[pset("offer_id", "offer_M"), pset("transaction_id", "txn_M"), pset("cancel_id", "cancel_M1"), pset("message_id", "msg_cancel_M1")], sender="spf_owner",
                 expect=exp("REFUSED", "MANDATORY_SUPPORT_NOT_CANCELLABLE", False, True)),
        ],
        {"offers_state": {"offer_M": "RESERVED"}, "mandatory_admitted": True})

    # D-10 authority/owner/provider.
    add("D10_authority_owner_provider_environment_conflicts", "Rogue owner ACK, inconsistent provider/role reconcile, SPF shrink, provider/env mismatch all refused no mutation", ["D-10"], ["B-01", "B-02", "B-03", "B-04", "B-05"],
        [
            step("submit_offer", OFF, sender="spf_owner", expect=exp("ACCEPTED", "OFFER_REGISTERED")),
            step("reserve_offer", args={"offer_id": "offer_A"}, sender="spf_authority", expect=exp("ACCEPTED", "RESERVED")),
            step("submit_ack", ACK, patch=[pset("owner.owner_id", "rogue_owner")], sender=SENDERS["spf_applier"],
                 expect=exp("REFUSED", "OWNER_TRUSTED_CONTEXT_MISMATCH", False, True)),
            step("submit_ack", ACK, sender="spf_applier", expect=exp("ACCEPTED", "ACK_ACCEPTED", True, False)),
            step("reconcile", REC, patch=[pset("owner.owner_role", "UE_CHAOS"), pset("owner.owner_id", "ue_chaos_authority")], sender=SENDERS["ue_chaos_authority"],
                 expect=exp("REFUSED", "RECONCILE_PROVIDER_OWNER_ROLE_MISMATCH", False, True)),
            step("reconcile", REC, patch=[pset("measured_release", [measured("MEMORY", "MB", 1000.0, "UE_RUNTIME", "MEASURED_UE")])], sender="spf_authority",
                 expect=exp("REFUSED", "PROVIDER_ENVIRONMENT_MISMATCH", False, True)),
            step("apply_capacity_shrink", SHR, patch=[pset("owner.owner_id", "spf_owner"), pset("owner.owner_role", "SPF")], sender=SENDERS["spf_owner"],
                 expect=exp("REFUSED", "OWNER_NOT_ALLOWED_FOR_MESSAGE_TYPE", False, True)),
            step("reconcile", REC, sender="spf_authority", expect=exp("ACCEPTED", "RECONCILED", True, False, credit_applied=True)),
            step("apply_capacity_shrink", SHR, patch=[pset("current_committed", [measured("MEMORY", "MB", 4800.0)])], sender="sar_budget_authority", expect=exp("ACCEPTED", "CAPACITY_SHRINK_ACCEPTED", True, False, overcommitted=False)),
        ],
        {"offers_state": {"offer_A": "APPLIED_RECONCILED"}, "measured_credits_mb": 200, "cap_mb": 5600})

    # D-10b UE provider positive and wrong environment.
    add("D10b_provider_environment_correlation_ue_provider", "UE_CHAOS provider with UE_RUNTIME measured accepted; UE provider with STANDALONE refused", ["D-10"], ["B-03", "B-04"],
        [
            step("submit_offer", OFF, sender="spf_owner", expect=exp("ACCEPTED", "OFFER_REGISTERED")),
            step("reserve_offer", args={"offer_id": "offer_A"}, sender="spf_authority", expect=exp("ACCEPTED", "RESERVED")),
            step("submit_ack", ACK, sender="spf_applier", expect=exp("ACCEPTED", "ACK_ACCEPTED", True, False)),
            step("reconcile", "positive/reconcile_measured_ue_provider.json", patch=[pset("measured_new", [measured("MEMORY", "MB", 800.0)])], sender="ue_chaos_authority",
                 expect=exp("REFUSED", "PROVIDER_ENVIRONMENT_MISMATCH", False, True)),
            step("reconcile", "positive/reconcile_measured_ue_provider.json", sender="ue_chaos_authority",
                 expect=exp("ACCEPTED", "RECONCILED", True, False, credit_applied=True)),
        ],
        {"offers_state": {"offer_A": "APPLIED_RECONCILED"}, "measured_credits_mb": 200})

    # D-11 raw JSON invalid cases + positive raw safe integer.
    raw_steps = []
    for name, code in [
        ("leading_zero.json", "JSON_SYNTAX_ERROR"), ("trailing_dot.json", "JSON_SYNTAX_ERROR"),
        ("extreme_exponent.json", "NONFINITE_NUMBER"), ("nan_literal.json", "NONFINITE_NUMBER"),
        ("infinity_literal.json", "NONFINITE_NUMBER"), ("duplicate_key_root.json", "DUPLICATE_JSON_KEY"),
        ("duplicate_key_nested.json", "DUPLICATE_JSON_KEY"), ("invalid_utf8.json", "INVALID_UTF8"),
        ("lone_surrogate.json", "LONE_SURROGATE"), ("utf8_bom.json", "UTF8_BOM_NOT_ALLOWED"),
        ("trailing_garbage.json", "TRAILING_DATA"), ("deep_nesting.json", "JSON_DEPTH_EXCEEDED"),
        ("integer_out_of_safe_range.json", "INTEGER_OUT_OF_SAFE_RANGE"),
    ]:
        raw_steps.append(step("submit_offer", raw_fixture=f"raw_invalid/{name}", sender="spf_owner",
                              expect=exp("REFUSED", code, False, True)))
    add("D11_strict_json_parser_rejects_raw_invalid", "Raw textual negatives rejected before schema/mutation with typed parse errors", ["D-11"], ["I-01", "I-02"],
        raw_steps,
        {"offers_state": {}})

    # D-12 integer precision safe domain: out-of-range rejected, max safe roundtrip exact.
    add("D12_integer_precision_safe_domain", "Out-of-range integer rejected; max safe integer roundtrips exactly in canonical output", ["D-12"], ["I-02", "A-03"],
        [
            step("submit_offer", "negative/offer_integer_out_of_safe_range.json", sender="spf_owner",
                 expect=exp("REFUSED", "INTEGER_OUT_OF_SAFE_RANGE", False, True)),
            step("submit_offer", "positive/offer_safe_integer_boundary.json", sender="spf_owner",
                 expect=exp("ACCEPTED", "OFFER_REGISTERED", True, False, wire_output_created_at_exact=MAX_SAFE_INT)),
        ],
        {"offers_state": {"offer_I": "REQUESTED"}})

    # D-13 duplicate notice id exact replay / changed payload conflict.
    add("D13_duplicate_notice_id_idempotent_or_conflict", "Duplicate notice_id exact replay no-op; changed payload conflict no cap mutation", ["D-13"], ["D-02", "D-03", "G-01"],
        [
            step("submit_offer", OFF, sender="spf_owner", expect=exp("ACCEPTED", "OFFER_REGISTERED")),
            step("reserve_offer", args={"offer_id": "offer_A"}, sender="spf_authority", expect=exp("ACCEPTED", "RESERVED")),
            step("apply_capacity_shrink", SHR, sender="sar_budget_authority",
                 expect=exp("UNRESOLVED", "UNRESOLVED_EXPLICIT_NO_FORCED_DEALLOCATION_SAFE_RELEASES_ONLY", True, False, overcommitted=True)),
            step("apply_capacity_shrink", SHR, sender="sar_budget_authority",
                 expect=exp("DUPLICATE_NOOP", "DUPLICATE_EXACT_REPLAY_NOOP", False, True, duplicate=True)),
            step("apply_capacity_shrink", SHR, patch=[pset("new_cap", [estimate("MEMORY", "MB", 5700.0, 0.9)]), pset("message_id", "msg_shrink_2")], sender="sar_budget_authority",
                 expect=exp("REFUSED", "ID_CONFLICT_CHANGED_PAYLOAD", False, True)),
        ],
        {"offers_state": {"offer_A": "RESERVED"}, "cap_mb": 5600, "pending_reserved_total_mb": 800})

    # Ambiguity A-01 ACK in RESERVED allowed; ACK in REQUESTED refused.
    add("A01_ack_in_reserved_allowed_and_requested_refused", "ACK in RESERVED explicitly allowed; ACK in REQUESTED refused", ["D-02"], ["E-01"],
        [
            step("submit_offer", OFF, sender="spf_owner", expect=exp("ACCEPTED", "OFFER_REGISTERED")),
            step("submit_ack", ACK, sender="spf_applier", expect=exp("REFUSED", "ACK_NOT_EXPECTED_IN_STATE", False, True)),
            step("reserve_offer", args={"offer_id": "offer_A"}, sender="spf_authority", expect=exp("ACCEPTED", "RESERVED", True, False)),
            step("submit_ack", ACK, sender="spf_applier", expect=exp("ACCEPTED", "ACK_ACCEPTED", True, False, lifecycle_state="APPLIED_ACK_AWAITING_RECONCILE", credits_resource=False)),
        ],
        {"offers_state": {"offer_A": "APPLIED_ACK_AWAITING_RECONCILE"}, "pending_reserved_total_mb": 800})

    # Ambiguity A-02 mandatory failed ACK preserves existing support and records unsatisfied requirements.
    add("A02_mandatory_failed_ack_preserves_support_records_unsatisfied", "Mandatory failed ACK releases only unexecuted reservation, preserves existing support, records unsatisfied mandatory requirements", ["D-10"], ["E-03", "H-02"],
        [
            step("submit_offer", MAND, sender="spf_owner", expect=exp("ACCEPTED", "OFFER_REGISTERED")),
            step("reserve_offer", args={"offer_id": "offer_M"}, sender="spf_authority", expect=exp("ACCEPTED", "RESERVED", True, False)),
            step("submit_ack", "positive/ack_applied_pending_reconcile.json", patch=[pset("ack_id", "ack_M_fail"), pset("offer_id", "offer_M"), pset("transaction_id", "txn_M"), pset("message_id", "msg_ack_M_fail"), pset("ack_status", "FAILED"), pset("lifecycle_state", "FAILED")], sender="spf_applier",
                 expect=exp("ACCEPTED", "FAILURE_ACK_RESERVATION_RELEASED_NO_CREDIT", True, False, lifecycle_state="FAILED", credits_resource=False, credit_applied=False, protected_support_released=False)),
            step("cancel_offer", CAN, patch=[pset("offer_id", "offer_M"), pset("transaction_id", "txn_M"), pset("cancel_id", "cancel_M_after")], sender="spf_owner",
                 expect=exp("REFUSED", "MANDATORY_SUPPORT_NOT_CANCELLABLE", False, True)),
        ],
        {"offers_state": {"offer_M": "FAILED"}, "mandatory_admitted": True, "failed_mandatory_requirements_count": 1, "pending_reserved_total_mb": 0})

    # C-05 epoch recovery path.
    add("C05_epoch_recovery_stale_refused_then_refresh_and_reissue", "Stale messages refused; trusted refresh preserves obligations; reissued current-epoch CANCEL/RECONCILE accepted", ["D-03"], ["C-04", "C-05", "E-02"],
        [
            step("submit_offer", OFF, sender="spf_owner", expect=exp("ACCEPTED", "OFFER_REGISTERED")),
            step("reserve_offer", args={"offer_id": "offer_A"}, sender="spf_authority", expect=exp("ACCEPTED", "RESERVED", True, False)),
            step("cancel_offer", CAN, sender="spf_owner", expect=exp("ACCEPTED", "CANCELLED", True, False)),
            step("submit_offer", OFF, patch=[pset("offer_id", "offer_B"), pset("transaction_id", "txn_B"), pset("message_id", "msg_offer_B")], sender="spf_owner",
                 expect=exp("ACCEPTED", "OFFER_REGISTERED", True, False)),
            step("reserve_offer", args={"offer_id": "offer_B"}, sender="spf_authority", expect=exp("ACCEPTED", "RESERVED", True, False)),
            step("refresh_epoch", args={"new_epoch": {**TRUSTED_EPOCH, "generation": 4, "state_revision": 8}}, sender="spf_authority",
                 expect=exp("ACCEPTED", "EPOCH_REFRESHED", True, False)),
            step("cancel_offer", CAN, patch=[pset("offer_id", "offer_B"), pset("transaction_id", "txn_B"), pset("cancel_id", "cancel_B_old_epoch"), pset("message_id", "msg_cancel_B_old")], sender="spf_owner",
                 expect=exp("REFUSED", "STALE_VALIDITY_EPOCH_OR_REVISION", False, True)),
            step("cancel_offer", CAN, patch=[pset("offer_id", "offer_B"), pset("transaction_id", "txn_B"), pset("cancel_id", "cancel_B_new_epoch"), pset("message_id", "msg_cancel_B_new"), pset("validity_epoch.generation", 4), pset("validity_epoch.state_revision", 8)], sender="spf_owner",
                 expect=exp("ACCEPTED", "CANCELLED", True, False)),
        ],
        {"offers_state": {"offer_A": "CANCELLED", "offer_B": "CANCELLED"}, "pending_reserved_total_mb": 0, "expected_epoch_generation": 4})

    # F-04 current_committed includes pending reserve + domain locality.
    add("F04_current_committed_includes_pending_reserve_and_domain_locality", "current_committed mismatch refused; correct total including reserve accepted; domain locality separate from body", ["D-03", "D-07", "D-08"], ["C-03", "F-04"],
        [
            step("submit_offer", OFF, sender="spf_owner", expect=exp("ACCEPTED", "OFFER_REGISTERED")),
            step("reserve_offer", args={"offer_id": "offer_A"}, sender="spf_authority", expect=exp("ACCEPTED", "RESERVED")),
            step("apply_capacity_shrink", SHR, patch=[pset("current_committed", [measured("MEMORY", "MB", 5000.0)])], sender="sar_budget_authority",
                 expect=exp("REFUSED", "CURRENT_COMMITTED_MISMATCH", False, True)),
            step("apply_capacity_shrink", SHR, sender="sar_budget_authority",
                 expect=exp("UNRESOLVED", "UNRESOLVED_EXPLICIT_NO_FORCED_DEALLOCATION_SAFE_RELEASES_ONLY", True, False, overcommitted=True)),
        ],
        {"cap_mb": 5600, "pending_reserved_total_mb": 800, "overcommitted": True})

    # Resource dimensions/fractional policy.
    add("F05_resource_dimensions_fractional_policy", "Unsupported kind/unit and fractional accounting rejected; MEMORY/MB integer-valued accepted", ["D-11"], ["F-01", "F-02", "I-03"],
        [
            step("submit_offer", OFF, patch=[pset("resource_vector.temporary_peak", [estimate("CPU_TIME", "ms", 100.0, 0.7)])], sender="spf_owner",
                 expect=exp("ACCEPTED", "OFFER_REGISTERED", True, False)),
            step("reserve_offer", args={"offer_id": "offer_A"}, sender="spf_authority",
                 expect=exp("REFUSED", "UNSUPPORTED_RESOURCE_DIMENSION", False, True)),
            step("submit_offer", OFF, patch=[pset("offer_id", "offer_GB"), pset("transaction_id", "txn_GB"), pset("message_id", "msg_GB"), pset("resource_vector.temporary_peak", [estimate("MEMORY", "GB", 1.0, 0.7)])], sender="spf_owner",
                 expect=exp("ACCEPTED", "OFFER_REGISTERED", True, False)),
            step("reserve_offer", args={"offer_id": "offer_GB"}, sender="spf_authority",
                 expect=exp("REFUSED", "UNSUPPORTED_RESOURCE_DIMENSION", False, True)),
            step("submit_offer", OFF, patch=[pset("offer_id", "offer_frac"), pset("transaction_id", "txn_frac"), pset("message_id", "msg_frac"), pset("resource_vector.temporary_peak", [estimate("MEMORY", "MB", 0.5, 0.7)])], sender="spf_owner",
                 expect=exp("ACCEPTED", "OFFER_REGISTERED", True, False)),
            step("reserve_offer", args={"offer_id": "offer_frac"}, sender="spf_authority",
                 expect=exp("REFUSED", "FRACTIONAL_RESOURCE_UNSUPPORTED", False, True)),
            step("submit_offer", OFF, patch=[pset("offer_id", "offer_floatint"), pset("transaction_id", "txn_floatint"), pset("message_id", "msg_floatint"), pset("resource_vector.temporary_peak", [estimate("MEMORY", "MB", 100.0, 0.7)])], sender="spf_owner",
                 expect=exp("ACCEPTED", "OFFER_REGISTERED", True, False)),
            step("reserve_offer", args={"offer_id": "offer_floatint"}, sender="spf_authority",
                 expect=exp("ACCEPTED", "RESERVED", True, False, details_accounted_dimensions=["MEMORY/MB"])),
        ],
        {"pending_reserved_total_mb": 100, "offers_state": {"offer_A": "REQUESTED", "offer_GB": "REQUESTED", "offer_frac": "REQUESTED", "offer_floatint": "RESERVED"}})

    # Replay/conflict across offer/ack/reconcile/cancel.
    add("D02b_exact_replay_noop_changed_payload_conflict_all_ids", "Exact replay accepted IDs no-op no mutation/credit; changed payload conflicts for offer/ack/reconcile", ["D-02", "D-05", "D-13"], ["D-01", "D-02"],
        [
            step("submit_offer", OFF, sender="spf_owner", expect=exp("ACCEPTED", "OFFER_REGISTERED")),
            step("submit_offer", OFF, sender="spf_owner", expect=exp("DUPLICATE_NOOP", "DUPLICATE_EXACT_REPLAY_NOOP", False, True, duplicate=True)),
            step("submit_offer", OFF, patch=[pset("scope", "OPTIONAL_VISUAL"), pset("allowed_option_id", "optional.visual.x")], sender="spf_owner",
                 expect=exp("REFUSED", "ID_CONFLICT_CHANGED_PAYLOAD", False, True)),
            step("reserve_offer", args={"offer_id": "offer_A"}, sender="spf_authority", expect=exp("ACCEPTED", "RESERVED")),
            step("submit_ack", ACK, sender="spf_applier", expect=exp("ACCEPTED", "ACK_ACCEPTED", True, False)),
            step("submit_ack", ACK, sender="spf_applier", expect=exp("DUPLICATE_NOOP", "DUPLICATE_EXACT_REPLAY_NOOP", False, True, duplicate=True, credit_applied=False)),
            step("submit_ack", ACK, patch=[pset("ack_status", "FAILED"), pset("lifecycle_state", "FAILED")], sender="spf_applier",
                 expect=exp("REFUSED", "ID_CONFLICT_CHANGED_PAYLOAD", False, True)),
            step("reconcile", REC, sender="spf_authority", expect=exp("ACCEPTED", "RECONCILED", True, False, credit_applied=True, measured_savings_credited_mb=200)),
            step("reconcile", REC, sender="spf_authority", expect=exp("DUPLICATE_NOOP", "DUPLICATE_EXACT_REPLAY_NOOP", False, True, duplicate=True, credit_applied=False)),
            step("reconcile", REC, patch=[pset("measured_savings", [measured("MEMORY", "MB", 300.0)])], sender="spf_authority",
                 expect=exp("REFUSED", "ID_CONFLICT_CHANGED_PAYLOAD", False, True)),
        ],
        {"offers_state": {"offer_A": "APPLIED_RECONCILED"}, "measured_credits_mb": 200})

    # Peak overflow optional refused no mutation; mandatory conflict unresolved.
    add("E04_peak_overflow_optional_refused_mandatory_conflict_unresolved", "Optional reserve overflow refused no mutation; mandatory overflow UNRESOLVED retains old support", ["D-07", "D-09"], ["F-03", "H-02"],
        [
            step("submit_offer", OFF, patch=[pset("resource_vector.temporary_peak", [estimate("MEMORY", "MB", 2000.0, 0.7)])], sender="spf_owner", expect=exp("ACCEPTED", "OFFER_REGISTERED")),
            step("reserve_offer", args={"offer_id": "offer_A"}, sender="spf_authority",
                 expect=exp("REFUSED", "INSUFFICIENT_BUDGET_FOR_TRANSITIONAL_PEAK", False, True)),
            step("submit_offer", MAND, patch=[pset("resource_vector.temporary_peak", [estimate("MEMORY", "MB", 3000.0, 0.7)])], sender="spf_owner", expect=exp("ACCEPTED", "OFFER_REGISTERED", True, False)),
            step("reserve_offer", args={"offer_id": "offer_M"}, sender="spf_authority",
                 expect=exp("UNRESOLVED", "UNRESOLVED_MANDATORY_SUPPORT_CONFLICT_OLD_SUPPORT_RETAINED", True, False, lifecycle_state="UNRESOLVED")),
        ],
        {"offers_state": {"offer_A": "REQUESTED", "offer_M": "UNRESOLVED"}, "pending_reserved_total_mb": 0, "mandatory_admitted": True})

    # Output schema validation + declaration valid.
    add("A03_declaration_and_output_schema_validation", "Declaration validates; all accepted results/wire outputs schema-valid; diagnostic results separate typed objects", ["D-01"], ["A-03", "B-02"],
        [
            step("declare_contract", "positive/contract_declaration.json", sender="spf_contract_authority",
                 expect=exp("ACCEPTED", "CONTRACT_DECLARATION_VALID", False, True)),
            step("submit_offer", OFF, sender="spf_owner", expect=exp("ACCEPTED", "OFFER_REGISTERED", True, False, wire_output_required=True)),
            step("reserve_offer", args={"offer_id": "offer_A"}, sender="spf_authority", expect=exp("ACCEPTED", "RESERVED", True, False, wire_output_required=True)),
        ],
        {"offers_state": {"offer_A": "RESERVED"}})

    # D-14 conformance entry (executable gate check; not a mutation scenario).
    add("D14_reproducible_canonical_bytes_and_git_blobs", "SPF canonical bytes immutable/reproducible via * -text git blobs and clean git archive; SAR must adopt EOL recipe", ["D-14"], ["A-03"], [],
        {}, kind="conformance", conformance_checks=[
            "gitattributes_star_not_text_present",
            "pinned_v2_0_blobs_match_clean_git_archive",
            "legacy_v1_blobs_immutable",
            "v2_1_manifest_hashes_match_working_bytes",
            "schema_meta_valid_draft202012",
        ])

    findings_list = sorted({f for s in scenarios for f in s["findings"]})
    return {
        "schema_version": "1.0",
        "contract_version": CONTRACT_VERSION,
        "gate": "SPF-SAR-CONTRACT-HARDENING-1",
        "note": "Data/expected-outcome scenarios for SAR and independent SPF reference state machine. SAR must implement its own adapter; SPF Python is not a runtime dependency.",
        "scenario_count": len(scenarios),
        "findings_covered": findings_list,
        "scenarios": scenarios,
    }


def build_trace_matrix() -> dict:
    findings = {
        "D-01": ("A-01,A-02,A-03", "negative/offer_extra_field.json; negative/offer_authority_physical_sar.json", "D01_wire_boundary_schema_invalid_offer_rejected; A03_declaration_and_output_schema_validation", "SAR: every external entrypoint strict parse+schema+semantic before mutation; raw methods not public wire boundary; all outputs schema validated. SPF: normative boundary/output rules + reference implementation."),
        "D-02": ("A-02,B-01,B-05,E-01", "positive/cancel_optional.json; positive/expire_optional.json", "D02_route_op_message_type_mismatch_rejected; A01_ack_in_reserved_allowed_and_requested_refused", "SAR: dispatch strictly by operation->message_type; reject mismatch; enforce owner/trusted table; never reroute CANCEL as EXPIRE."),
        "D-03": ("C-01,C-03,C-04,C-05", "positive/capacity_shrink_overcommitted.json; raw positive/cancel/expire", "D03_stale_epoch_wrong_locality_all_messages_rejected; C05_epoch_recovery_stale_refused_then_refresh_and_reissue", "SAR: enforce full epoch+locality on CANCEL/EXPIRE/CAPACITY_SHRINK before mutation; trusted epoch refresh/reissue recovery; no stale ledger writes."),
        "D-04": ("C-01,C-02", "negative/offer_locality_mismatch.json; positive/offer_optional_preload.json", "D04_locality_scope_count_ids_mismatch_rejected", "SAR: compare scope, count, sorted unique ids and representation ids against expected locality; wrong locality no mutation."),
        "D-05": ("D-01,B-03", "positive/reconcile_measured_once.json; positive/ack_applied_pending_reconcile.json", "D05_ack_reconcile_wrong_transaction_rejected; D02b_exact_replay_noop_changed_payload_conflict_all_ids", "SAR: bind ACK/RECONCILE/CANCEL/EXPIRE to offer_id+transaction_id and reject mismatch before state/credit; replay/conflict handling."),
        "D-06": ("E-01,E-02,D-02", "positive/cancel_optional.json; positive/expire_optional.json", "D06_terminal_states_not_reopened", "SAR: immutable terminal states; exact accepted replay DUPLICATE_NOOP only; reject new transitions/late ACK after terminal."),
        "D-07": ("F-03,G-01", "positive/capacity_shrink_overcommitted.json; positive/cancel_optional.json", "D07_overcommitted_recovery_after_safe_release", "SAR: derive overcommitted after every mutation from committed+pending>cap; clear after safe release; do not keep sticky overcommitted flag."),
        "D-08": ("B-04,F-03,G-02", "positive/decision_truthful_overcommit.json; positive/reconcile_measured_once.json", "D08_reconcile_truthful_actual_over_cap", "SAR: accept valid authoritative actual over cap truthfully with overcommitted=true/UNRESOLVED, update peak, no under-cap claim; refuse non-authoritative/invalid no mutation."),
        "D-09": ("H-01,H-02", "positive/offer_mandatory_support.json", "D09_mandatory_over_cap_wire_refusal; D09b_mandatory_under_cap_positive_admitted", "SAR: mandatory-first on real wire path; trusted required/cap source; over-cap explicit REFUSED all unsatisfied/zero optional/no reserve/caps unchanged."),
        "D-10": ("B-01,B-02,B-03,B-04,B-05", "positive/reconcile_measured_ue_provider.json; positive/capacity_shrink_overcommitted.json", "D10_authority_owner_provider_environment_conflicts; D10b_provider_environment_correlation_ue_provider", "SAR: trusted sender identity table; owner role must equal provider for reconcile; provider/env correlation; SAR-only shrink; no SPF self-granted authority."),
        "D-11": ("I-01,I-02,I-03", "raw_invalid/*.json (14 files incl positive control); positive/offer_safe_integer_boundary.json", "D11_strict_json_parser_rejects_raw_invalid; F05_resource_dimensions_fractional_policy", "SAR: replace permissive JSON parser with strict RFC-compatible parser (UTF-8/BOM/duplicates/nonfinite/surrogates/depth/trailing); reject nonfinite in Python; no silent coercion."),
        "D-12": ("I-02,A-03", "positive/offer_safe_integer_boundary.json; negative/offer_integer_out_of_safe_range.json; raw_invalid/integer_out_of_safe_range.json", "D12_integer_precision_safe_domain", "SAR: preserve safe integers exactly in canonical output; reject >2^53-1 explicitly; no double lossy serialization; use 64-bit/exact serializer for timestamps."),
        "D-13": ("D-02,D-03,G-01", "positive/capacity_shrink_overcommitted.json", "D13_duplicate_notice_id_idempotent_or_conflict", "SAR: track notice_id with fingerprint; exact duplicate no-op; changed payload conflict no cap mutation."),
        "D-14": ("A-03", "all canonical v2.1 files; .gitattributes * -text; pinned v2.0/legacy blobs", "D14_reproducible_canonical_bytes_and_git_blobs (conformance checks)", "SAR: adopt byte-preserving EOL policy (.gitattributes/other), recompute provenance hashes from clean git blobs/archive, verify clean checkout reproduces exact schema bytes/tests. SPF: * -text already preserves exact bytes; evidence archive proof."),
    }
    entries = []
    for did, (clauses, fixtures, scenarios, responsibility) in findings.items():
        entries.append({
            "finding_id": did, "normative_clauses": [c.strip() for c in clauses.split(",")],
            "fixtures": [f.strip() for f in fixtures.split(";")], "scenarios": [s.strip() for s in scenarios.split(";")],
            "sar_responsibility": responsibility, "spf_responsibility": "Normative rule + independent reference behavior/fixture tested in SPF only; no SAR implementation claim.",
            "sar_status": "NOT_IMPLEMENTED_IN_THIS_GATE; SAR_OWN_REMEDIATION_REQUIRED",
        })
    return {
        "schema_version": "1.0", "contract_version": CONTRACT_VERSION, "gate": "SPF-SAR-CONTRACT-HARDENING-1",
        "note": "D-01..D-14 trace: audit finding -> normative clause -> fixture/scenario -> SAR responsibility. SPF does not claim SAR defects fixed; local contract hardening only.",
        "findings_total": len(entries), "entries": entries,
    }


def git_show_sha256(repo, commit, rel):
    proc = subprocess.run(["git", "-C", str(repo), "show", f"{commit}:{rel}"], stdin=subprocess.DEVNULL,
                          capture_output=True, check=True)
    return sha256_bytes(proc.stdout)


def build_migration_packet(fixtures, scenarios, schema, result_schema, spec, trace) -> dict:
    old_packet = json.loads((SAR_DIR / "spf-sar-migration-packet.json").read_text(encoding="utf-8"))
    sar_repo = Path("C:/Users/Hasee/Desktop/projekt/SangiusAdaptiveRuntime")
    sar_hashes = old_packet["sar_observed"]["file_sha256_at_pinned_commit"]
    live_head = None
    dirty = None
    try:
        p = subprocess.run(["git", "-C", str(sar_repo), "rev-parse", "HEAD"], stdin=subprocess.DEVNULL,
                           capture_output=True, text=True, check=True)
        live_head = p.stdout.strip()
        s = subprocess.run(["git", "-C", str(sar_repo), "status", "--porcelain"], stdin=subprocess.DEVNULL,
                           capture_output=True, text=True, check=False)
        dirty = bool(s.stdout.strip())
    except Exception:
        pass
    packet = {
        "schema_version": "1.0",
        "packet_id": "SPF-SAR-MIGRATION-2.1",
        "generated_gate": "SPF-SAR-CONTRACT-HARDENING-1",
        "contract_version": CONTRACT_VERSION,
        "schema_version_target": SCHEMA_VERSION,
        "supersedes": "SPF-SAR-2.0 (Integration/SAR/spf-sar-contract.v2.schema.json, preserved immutable)",
        "status": "PARTIAL",
        "local_gate_status": "SPF_CONTRACT_HARDENED_LOCAL",
        "sar_schema_match": False,
        "runtime_integration": False,
        "actuator_grant": "NONE_IN_THIS_GATE",
        "automatic_actuator": False,
        "source_commit": SPF_SOURCE_SNAPSHOT,
        "contract_baseline_commit": SPF_CONTRACT_BASELINE,
        "spf_pre_gate_head": "d1b8a17",
        "new_spf_pin_resolution": {
            "method": "Resolve the corrective commit containing this packet (or git tag spf-sar-contract-v2.1 created on that commit). Packet content cannot self-reference its own commit hash.",
            "command": "git -C C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework rev-parse spf-sar-contract-v2.1",
            "expected_tag": "spf-sar-contract-v2.1",
            "fallback_command": "git -C C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework log -1 --format=%H -- Integration/SAR/spf-sar-migration-packet.v2.1.json",
            "contract_revision_sha256": sha256_bytes((json.dumps(schema, sort_keys=True) + json.dumps(result_schema, sort_keys=True) + json.dumps(spec, sort_keys=True) + json.dumps(scenarios, sort_keys=True) + json.dumps(trace, sort_keys=True)).encode("utf-8")),
        },
        "sar_observed": {
            "repository": "C:/Users/Hasee/Desktop/projekt/SangiusAdaptiveRuntime",
            "audited_target_commit": SAR_AUDITED_TARGET,
            "historical_baseline_pinned_commit": SAR_HISTORICAL_BASELINE,
            "live_head_observed": live_head,
            "worktree_dirty_observed": dirty,
            "read_only": True,
            "sar_modified": False,
            "mock_contract_version": "SAR-SPF-CONTRACT-MOCK-1.0",
            "mock_status": "MOCK_VERIFIED_NOT_RUNTIME_INTEGRATION",
            "compatibility_verdict": "AUDIT_BLOCKED_CONTRACT_HARDENED_LOCAL_SAR_REMEDIATION_REQUIRED",
            "file_sha256_at_pinned_commit": sar_hashes,
            "hash_algorithm": "sha256",
            "note": "SAR and Game were read READ-ONLY only; no SAR remediation implemented in this gate. SAR must own its adapter/ledger/parser/evidence remediation and validate in its own session; SAR_SCHEMA_MATCH remains NOT claimed.",
        },
        "spf_artifacts": {
            "legacy_v1_schema": {
                "path": "Integration/SAR/spf-sar-interface.schema.json",
                "sha256": sha256_file(SAR_DIR / "spf-sar-interface.schema.json"), "immutable": True,
            },
            "legacy_v1_fixture": {
                "path": "Integration/SAR/spf-sar-interface.fixture.json",
                "sha256": sha256_file(SAR_DIR / "spf-sar-interface.fixture.json"), "immutable": True,
                "known_defect": "2 NOT_MEASURED_UE values reproduced with real jsonschema; immutable legacy v1.0.",
            },
            "pinned_v2_0_schema": {
                "path": "Integration/SAR/spf-sar-contract.v2.schema.json",
                "sha256": sha256_file(SAR_DIR / "spf-sar-contract.v2.schema.json"), "immutable": True,
                "contract_version": "SPF-SAR-2.0",
            },
            "pinned_v2_0_migration_packet": {
                "path": "Integration/SAR/spf-sar-migration-packet.json",
                "sha256": sha256_file(SAR_DIR / "spf-sar-migration-packet.json"), "immutable_history": True,
            },
            "v2_1_schema": {
                "path": str(SCHEMA_PATH.relative_to(ROOT)).replace("\\", "/"),
                "sha256": sha256_file(SCHEMA_PATH), "contract_version": CONTRACT_VERSION,
                "schema_version": SCHEMA_VERSION, "json_schema_draft": "2020-12",
            },
            "v2_1_operation_result_schema": {
                "path": str(RESULT_SCHEMA_PATH.relative_to(ROOT)).replace("\\", "/"),
                "sha256": sha256_file(RESULT_SCHEMA_PATH),
            },
            "v2_1_semantic_spec": {
                "path": str(SEMANTIC_PATH.relative_to(ROOT)).replace("\\", "/"),
                "sha256": sha256_file(SEMANTIC_PATH), "rule_count": len(spec["rules"]),
            },
            "v2_1_fixture_manifest": {
                "path": str(MANIFEST_PATH.relative_to(ROOT)).replace("\\", "/"),
                "sha256": sha256_file(MANIFEST_PATH), "fixture_count": len(fixtures),
                "positive_count": sum(1 for f in fixtures if f["expected_valid"]),
                "negative_count": sum(1 for f in fixtures if not f["expected_valid"]),
                "parsed_json_count": sum(1 for f in fixtures if f["kind"] == "parsed_json"),
                "raw_text_count": sum(1 for f in fixtures if f["kind"] == "raw_text"),
            },
            "v2_1_behavioral_scenarios": {
                "path": str(BEHAVIORAL_PATH.relative_to(ROOT)).replace("\\", "/"),
                "sha256": sha256_file(BEHAVIORAL_PATH), "scenario_count": scenarios["scenario_count"],
                "findings_covered": scenarios["findings_covered"],
            },
            "v2_1_trace_matrix": {
                "path": str(TRACE_PATH.relative_to(ROOT)).replace("\\", "/"),
                "sha256": sha256_file(TRACE_PATH), "findings_total": trace["findings_total"],
            },
            "interface_doc": "SPF-SAR-INTERFACE.md",
            "hardening_report_doc": "SPF-SAR-CONTRACT-HARDENING-1.md",
            "reference_module": "Core/python/spf/sar_contract_v21.py",
            "tests": "Tests/test_sar_contract_hardening.py",
            "builder": "Tools/build_sar_contract_v21.py",
            "requirements_contract": "Integration/SAR/requirements-contract.txt",
            "evidence": "Evidence/sar-contract-hardening.json",
        },
        "changes_from_v2_0": [
            "Explicit version bump: schema_version 2.1, contract_version SPF-SAR-2.1, supported_versions [2.1], minimum_required_version 2.1; no silent downgrade/fallback; v2.0 preserved immutable in history.",
            "Strict RFC-compatible UTF-8 JSON parser mandatory at every external boundary: no BOM/invalid UTF-8/lone surrogates/duplicate keys/nonfinite/overflow/trailing data/depth>64/leading zero/trailing dot; raw textual negatives separate from parsed JSON fixtures.",
            "Explicit safe integer domain [-9007199254740991, 9007199254740991] (unsigned fields non-negative): 9007199254740993 rejected INTEGER_OUT_OF_SAFE_RANGE; max safe integer exact roundtrip. Fractional accounting values rejected; integer-valued 800.0 normalized to 800; no hidden epsilon.",
            "Operation->message_type exact table; owner identity must match trusted session context and allowed per message type; authority role table; RECONCILE owner_role==authoritative_provider; provider/environment table SPF->MEASURED_STANDALONE/STANDALONE, UE_CHAOS->MEASURED_UE/UE_RUNTIME; estimates/theoretical/NOT_MEASURED never credited.",
            "Full locality comparison scope/world/region/coord/version/representation_ids/count/ids (order-insensitive canonical set) on transaction-bound messages; CAPACITY_SHRINK uses trusted budget-domain locality (not forced body scope).",
            "Full validity_epoch comparison on ALL message types including CANCEL/EXPIRE/CAPACITY_SHRINK; trusted SPF epoch refresh/reissue recovery preserves obligations/reservations.",
            "ID binding/replay: exact accepted replay returns DUPLICATE_NOOP with zero mutation; changed payload/owner under same ID refused ID_CONFLICT_CHANGED_PAYLOAD; notice_id included; transaction_id must match offer.",
            "Lifecycle table: ACK allowed in RESERVED or PENDING (A-01); terminal states immutable; late/repeated terminal transitions rejected; failed ACK releases unexecuted reservation only, mandatory support preserved and failed mandatory requirements recorded.",
            "Derived overcommit recomputed after every mutation; safe releases clear flag and allow allocation within cap; CAPACITY_SHRINK.current_committed must equal committed_steady+pending_reserved_total (includes pending reserve); shrink requires SAR_BUDGET domain, physical_caps_modified=false, new_cap<=cap.",
            "Authoritative measured actual over cap on RECONCILE is truthful accepted overcommit (ACCEPTED_OVERCOMMITTED_TRUTHFUL / DECISION outcome UNRESOLVED, overcommitted=true reason AUTHORITATIVE_ACTUAL_OVER_CAP, peak updated, new allocations forbidden); non-authoritative/invalid measurements refused no mutation.",
            "Mandatory over-cap admission enforced on real wire path: explicit REFUSED MANDATORY_REQUIRED_OVER_HARD_CAP with all required unsatisfied, zero optional admitted, no reserve/caps mutation; trusted context is source of required/admitted/cap.",
            "Supported ledger dimension MEMORY/MB only; unsupported kinds/units in accounting vectors fail closed UNSUPPORTED_RESOURCE_DIMENSION; estimated/theoretical descriptive components never credited.",
            "Separate strict operation-result schema; all canonical outputs schema-valid; DECISION wire outputs validated against main schema; diagnostic results not masqueraded as wire messages; DECISION optional overcommitted/overcommit_reason.",
            "Canonical bytes/EOL: SPF repository has .gitattributes '* -text' (exact bytes in blobs/archive); v2.1 fixture manifest and packet hashes from bytes; clean git archive proof for pinned v2.0/legacy; SAR must adopt byte-preserving EOL recipe (D-14).",
        ],
        "old_canonical_snapshot_handling": {
            "policy": "v1.0 and v2.0 files remain immutable in history for reproduction; v2.1 is a new explicit version. SAR must reject v1.0/v2.0 explicitly with UNSUPPORTED_CONTRACT_VERSION / no silent downgrade, and migrate to v2.1 fixtures/scenarios in its own session.",
            "legacy_v1_defect": "Reproduced 2 NOT_MEASURED_UE enum errors; unchanged; maps to NOT_MEASURED+UE_RUNTIME+value=null.",
            "v2_0_supersession": "v2.1 supersedes v2.0 contract/handoff (migration packet v2.0 history untouched); v2.0 fixtures/scenarios preserved for regression evidence.",
            "clean_read_only_extraction": [
                "git -C C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework show spf-sar-contract-v2.1:Integration/SAR/spf-sar-contract.v2.1.schema.json",
                "git -C C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework archive spf-sar-contract-v2.1 Integration/SAR | tar -x -C <temp>",
                "Verify SHA-256 against spf_artifacts hashes in this packet; do not copy working-tree bytes over git objects.",
            ],
        },
        "unsupported_features": [
            "SAR adapter C++/Python implementation changes (owned by SAR remediation session; not modified here).",
            "Runtime session authentication/trust boundary (offline fixture trusted context model only; runtime auth not implemented).",
            "Thread-safety/concurrent/crash consistency or production atomicity (reference ledger sequential single-threaded in-process only).",
            "Multi-resource accounting beyond MEMORY/MB (CPU/GPU/IO/WORK_UNITS fail closed in accounting vectors in this version).",
            "UE shadow adapter integration (legacy SpfContract/SpfScenario remains disconnected; no runtime bridge/actuator).",
            "Automatic actuator or any SAR_SCHEMA_MATCH claim (false/PARTIAL).",
        ],
        "field_mapping": old_packet["field_mapping"],
        "enum_mappings": old_packet["enum_mappings"],
        "incompatibilities": list(old_packet["incompatibilities"]) + [
            {"id": "INC-013", "summary": "v2.1 hardening is wire-breaking by explicit version (2.1/SPF-SAR-2.1): strict parser, trusted authority table, operation routing, full epoch/locality on all messages, terminal guards, derived overcommit/truthful actual reconcile, mandatory wire refusal, safe integer domain, duplicate notice conflict; v2.0 adapter is not v2.1-compliant.", "required_action": "SAR must implement v2.1 semantics/parser/output checks and prove with its own tests; no SAR_SCHEMA_MATCH claim in SPF."}
        ],
        "sar_actions": [
            "Make raw C++ CLI spf-v2-session and Python raw methods non-public or validate strict JSON+schema+semantic before mutation; validate all outputs; separate diagnostic result type from wire messages (D-01/D-11/D-12).",
            "Route strictly by operation->message_type; enforce trusted session identity/role/owner table; provider/environment correlation; SAR-only CAPACITY_SHRINK; no SPF role self-assignment (D-02/D-10).",
            "Enforce full validity_epoch and locality (scope/count/ids/world/region/coord/representation) on every message incl CANCEL/EXPIRE/CAPACITY_SHRINK; implement trusted epoch refresh + reissue recovery preserving reservations (D-03/D-04).",
            "Bind ACK/RECONCILE/CANCEL/EXPIRE to offer_id+transaction_id; exact replay DUPLICATE_NOOP; changed payload/owner conflict no mutation; track notice_id (D-05/D-13).",
            "Enforce immutable terminal states and full lifecycle table; ACK in RESERVED allowed; mandatory failed ACK preserves existing support and records failed requirements (D-06, A-01/A-02).",
            "Recompute derived overcommitted after every mutation; make safe release clear flag; reconcile valid authoritative actual > cap truthfully overcommitted/UNRESOLVED and update peak; reject invalid/non-authoritative no mutation (D-07/D-08).",
            "Enforce mandatory over-cap refusal on real wire path with all unsatisfied required/zero optional/no reserve (D-09).",
            "Replace permissive JSON parser with strict RFC-compatible UTF-8 parser (duplicates/nonfinite/surrogates/BOM/leading-zero/trailing-dot/extreme exponent/depth) and exact safe-integer serializer (no double precision loss) (D-11/D-12).",
            "Adopt byte-preserving EOL policy (.gitattributes * -text or equivalent), recompute provenance from clean blobs/archive, verify clean checkout tests (D-14).",
            "Run its own session against explicit pin spf-sar-contract-v2.1 / resolved commit; consume semantic spec/scenarios/trace matrix as data; do not depend on SPF Python runtime; only after its remediation+evidence may SAR_SCHEMA_MATCH be reconsidered by independent audit.",
        ],
        "sar_self_test_handoff": {
            "data_files": [
                "Integration/SAR/spf-sar-contract.v2.1.schema.json",
                "Integration/SAR/spf-sar-operation-result.v2.1.schema.json",
                "Integration/SAR/spf-sar-semantic-spec.v2.1.json",
                "Integration/SAR/v2.1/fixture-manifest.json",
                "Integration/SAR/v2.1/behavioral-scenarios.json",
                "Integration/SAR/v2.1/trace-matrix.json",
            ],
            "scenario_format": "behavioral-scenarios.json holds trusted_context, steps (operation, fixture/patch or raw_fixture, sender, expect) and final_expect; SAR can translate directly to its own test harness and compare data outcomes. Expected snapshots: refusals require whole ledger unchanged (snapshot_unchanged=true).",
            "fixture_validation": "Parsed JSON fixtures validated with real jsonschema Draft202012Validator; raw_text fixtures validated with strict parser; positive controls included.",
        },
    }
    return packet


def main() -> int:
    schema = build_schema()
    result_schema = build_result_schema()
    spec = build_semantic_spec()
    write_json(SCHEMA_PATH, schema)
    write_json(RESULT_SCHEMA_PATH, result_schema)
    fixtures = write_fixtures()
    scenarios = build_scenarios()
    trace = build_trace_matrix()
    write_json(SEMANTIC_PATH, spec)
    write_json(BEHAVIORAL_PATH, scenarios)
    write_json(TRACE_PATH, trace)
    packet = build_migration_packet(fixtures, scenarios, schema, result_schema, spec, trace)
    write_json(MIGRATION_PATH, packet)
    # Emit summary to stdout for builder evidence.
    summary = {
        "schema_path": str(SCHEMA_PATH.relative_to(ROOT)).replace("\\", "/"),
        "schema_sha256": sha256_file(SCHEMA_PATH),
        "result_schema_sha256": sha256_file(RESULT_SCHEMA_PATH),
        "semantic_spec_sha256": sha256_file(SEMANTIC_PATH),
        "manifest_sha256": sha256_file(MANIFEST_PATH),
        "behavioral_scenarios_sha256": sha256_file(BEHAVIORAL_PATH),
        "trace_matrix_sha256": sha256_file(TRACE_PATH),
        "migration_packet_sha256": sha256_file(MIGRATION_PATH),
        "fixture_count": len(fixtures),
        "scenario_count": scenarios["scenario_count"],
        "findings_covered": scenarios["findings_covered"],
    }
    print(json.dumps(summary, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
