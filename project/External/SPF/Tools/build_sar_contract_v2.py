#!/usr/bin/env python3
"""Build the canonical SPF-SAR-CONTRACT-2.0 schema, fixture corpus and migration packet.

SPF-SAR-CONTRACT-1 gate utility. It does not modify SAR or the immutable legacy
SPF-SAR-INTERFACE v1.0 schema/fixture. All fixtures are validated with the real
jsonschema Draft202012Validator after writing (developer convenience; tests and
Evidence/sar-contract-v2.json are authoritative).
"""
from __future__ import annotations

import copy
import hashlib
import json
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SAR_DIR = ROOT / "Integration" / "SAR"
V2_DIR = SAR_DIR / "v2"
POS_DIR = V2_DIR / "fixtures" / "positive"
NEG_DIR = V2_DIR / "fixtures" / "negative"
SCHEMA_PATH = SAR_DIR / "spf-sar-contract.v2.schema.json"
FIXTURE_MANIFEST_PATH = V2_DIR / "fixture-manifest.json"
BEHAVIORAL_PATH = V2_DIR / "behavioral-scenarios.json"
MIGRATION_PATH = SAR_DIR / "spf-sar-migration-packet.json"

CONTRACT_VERSION = "SPF-SAR-2.0"
SCHEMA_VERSION = "2.0"
SAR_PINNED_COMMIT = "bbed321a4012885e7138f7a50497f9ff4a917856"
SPF_SOURCE_COMMIT = "de595b56cc575e41d6549271fbfd3178204b9417"
SPF_PRE_GATE_HEAD = "9d61d195e8a7b412695775e8ee46477ab08d8b63"
SPF_BASELINE_COMMIT = "2169cdc44c89dd0b88c5cf849ee80816cc571c1e"

KINDS = ["CPU_TIME", "GPU_TIME", "MEMORY", "IO", "WORK_UNITS"]
UNITS = ["ms", "us", "s", "bytes", "MB", "GB", "io_ops", "work_units", "chunks", "cells"]
COST_STATUSES = [
    "SYNTHETIC_ESTIMATE",
    "MEASURED_STANDALONE",
    "MEASURED_UE",
    "NOT_MEASURED",
    "NOT_APPLICABLE",
    "UNKNOWN",
]
ENVIRONMENTS = ["STANDALONE", "UE_RUNTIME", "UNKNOWN", "NOT_APPLICABLE"]
LIFECYCLE_STATES = [
    "REQUESTED",
    "RESERVED",
    "PENDING",
    "APPLIED_ACK_AWAITING_RECONCILE",
    "APPLIED_RECONCILED",
    "REFUSED",
    "FAILED",
    "CANCELLED",
    "EXPIRED",
    "UNRESOLVED",
]
DECISION_OUTCOMES = ["ACCEPTED", "REFUSED", "PENDING", "UNRESOLVED"]
ACK_STATUSES = ["APPLIED_ACK_AWAITING_RECONCILE", "FAILED", "REFUSED"]


def sha256_file(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


def write_json(path: Path, obj: object) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(obj, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")


def build_schema() -> dict:
    id_string = {"type": "string", "minLength": 1, "pattern": "^[A-Za-z0-9_.:-]+$"}
    nonempty_string = {"type": "string", "minLength": 1}
    cost_component = {
        "type": "object",
        "additionalProperties": False,
        "required": ["kind", "unit", "status", "value", "confidence", "sample_age_s", "environment"],
        "properties": {
            "kind": {"enum": KINDS},
            "unit": {"enum": UNITS},
            "status": {"enum": COST_STATUSES},
            "value": {"anyOf": [{"type": "number", "minimum": 0}, {"type": "null"}]},
            "confidence": {"anyOf": [{"type": "number", "minimum": 0, "maximum": 1}, {"type": "null"}]},
            "sample_age_s": {"anyOf": [{"type": "number", "minimum": 0}, {"type": "null"}]},
            "environment": {"enum": ENVIRONMENTS},
            "measurement_source": {"type": ["string", "null"]},
        },
        "allOf": [
            {
                "if": {"properties": {"status": {"const": "SYNTHETIC_ESTIMATE"}}},
                "then": {
                    "properties": {
                        "value": {"type": "number", "minimum": 0},
                        "confidence": {"type": "number", "minimum": 0, "maximum": 1},
                        "sample_age_s": {"type": "null"},
                        "environment": {"enum": ["STANDALONE", "UNKNOWN", "NOT_APPLICABLE"]},
                    }
                },
            },
            {
                "if": {"properties": {"status": {"const": "MEASURED_STANDALONE"}}},
                "then": {
                    "properties": {
                        "value": {"type": "number", "minimum": 0},
                        "confidence": {"type": "number", "minimum": 0, "maximum": 1},
                        "sample_age_s": {"type": "number", "minimum": 0},
                        "environment": {"const": "STANDALONE"},
                    }
                },
            },
            {
                "if": {"properties": {"status": {"const": "MEASURED_UE"}}},
                "then": {
                    "properties": {
                        "value": {"type": "number", "minimum": 0},
                        "confidence": {"type": "number", "minimum": 0, "maximum": 1},
                        "sample_age_s": {"type": "number", "minimum": 0},
                        "environment": {"const": "UE_RUNTIME"},
                    }
                },
            },
            {
                "if": {"properties": {"status": {"const": "NOT_MEASURED"}}},
                "then": {
                    "properties": {
                        "value": {"type": "null"},
                        "confidence": {"type": "null"},
                        "sample_age_s": {"type": "null"},
                        "environment": {"enum": ENVIRONMENTS},
                    }
                },
            },
            {
                "if": {"properties": {"status": {"const": "UNKNOWN"}}},
                "then": {
                    "properties": {
                        "value": {"type": "null"},
                        "confidence": {"type": "null"},
                        "sample_age_s": {"type": "null"},
                        "environment": {"const": "UNKNOWN"},
                    }
                },
            },
            {
                "if": {"properties": {"status": {"const": "NOT_APPLICABLE"}}},
                "then": {
                    "properties": {
                        "value": {"type": "null"},
                        "confidence": {"type": "null"},
                        "sample_age_s": {"type": "null"},
                        "environment": {"const": "NOT_APPLICABLE"},
                    }
                },
            },
        ],
    }
    measured_cost_vector = {
        "type": "array",
        "minItems": 1,
        "items": {
            "allOf": [
                {"$ref": "#/$defs/costComponent"},
                {"properties": {"status": {"enum": ["MEASURED_STANDALONE", "MEASURED_UE"]}}},
            ]
        },
    }
    resource_cap = {
        "type": "object",
        "additionalProperties": False,
        "required": ["resource_kind", "unit", "value", "read_only_physical_cap"],
        "properties": {
            "resource_kind": {"enum": KINDS},
            "unit": {"enum": UNITS},
            "value": {"type": "number", "minimum": 0},
            "read_only_physical_cap": {"const": True},
            "note": {"type": "string"},
        },
    }
    soft_target = {
        "type": "object",
        "additionalProperties": False,
        "required": ["resource_kind", "unit", "value", "source", "is_hard_limit"],
        "properties": {
            "resource_kind": {"enum": KINDS},
            "unit": {"enum": UNITS},
            "value": {"type": "number", "minimum": 0},
            "source": {"enum": ["SAR_BUDGET_OFFER", "SPF_POLICY"]},
            "is_hard_limit": {"const": False},
        },
    }
    predicate = {
        "type": "object",
        "additionalProperties": False,
        "required": ["id", "expression", "required"],
        "properties": {
            "id": id_string,
            "expression": nonempty_string,
            "required": {"type": "boolean"},
        },
    }
    locality = {
        "type": "object",
        "additionalProperties": False,
        "required": [
            "scope",
            "world_id",
            "region_id",
            "coordinate_system",
            "coordinate_system_version",
            "representation_ids",
            "count",
        ],
        "properties": {
            "scope": {"enum": ["WORLD", "REGION", "CELL", "BODY", "SINGLE_MATERIAL"]},
            "world_id": id_string,
            "region_id": {"type": ["string", "null"]},
            "coordinate_system": id_string,
            "coordinate_system_version": id_string,
            "representation_ids": {
                "type": "array",
                "minItems": 1,
                "uniqueItems": True,
                "items": id_string,
            },
            "count": {"type": "integer", "minimum": 1},
            "ids": {"type": "array", "uniqueItems": True, "items": id_string},
        },
        "allOf": [
            {
                "if": {"properties": {"scope": {"enum": ["REGION", "CELL", "BODY", "SINGLE_MATERIAL"]}}},
                "then": {
                    "properties": {"region_id": {"type": "string", "minLength": 1}},
                    "required": ["region_id"],
                },
            },
            {
                "if": {"properties": {"scope": {"enum": ["CELL", "BODY", "SINGLE_MATERIAL"]}}},
                "then": {
                    "properties": {"ids": {"minItems": 1}},
                    "required": ["ids"],
                },
            },
        ],
    }
    validity_epoch = {
        "type": "object",
        "additionalProperties": False,
        "required": [
            "epoch",
            "generation",
            "state_revision",
            "material_revision",
            "model_revision",
            "solver_revision",
            "representation_revision",
            "capability_revision",
        ],
        "properties": {
            "epoch": id_string,
            "generation": {"type": "integer", "minimum": 0},
            "state_revision": {"type": "integer", "minimum": 0},
            "material_revision": nonempty_string,
            "model_revision": nonempty_string,
            "solver_revision": nonempty_string,
            "representation_revision": nonempty_string,
            "capability_revision": nonempty_string,
        },
    }
    owner = {
        "type": "object",
        "additionalProperties": False,
        "required": ["owner_id", "owner_role"],
        "properties": {
            "owner_id": id_string,
            "owner_role": {"enum": ["SPF", "SAR", "UE_CHAOS"]},
        },
    }
    authority = {
        "type": "object",
        "additionalProperties": False,
        "required": ["physical_authority", "budget_authority", "authority_grant", "automatic_actuator"],
        "properties": {
            "physical_authority": {"const": "SPF"},
            "budget_authority": {"const": "SAR"},
            "authority_grant": {"const": "NONE_IN_THIS_GATE"},
            "automatic_actuator": {"const": False},
        },
    }
    version_negotiation = {
        "type": "object",
        "additionalProperties": False,
        "required": [
            "supported_versions",
            "minimum_required_version",
            "unsupported_version_behavior",
            "silent_downgrade_allowed",
        ],
        "properties": {
            "supported_versions": {
                "type": "array",
                "minItems": 1,
                "uniqueItems": True,
                "items": id_string,
                "contains": {"const": "2.0"},
            },
            "minimum_required_version": {"const": "2.0"},
            "unsupported_version_behavior": {"const": "REJECT_EXPLICIT"},
            "silent_downgrade_allowed": {"const": False},
        },
    }
    resource_vector = {
        "type": "object",
        "additionalProperties": False,
        "required": [
            "estimated",
            "theoretical",
            "measured",
            "temporary_peak",
            "old_resource_release",
            "new_resource_resident",
        ],
        "properties": {
            "estimated": {"$ref": "#/$defs/costVector"},
            "theoretical": {"$ref": "#/$defs/costVector"},
            "measured": {"$ref": "#/$defs/costVector"},
            "temporary_peak": {"$ref": "#/$defs/costVector"},
            "old_resource_release": {"$ref": "#/$defs/costVector"},
            "new_resource_resident": {"$ref": "#/$defs/costVector"},
        },
    }
    protected_support_policy = {
        "type": "object",
        "additionalProperties": False,
        "required": [
            "mandatory_support_never_rotated",
            "mandatory_support_never_released",
            "optional_aging_policy",
            "mandatory_over_cap_behavior",
            "optional_requires_mandatory_admitted",
        ],
        "properties": {
            "mandatory_support_never_rotated": {"const": True},
            "mandatory_support_never_released": {"const": True},
            "optional_aging_policy": {"const": "OPTIONAL_PRELOAD_ONLY_NEVER_REQUIRED"},
            "mandatory_over_cap_behavior": {
                "const": "REFUSE_EXPLICITLY_REPORT_ALL_REQUIRED_UNSATISFIED"
            },
            "optional_requires_mandatory_admitted": {"const": True},
        },
    }
    lifecycle_policy = {
        "type": "object",
        "additionalProperties": False,
        "required": [
            "ack_is_not_reconciliation",
            "pending_or_ack_credits_resource",
            "reconcile_requires_authoritative_provider",
            "duplicate_ids_idempotent_no_extra_credit",
            "theoretical_cost_not_credited",
            "overcommitted_shrink_forbids_forced_deallocation_and_new_allocations",
            "late_ack_and_cancel_rejected",
        ],
        "properties": {
            "ack_is_not_reconciliation": {"const": True},
            "pending_or_ack_credits_resource": {"const": False},
            "reconcile_requires_authoritative_provider": {"const": True},
            "duplicate_ids_idempotent_no_extra_credit": {"const": True},
            "theoretical_cost_not_credited": {"const": True},
            "overcommitted_shrink_forbids_forced_deallocation_and_new_allocations": {"const": True},
            "late_ack_and_cancel_rejected": {"const": True},
        },
    }
    schema = {
        "$schema": "https://json-schema.org/draft/2020-12/schema",
        "$id": "https://sangius.local/spf/sar-contract.v2.schema.json",
        "title": "SPF <-> SAR canonical wire contract v2.0 (SPF-SAR-2.0)",
        "description": (
            "Canonical versioned contract for SPF physical admissibility / hard caps and SAR budget/adaptation "
            "offers. Contract-only: ACTUATOR_GRANT=NONE, automatic_actuator=false, no runtime integration. "
            "SPlisHSPlasH-style external solver study not involved here. Schema validity does not prove "
            "transactional correctness; behavioral state machine tests are separate."
        ),
        "type": "object",
        "additionalProperties": False,
        "required": [
            "schema_version",
            "contract_version",
            "message_type",
            "message_id",
            "created_at_ms",
            "owner",
            "authority",
            "validity_epoch",
            "locality",
            "version_negotiation",
        ],
        "properties": {
            "schema_version": {"const": SCHEMA_VERSION},
            "contract_version": {"const": CONTRACT_VERSION},
            "message_type": {
                "enum": [
                    "CONTRACT_DECLARATION",
                    "OFFER",
                    "DECISION",
                    "ACK",
                    "RECONCILE",
                    "CANCEL",
                    "EXPIRE",
                    "CAPACITY_SHRINK",
                ]
            },
            "message_id": {"$ref": "#/$defs/idString"},
            "created_at_ms": {"type": "number", "minimum": 0},
            "owner": {"$ref": "#/$defs/owner"},
            "authority": {"$ref": "#/$defs/authority"},
            "validity_epoch": {"$ref": "#/$defs/validityEpoch"},
            "locality": {"$ref": "#/$defs/locality"},
            "version_negotiation": {"$ref": "#/$defs/versionNegotiation"},
            "offer_id": {"$ref": "#/$defs/idString"},
            "transaction_id": {"$ref": "#/$defs/idString"},
            "decision_id": {"$ref": "#/$defs/idString"},
            "ack_id": {"$ref": "#/$defs/idString"},
            "reconcile_id": {"$ref": "#/$defs/idString"},
            "cancel_id": {"$ref": "#/$defs/idString"},
            "expiry_id": {"$ref": "#/$defs/idString"},
            "notice_id": {"$ref": "#/$defs/idString"},
            "allowed_option_id": {"$ref": "#/$defs/idString"},
            "scope": {
                "enum": [
                    "OPTIONAL_PRELOAD",
                    "OPTIONAL_VISUAL",
                    "OPTIONAL_QUALITY",
                    "MANDATORY_SUPPORT",
                    "PHYSICS_REQUEST",
                ]
            },
            "mandatory_support": {"type": "boolean"},
            "physical_predicates": {"type": "array", "minItems": 1, "items": {"$ref": "#/$defs/predicate"}},
            "protected_state": {
                "type": "array",
                "minItems": 1,
                "uniqueItems": True,
                "items": {"$ref": "#/$defs/idString"},
            },
            "protected_support": {
                "type": "array",
                "minItems": 1,
                "uniqueItems": True,
                "items": {"$ref": "#/$defs/idString"},
            },
            "transition_preconditions": {
                "type": "array",
                "minItems": 1,
                "uniqueItems": True,
                "items": nonempty_string,
            },
            "atomic_transition_required": {"type": "boolean"},
            "requires_reserve_before_allocate": {"type": "boolean"},
            "deadline_ms": {"type": "number", "minimum": 0},
            "resource_vector": {"$ref": "#/$defs/resourceVector"},
            "soft_targets": {"type": "array", "minItems": 1, "items": {"$ref": "#/$defs/softTarget"}},
            "hard_resource_caps": {
                "type": "array",
                "minItems": 1,
                "items": {"$ref": "#/$defs/resourceCap"},
            },
            "protected_support_policy": {"$ref": "#/$defs/protectedSupportPolicy"},
            "lifecycle_policy": {"$ref": "#/$defs/lifecyclePolicy"},
            "lifecycle_state": {"enum": LIFECYCLE_STATES},
            "decision_outcome": {"enum": DECISION_OUTCOMES},
            "reason": nonempty_string,
            "message": nonempty_string,
            "physical_caps_modified": {"type": "boolean"},
            "protected_support_released": {"type": "boolean"},
            "automatic_actuator": {"type": "boolean"},
            "unsatisfied_required": {"type": "array", "items": nonempty_string},
            "reserved_peak": {"$ref": "#/$defs/costVector"},
            "ack_status": {"enum": ACK_STATUSES},
            "credits_resource": {"type": "boolean"},
            "acknowledged_generation": {"type": "integer", "minimum": 0},
            "acknowledged_state_revision": {"type": "integer", "minimum": 0},
            "authoritative_provider": {"enum": ["SPF", "UE_CHAOS"]},
            "measured_release": {"$ref": "#/$defs/measuredCostVector"},
            "measured_new": {"$ref": "#/$defs/measuredCostVector"},
            "measured_savings": {"$ref": "#/$defs/measuredCostVector"},
            "theoretical_cost": {"$ref": "#/$defs/costVector"},
            "double_credit_allowed": {"type": "boolean"},
            "requested_by_owner_id": {"$ref": "#/$defs/idString"},
            "cancel_reason": nonempty_string,
            "mandatory_support_cancellable": {"type": "boolean"},
            "releases_reservation": {"type": "boolean"},
            "expired_at_ms": {"type": "number", "minimum": 0},
            "new_cap": {"$ref": "#/$defs/costVector"},
            "current_committed": {"$ref": "#/$defs/costVector"},
            "forced_deallocation_allowed": {"type": "boolean"},
            "new_allocations_allowed_when_overcommitted": {"type": "boolean"},
            "overcommitted_behavior": {"type": "string", "minLength": 1},
        },
        "$defs": {
            "idString": id_string,
            "costComponent": cost_component,
            "costVector": {"type": "array", "minItems": 1, "items": {"$ref": "#/$defs/costComponent"}},
            "measuredCostVector": measured_cost_vector,
            "resourceCap": resource_cap,
            "softTarget": soft_target,
            "predicate": predicate,
            "locality": locality,
            "validityEpoch": validity_epoch,
            "owner": owner,
            "authority": authority,
            "versionNegotiation": version_negotiation,
            "resourceVector": resource_vector,
            "protectedSupportPolicy": protected_support_policy,
            "lifecyclePolicy": lifecycle_policy,
        },
        "allOf": [
            {
                "if": {"properties": {"message_type": {"const": "CONTRACT_DECLARATION"}}, "required": ["message_type"]},
                "then": {
                    "required": [
                        "hard_resource_caps",
                        "soft_targets",
                        "protected_support_policy",
                        "lifecycle_policy",
                    ]
                },
            },
            {
                "if": {"properties": {"message_type": {"const": "OFFER"}}, "required": ["message_type"]},
                "then": {
                    "required": [
                        "offer_id",
                        "transaction_id",
                        "allowed_option_id",
                        "scope",
                        "mandatory_support",
                        "physical_predicates",
                        "protected_state",
                        "protected_support",
                        "transition_preconditions",
                        "atomic_transition_required",
                        "requires_reserve_before_allocate",
                        "deadline_ms",
                        "resource_vector",
                        "lifecycle_state",
                    ],
                    "properties": {
                        "atomic_transition_required": {"const": True},
                        "requires_reserve_before_allocate": {"const": True},
                        "lifecycle_state": {"const": "REQUESTED"},
                    },
                },
            },
            {
                "if": {"properties": {"message_type": {"const": "DECISION"}}, "required": ["message_type"]},
                "then": {
                    "required": [
                        "decision_id",
                        "offer_id",
                        "transaction_id",
                        "decision_outcome",
                        "lifecycle_state",
                        "reason",
                        "physical_caps_modified",
                        "protected_support_released",
                        "automatic_actuator",
                        "unsatisfied_required",
                        "reserved_peak",
                    ],
                    "properties": {
                        "physical_caps_modified": {"const": False},
                        "protected_support_released": {"const": False},
                        "automatic_actuator": {"const": False},
                    },
                },
            },
            {
                "if": {"properties": {"message_type": {"const": "ACK"}}, "required": ["message_type"]},
                "then": {
                    "required": [
                        "ack_id",
                        "offer_id",
                        "transaction_id",
                        "ack_status",
                        "credits_resource",
                        "acknowledged_generation",
                        "acknowledged_state_revision",
                        "message",
                        "lifecycle_state",
                    ],
                    "properties": {"credits_resource": {"const": False}},
                    "allOf": [
                        {
                            "if": {"properties": {"ack_status": {"const": "APPLIED_ACK_AWAITING_RECONCILE"}}},
                            "then": {"properties": {"lifecycle_state": {"const": "APPLIED_ACK_AWAITING_RECONCILE"}}},
                        },
                        {
                            "if": {"properties": {"ack_status": {"const": "FAILED"}}},
                            "then": {"properties": {"lifecycle_state": {"const": "FAILED"}}},
                        },
                        {
                            "if": {"properties": {"ack_status": {"const": "REFUSED"}}},
                            "then": {"properties": {"lifecycle_state": {"const": "REFUSED"}}},
                        },
                    ],
                },
            },
            {
                "if": {"properties": {"message_type": {"const": "RECONCILE"}}, "required": ["message_type"]},
                "then": {
                    "required": [
                        "reconcile_id",
                        "offer_id",
                        "transaction_id",
                        "authoritative_provider",
                        "measured_release",
                        "measured_new",
                        "measured_savings",
                        "theoretical_cost",
                        "credits_resource",
                        "double_credit_allowed",
                        "lifecycle_state",
                    ],
                    "properties": {
                        "credits_resource": {"const": True},
                        "double_credit_allowed": {"const": False},
                        "lifecycle_state": {"const": "APPLIED_RECONCILED"},
                    },
                },
            },
            {
                "if": {"properties": {"message_type": {"const": "CANCEL"}}, "required": ["message_type"]},
                "then": {
                    "required": [
                        "cancel_id",
                        "offer_id",
                        "transaction_id",
                        "requested_by_owner_id",
                        "cancel_reason",
                        "mandatory_support_cancellable",
                        "releases_reservation",
                    ],
                    "properties": {"mandatory_support_cancellable": {"const": False}},
                },
            },
            {
                "if": {"properties": {"message_type": {"const": "EXPIRE"}}, "required": ["message_type"]},
                "then": {
                    "required": [
                        "expiry_id",
                        "offer_id",
                        "transaction_id",
                        "expired_at_ms",
                        "releases_reservation",
                        "reason",
                        "lifecycle_state",
                    ],
                    "properties": {
                        "releases_reservation": {"const": True},
                        "lifecycle_state": {"const": "EXPIRED"},
                    },
                },
            },
            {
                "if": {"properties": {"message_type": {"const": "CAPACITY_SHRINK"}}, "required": ["message_type"]},
                "then": {
                    "required": [
                        "notice_id",
                        "new_cap",
                        "current_committed",
                        "forced_deallocation_allowed",
                        "new_allocations_allowed_when_overcommitted",
                        "overcommitted_behavior",
                    ],
                    "properties": {
                        "forced_deallocation_allowed": {"const": False},
                        "new_allocations_allowed_when_overcommitted": {"const": False},
                        "overcommitted_behavior": {
                            "const": "UNRESOLVED_EXPLICIT_NO_FORCED_DEALLOCATION_SAFE_RELEASES_ONLY"
                        },
                    },
                },
            },
        ],
    }
    return schema


def comp(kind: str, unit: str, status: str, value=None, confidence=None, sample_age_s=None, environment=None, measurement_source=None) -> dict:
    return {
        "kind": kind,
        "unit": unit,
        "status": status,
        "value": value,
        "confidence": confidence,
        "sample_age_s": sample_age_s,
        "environment": environment,
        "measurement_source": measurement_source,
    }


def estimate(kind: str, unit: str, value: float, conf: float = 0.6, env: str = "STANDALONE") -> dict:
    return comp(kind, unit, "SYNTHETIC_ESTIMATE", value, conf, None, env, "synthetic_model")


def measured(kind: str, unit: str, value: float, env: str = "STANDALONE", status: str = "MEASURED_STANDALONE", age: float = 0.1) -> dict:
    return comp(kind, unit, status, value, 0.95, age, env, "authoritative_provider_sample")


def not_measured(kind: str, unit: str, env: str = "UE_RUNTIME") -> dict:
    return comp(kind, unit, "NOT_MEASURED", None, None, None, env, None)


def unknown_cost(kind: str, unit: str) -> dict:
    return comp(kind, unit, "UNKNOWN", None, None, None, "UNKNOWN", None)


def not_applicable(kind: str, unit: str) -> dict:
    return comp(kind, unit, "NOT_APPLICABLE", None, None, None, "NOT_APPLICABLE", None)


def base_envelope(message_type: str, message_id: str, owner_role: str = "SPF", owner_id: str = "spf_owner", created_at_ms: float = 100.0) -> dict:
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
            "epoch": "epoch-2026-12-16-v2",
            "generation": 3,
            "state_revision": 7,
            "material_revision": "de595b56cc575e41d6549271fbfd3178204b9417:3400",
            "model_revision": "spf-model-0.1.0",
            "solver_revision": "spf-core-0.1.0",
            "representation_revision": "physical-residency-1",
            "capability_revision": "core-capabilities-1.0",
        },
        "locality": {
            "scope": "REGION",
            "world_id": "sangius_terra",
            "region_id": "region_test",
            "coordinate_system": "SPF_WORLD",
            "coordinate_system_version": "v1",
            "representation_ids": ["physical_support", "thermal", "visual"],
            "count": 1,
            "ids": ["cell_0001"],
        },
        "version_negotiation": {
            "supported_versions": ["2.0"],
            "minimum_required_version": "2.0",
            "unsupported_version_behavior": "REJECT_EXPLICIT",
            "silent_downgrade_allowed": False,
        },
    }


def default_resource_vector() -> dict:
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


def make_offer(offer_id: str = "offer_A", transaction_id: str = "txn_A", message_id: str = "msg_offer_A") -> dict:
    m = base_envelope("OFFER", message_id, "SPF", "spf_owner", 100.0)
    m.update({
        "offer_id": offer_id,
        "transaction_id": transaction_id,
        "allowed_option_id": "optional.preload.next_cell",
        "scope": "OPTIONAL_PRELOAD",
        "mandatory_support": False,
        "physical_predicates": [
            {"id": "mandatory_support_admitted", "expression": "mandatory_support.admission_status == ADMITTED", "required": True},
            {"id": "finite_inputs", "expression": "finite(peak_memory_MB) && peak_memory_MB >= 0", "required": True},
        ],
        "protected_state": ["matter:Water", "state_revision:7"],
        "protected_support": ["required_physical_support", "collider_identity"],
        "transition_preconditions": [
            "mandatory support admitted first",
            "reserve temporary peak before allocation",
            "atomic transition; no partial publication",
        ],
        "atomic_transition_required": True,
        "requires_reserve_before_allocate": True,
        "deadline_ms": 5100.0,
        "resource_vector": default_resource_vector(),
        "soft_targets": [
            {
                "resource_kind": "CPU_TIME",
                "unit": "ms",
                "value": 33.3,
                "source": "SAR_BUDGET_OFFER",
                "is_hard_limit": False,
            }
        ],
        "lifecycle_state": "REQUESTED",
    })
    return m


def make_declaration() -> dict:
    m = base_envelope("CONTRACT_DECLARATION", "msg_decl_1", "SPF", "spf_contract_authority", 50.0)
    m["locality"] = {
        "scope": "WORLD",
        "world_id": "sangius_terra",
        "region_id": None,
        "coordinate_system": "SPF_WORLD",
        "coordinate_system_version": "v1",
        "representation_ids": ["physical_support", "thermal", "visual"],
        "count": 1,
    }
    m.update({
        "hard_resource_caps": [
            {
                "resource_kind": "MEMORY",
                "unit": "MB",
                "value": 6144.0,
                "read_only_physical_cap": True,
                "note": "Project fixture/budget input, not a universal SPF law.",
            },
            {
                "resource_kind": "WORK_UNITS",
                "unit": "chunks",
                "value": 40.0,
                "read_only_physical_cap": True,
                "note": "Project fixture required support cap; optional-only aging.",
            },
        ],
        "soft_targets": [
            {"resource_kind": "CPU_TIME", "unit": "ms", "value": 33.3, "source": "SAR_BUDGET_OFFER", "is_hard_limit": False},
            {"resource_kind": "MEMORY", "unit": "MB", "value": 6144.0, "source": "SPF_POLICY", "is_hard_limit": False},
        ],
        "protected_support_policy": {
            "mandatory_support_never_rotated": True,
            "mandatory_support_never_released": True,
            "optional_aging_policy": "OPTIONAL_PRELOAD_ONLY_NEVER_REQUIRED",
            "mandatory_over_cap_behavior": "REFUSE_EXPLICITLY_REPORT_ALL_REQUIRED_UNSATISFIED",
            "optional_requires_mandatory_admitted": True,
        },
        "lifecycle_policy": {
            "ack_is_not_reconciliation": True,
            "pending_or_ack_credits_resource": False,
            "reconcile_requires_authoritative_provider": True,
            "duplicate_ids_idempotent_no_extra_credit": True,
            "theoretical_cost_not_credited": True,
            "overcommitted_shrink_forbids_forced_deallocation_and_new_allocations": True,
            "late_ack_and_cancel_rejected": True,
        },
    })
    return m


def make_mandatory_offer() -> dict:
    m = make_offer("offer_M", "txn_M", "msg_offer_M")
    m.update({
        "allowed_option_id": "mandatory.required_support_preserve",
        "scope": "MANDATORY_SUPPORT",
        "mandatory_support": True,
        "protected_state": ["required_physical_support", "collider_identity", "matter_revision"],
        "protected_support": ["required_physical_support", "collider_identity"],
        "transition_preconditions": [
            "mandatory support never rotated or released",
            "old support retained on conflict",
        ],
    })
    m["resource_vector"]["temporary_peak"] = [estimate("MEMORY", "MB", 0.0, 0.5)]
    m["resource_vector"]["estimated"] = [
        estimate("CPU_TIME", "ms", 0.5, 0.6),
        estimate("MEMORY", "MB", 0.0, 0.7),
    ]
    return m


def make_offer_unknown_cost() -> dict:
    m = make_offer("offer_U", "txn_U", "msg_offer_U")
    m.update({
        "allowed_option_id": "optional.visual.decorative",
        "scope": "OPTIONAL_VISUAL",
    })
    m["resource_vector"] = {
        "estimated": [
            estimate("CPU_TIME", "ms", 1.0, 0.6),
            unknown_cost("GPU_TIME", "ms"),
            not_measured("MEMORY", "MB", "UE_RUNTIME"),
            not_applicable("WORK_UNITS", "work_units"),
        ],
        "theoretical": [estimate("MEMORY", "MB", 0.2, 0.4)],
        "measured": [not_measured("MEMORY", "MB", "UE_RUNTIME")],
        "temporary_peak": [estimate("MEMORY", "MB", 100.0, 0.7)],
        "old_resource_release": [not_measured("MEMORY", "MB", "UE_RUNTIME")],
        "new_resource_resident": [estimate("MEMORY", "MB", 100.0, 0.7)],
    }
    m.pop("soft_targets", None)
    return m


def make_decision() -> dict:
    m = base_envelope("DECISION", "msg_decision_A", "SPF", "spf_authority", 120.0)
    m.update({
        "decision_id": "dec_A",
        "offer_id": "offer_A",
        "transaction_id": "txn_A",
        "decision_outcome": "ACCEPTED",
        "lifecycle_state": "RESERVED",
        "reason": "reserved_peak_transitional",
        "physical_caps_modified": False,
        "protected_support_released": False,
        "automatic_actuator": False,
        "unsatisfied_required": [],
        "reserved_peak": [estimate("MEMORY", "MB", 800.0, 0.7)],
    })
    return m


def make_ack() -> dict:
    m = base_envelope("ACK", "msg_ack_A", "SPF", "spf_applier", 140.0)
    m.update({
        "ack_id": "ack_A1",
        "offer_id": "offer_A",
        "transaction_id": "txn_A",
        "ack_status": "APPLIED_ACK_AWAITING_RECONCILE",
        "lifecycle_state": "APPLIED_ACK_AWAITING_RECONCILE",
        "credits_resource": False,
        "acknowledged_generation": 3,
        "acknowledged_state_revision": 7,
        "message": "ACK accepted pending reconciliation; no resource credit yet",
    })
    return m


def make_reconcile() -> dict:
    m = base_envelope("RECONCILE", "msg_reconcile_A", "SPF", "spf_authority", 160.0)
    m.update({
        "reconcile_id": "rec_A1",
        "offer_id": "offer_A",
        "transaction_id": "txn_A",
        "authoritative_provider": "SPF",
        "measured_release": [measured("MEMORY", "MB", 1000.0)],
        "measured_new": [measured("MEMORY", "MB", 800.0)],
        "measured_savings": [measured("MEMORY", "MB", 200.0)],
        "theoretical_cost": [estimate("MEMORY", "MB", 250.0, 0.4)],
        "credits_resource": True,
        "double_credit_allowed": False,
        "lifecycle_state": "APPLIED_RECONCILED",
    })
    return m


def make_cancel() -> dict:
    m = base_envelope("CANCEL", "msg_cancel_A", "SPF", "spf_owner", 180.0)
    m.update({
        "cancel_id": "cancel_A1",
        "offer_id": "offer_A",
        "transaction_id": "txn_A",
        "requested_by_owner_id": "spf_owner",
        "cancel_reason": "optional_cancel_by_owner",
        "mandatory_support_cancellable": False,
        "releases_reservation": True,
    })
    return m


def make_expire() -> dict:
    m = base_envelope("EXPIRE", "msg_expire_A", "SPF", "spf_authority", 5200.0)
    m.update({
        "expiry_id": "expire_A1",
        "offer_id": "offer_A",
        "transaction_id": "txn_A",
        "expired_at_ms": 5100.0,
        "releases_reservation": True,
        "reason": "deadline_elapsed",
        "lifecycle_state": "EXPIRED",
    })
    return m


def make_shrink() -> dict:
    m = base_envelope("CAPACITY_SHRINK", "msg_shrink_1", "SAR", "sar_budget_authority", 200.0)
    m.update({
        "notice_id": "shrink_1",
        "new_cap": [estimate("MEMORY", "MB", 5600.0, 0.9)],
        "current_committed": [measured("MEMORY", "MB", 5800.0)],
        "forced_deallocation_allowed": False,
        "new_allocations_allowed_when_overcommitted": False,
        "overcommitted_behavior": "UNRESOLVED_EXPLICIT_NO_FORCED_DEALLOCATION_SAFE_RELEASES_ONLY",
    })
    return m


def write_fixtures() -> list[dict]:
    positive = {
        "contract_declaration.json": ("Contract declaration v2.0: negotiation, hard caps, soft targets, protected support and lifecycle policies.", make_declaration()),
        "offer_optional_preload.json": ("Valid optional preload offer with locality, costs (estimate/theoretical/not-measured), temporary peak, protected support and soft target.", make_offer()),
        "offer_mandatory_support.json": ("Valid mandatory support offer: protected required support, zero transitional peak.", make_mandatory_offer()),
        "offer_unknown_cost.json": ("Valid offer with explicit UNKNOWN/NOT_MEASURED/NOT_APPLICABLE cost components; values null, not zero.", make_offer_unknown_cost()),
        "decision_accepted_reserved.json": ("Valid SPF decision accepting reservation; physical caps and protected support not modified/released; no automatic actuator.", make_decision()),
        "ack_applied_pending_reconcile.json": ("Valid ACK applied pending reconciliation; credits_resource=false (ACK is not reconciliation).", make_ack()),
        "reconcile_measured_once.json": ("Valid authoritative SPF reconciliation with measured release/new/savings and separate theoretical cost; double credit forbidden.", make_reconcile()),
        "cancel_optional.json": ("Valid optional cancellation request releasing reservation; mandatory support never cancellable.", make_cancel()),
        "expire_optional.json": ("Valid optional expiry releasing reservation.", make_expire()),
        "capacity_shrink_overcommitted.json": ("Valid unexpected capacity shrink notice: explicit overcommitted behavior, no forced deallocation/new allocations.", make_shrink()),
    }
    fixtures = []
    # positive
    for name, (purpose, doc) in positive.items():
        rel = f"Integration/SAR/v2/fixtures/positive/{name}"
        write_json(ROOT / rel, doc)
        fixtures.append({"path": rel, "expected_valid": True, "purpose": purpose})

    neg_specs: list[tuple[str, str, dict, str, str]] = []
    # name, purpose, mutated doc, expected_error_path_fragment, expected_keyword
    def add_neg(name: str, purpose: str, doc: dict, path_fragment: str, keyword: str = "") -> None:
        neg_specs.append((name, purpose, doc, path_fragment, keyword))

    base_offer = make_offer()
    d = copy.deepcopy(base_offer)
    del d["resource_vector"]["estimated"][0]["unit"]
    add_neg("offer_missing_units.json", "Missing unit in resource vector cost component must fail schema.", d, "resource_vector/estimated/0", "required")

    d = copy.deepcopy(base_offer)
    d["resource_vector"]["estimated"][1] = comp("GPU_TIME", "ms", "UNKNOWN", 0.0, None, None, "UNKNOWN", None)
    add_neg("offer_unknown_cost_with_number.json", "UNKNOWN cost with numeric value must fail (absence of measurement is null, not 0).", d, "value", "")

    d = copy.deepcopy(base_offer)
    d["resource_vector"]["measured"][0]["status"] = "NOT_MEASURED_UE"
    add_neg("offer_wrong_cost_status_enum.json", "Legacy NOT_MEASURED_UE is outside v2 cost status enum (maps to NOT_MEASURED + environment UE_RUNTIME).", d, "status", "enum")

    d = copy.deepcopy(base_offer)
    d["contract_version"] = "SPF-SAR-INTERFACE-1.0"
    add_neg("offer_unsupported_version.json", "Unsupported contract version must be rejected explicitly.", d, "contract_version", "const")

    d = copy.deepcopy(base_offer)
    d["locality"]["region_id"] = None
    add_neg("offer_locality_mismatch.json", "REGION locality without region_id violates locality structure.", d, "region_id", "")

    d = copy.deepcopy(base_offer)
    del d["validity_epoch"]["solver_revision"]
    add_neg("offer_missing_solver_revision.json", "Validity epoch must carry model/solver/representation/capability revisions.", d, "validity_epoch", "required")

    d = copy.deepcopy(base_offer)
    d["protected_support"] = []
    add_neg("offer_missing_protected_support.json", "Protected support declaration is required and non-empty.", d, "protected_support", "minItems")

    d = copy.deepcopy(base_offer)
    d["soft_targets"] = [{"resource_kind": "CPU_TIME", "unit": "ms", "value": 33.3, "source": "SAR_BUDGET_OFFER", "is_hard_limit": True}]
    add_neg("offer_soft_target_as_hard_limit.json", "Soft target cannot be marked as hard limit.", d, "is_hard_limit", "const")

    d = copy.deepcopy(base_offer)
    d["resource_vector"]["estimated"][0]["value"] = -1.0
    add_neg("offer_negative_cost_value.json", "Negative cost value must fail.", d, "value", "")

    d = make_decision()
    d["protected_support_released"] = True
    add_neg("decision_releases_protected_support.json", "Decision cannot release protected support.", d, "protected_support_released", "const")

    d = make_decision()
    d["automatic_actuator"] = True
    add_neg("decision_automatic_actuator_true.json", "Decision cannot grant automatic actuator.", d, "automatic_actuator", "const")

    d = make_ack()
    d["credits_resource"] = True
    add_neg("ack_credits_resource.json", "ACK cannot credit resource; reconciliation is separate.", d, "credits_resource", "const")

    d = make_reconcile()
    d["double_credit_allowed"] = True
    add_neg("reconcile_double_credit_allowed.json", "Reconcile cannot allow double credit.", d, "double_credit_allowed", "const")

    d = make_reconcile()
    d["measured_release"][0] = not_measured("MEMORY", "MB", "UE_RUNTIME")
    add_neg("reconcile_unmeasured_release.json", "Reconcile measured release must be measured, not NOT_MEASURED.", d, "measured_release", "")

    d = make_shrink()
    d["forced_deallocation_allowed"] = True
    add_neg("capacity_shrink_forced_deallocation.json", "Unexpected shrink cannot allow forced deallocation.", d, "forced_deallocation_allowed", "const")

    d = make_shrink()
    d["new_allocations_allowed_when_overcommitted"] = True
    add_neg("capacity_shrink_new_allocations_allowed.json", "Overcommitted state forbids new allocations.", d, "new_allocations_allowed_when_overcommitted", "const")

    for name, purpose, doc, path_frag, keyword in neg_specs:
        rel = f"Integration/SAR/v2/fixtures/negative/{name}"
        write_json(ROOT / rel, doc)
        fixtures.append({
            "path": rel,
            "expected_valid": False,
            "purpose": purpose,
            "expected_error_path_contains": path_frag,
            "expected_keyword_contains": keyword,
        })
    write_json(
        FIXTURE_MANIFEST_PATH,
        {
            "schema_version": "1.0",
            "contract_version": CONTRACT_VERSION,
            "note": "All fixtures must be validated by real jsonschema Draft202012Validator. Negative fixtures are expected to fail schema validation; behavioral state-machine tests are separate in behavioral-scenarios.json.",
            "fixture_count": len(fixtures),
            "fixtures": fixtures,
        },
    )
    return fixtures


BEHAVIORAL_SCENARIOS = [
    {
        "id": "valid_offer_lifecycle_and_measured_credit",
        "title": "Valid offer -> reserve -> pending -> ACK pending reconcile -> measured reconcile credited once",
        "required_checks": [
            "offer_registered_requested",
            "reserve_ok",
            "mark_pending_ok",
            "pending_acks_no_resource_credit",
            "reconcile_credits_measured_only",
            "theoretical_cost_not_credited",
            "peak_within_budget",
            "no_physical_caps_or_protected_support_mutation",
            "no_automatic_actuator",
        ],
    },
    {
        "id": "duplicate_ids_idempotent_no_double_credit",
        "title": "Duplicate offer, duplicate ACK and duplicate reconcile are refused/ignored without extra credit",
        "required_checks": [
            "duplicate_offer_refused",
            "duplicate_ack_ignored_no_credit",
            "duplicate_reconcile_no_double_credit",
        ],
    },
    {
        "id": "stale_epoch_and_missing_revision_refused",
        "title": "Missing/stale validity epoch revision or generation is refused explicitly",
        "required_checks": ["stale_state_revision_offer_refused", "missing_epoch_offer_refused", "refusal_has_no_side_effect"],
    },
    {
        "id": "unsupported_version_rejected",
        "title": "Unsupported contract version is explicitly rejected; no silent downgrade",
        "required_checks": ["v1_version_rejected", "unknown_version_rejected", "no_silent_downgrade"],
    },
    {
        "id": "locality_mismatch_rejected",
        "title": "Locality world/region/coordinate/representation mismatch is refused",
        "required_checks": ["wrong_region_refused", "wrong_coordinate_system_version_refused", "wrong_representation_refused"],
    },
    {
        "id": "protected_support_release_denied",
        "title": "Protected/mandatory support release is explicitly denied and never silently released",
        "required_checks": ["protected_support_release_denied", "mandatory_support_not_cancelled", "policy_preserved"],
    },
    {
        "id": "mandatory_over_cap_explicit_refusal",
        "title": "Mandatory required support over hard cap is explicitly refused with all required unsatisfied and zero optional",
        "required_checks": ["overcap_admission_refused", "all_required_unsatisfied", "zero_optional_admitted", "no_silent_release_or_caps_change"],
    },
    {
        "id": "optional_aging_mandatory_first",
        "title": "Mandatory support always first and never rotated; optional aging applies only to feasible optional jobs",
        "required_checks": ["mandatory_first", "optional_aged_oldest_first", "mandatory_not_rotated"],
    },
    {
        "id": "peak_overflow_and_mandatory_conflict",
        "title": "Peak transitional reservation overflow refuses optional and explicitly marks mandatory conflict while retaining old support",
        "required_checks": ["optional_peak_overflow_refused", "mandatory_conflict_unresolved", "old_support_retained", "peak_within_budget"],
    },
    {
        "id": "owner_conflict_cancel_and_release",
        "title": "Cancel by wrong owner refused; correct owner cancel releases reservation; mandatory cancel refused",
        "required_checks": ["owner_conflict_cancel_refused", "correct_owner_cancel_released", "mandatory_cancel_refused"],
    },
    {
        "id": "late_ack_after_cancel_and_expiry_rejected",
        "title": "Late ACK after cancel/expiry is rejected with no credit; expiry releases reservation",
        "required_checks": ["expiry_released_reservation", "late_ack_after_cancel_rejected", "late_ack_after_expire_rejected", "no_credit_on_late_ack"],
    },
    {
        "id": "failed_transition_no_credit",
        "title": "Failed ACK transition releases reservation and gives no resource credit",
        "required_checks": ["failed_transition_refused", "reservation_released", "no_resource_credit"],
    },
    {
        "id": "capacity_shrink_overcommitted_no_new_allocations",
        "title": "Unexpected shrink below committed usage sets explicit overcommitted, forbids forced deallocation and new allocations",
        "required_checks": ["shrink_unresolved_explicit", "overcommitted_flag", "no_forced_deallocation", "new_allocations_refused_while_overcommitted"],
    },
    {
        "id": "stale_ack_and_reconcile_state_guards",
        "title": "Stale generation/revision ACK rejected; reconcile requires ACK-applied pending-reconcile state",
        "required_checks": ["stale_ack_rejected", "reconcile_before_ack_refused", "reconcile_requires_ack_applied"],
    },
]


def write_behavioral_scenarios() -> None:
    write_json(
        BEHAVIORAL_PATH,
        {
            "schema_version": "1.0",
            "contract_version": CONTRACT_VERSION,
            "note": "Schema validation does not prove transactional correctness. These scenarios are executed by the independent Python state machine in Core/python/spf/sar_contract.py; results are recorded in Evidence/sar-contract-v2.json.",
            "scenario_count": len(BEHAVIORAL_SCENARIOS),
            "scenarios": BEHAVIORAL_SCENARIOS,
        },
    )


SAR_PINNED_FILES = [
    "Core/include/sar/SpfContract.h",
    "Core/src/SpfContract.cpp",
    "Core/src/SpfScenario.cpp",
    "Data/Knowledge/spf-sar-compatibility.json",
    "SPF-UE-INTERFACE.md",
    "Tests/test_spf_sar_compatibility.py",
    "SAR-STATUS.md",
    "SAR-NEXT.md",
    "ADAPTIVE-CONTROLLER-CONTRACT.md",
    "RESOURCE-BUDGET-CONTRACT.md",
]


def git_show_sha256(repo: Path, commit: str, rel: str) -> str:
    proc = subprocess.run(
        ["git", "-C", str(repo), "show", f"{commit}:{rel}"],
        capture_output=True,
        check=True,
    )
    return hashlib.sha256(proc.stdout).hexdigest()


def write_migration_packet(fixtures: list[dict]) -> None:
    sar_repo = Path("C:/Users/Hasee/Desktop/projekt/SangiusAdaptiveRuntime")
    sar_hashes = {rel: git_show_sha256(sar_repo, SAR_PINNED_COMMIT, rel) for rel in SAR_PINNED_FILES}
    old_schema = SAR_DIR / "spf-sar-interface.schema.json"
    old_fixture = SAR_DIR / "spf-sar-interface.fixture.json"
    packet = {
        "schema_version": "1.0",
        "packet_id": "SPF-SAR-MIGRATION-2.0",
        "generated_gate": "SPF-SAR-CONTRACT-1",
        "contract_version": CONTRACT_VERSION,
        "schema_version_target": SCHEMA_VERSION,
        "supersedes": "SPF-SAR-INTERFACE v1.0",
        "status": "PARTIAL",
        "sar_schema_match": False,
        "runtime_integration": False,
        "actuator_grant": "NONE_IN_THIS_GATE",
        "automatic_actuator": False,
        "source_commit": SPF_SOURCE_COMMIT,
        "spf_baseline_commit": SPF_BASELINE_COMMIT,
        "spf_pre_gate_head": SPF_PRE_GATE_HEAD,
        "contract_version_published_at_sar_head": None,
        "sar_observed": {
            "repository": "C:/Users/Hasee/Desktop/projekt/SangiusAdaptiveRuntime",
            "pinned_commit": SAR_PINNED_COMMIT,
            "read_only": True,
            "sar_modified": False,
            "mock_contract_version": "SAR-SPF-CONTRACT-MOCK-1.0",
            "mock_status": "MOCK_VERIFIED_NOT_RUNTIME_INTEGRATION",
            "compatibility_verdict": "PARTIAL_SEMANTIC_MISMATCH_CONTRACT_ONLY_NOT_RUNTIME_INTEGRATION",
            "file_sha256_at_pinned_commit": sar_hashes,
            "hash_algorithm": "sha256",
            "note": "SAR was read READ-ONLY; SAR must run its own session to validate/migrate its adapter and claim SAR_SCHEMA_MATCH. No runtime bridge or actuator claimed.",
        },
        "spf_artifacts": {
            "legacy_v1_schema": {
                "path": "Integration/SAR/spf-sar-interface.schema.json",
                "sha256": sha256_file(old_schema),
                "immutable_legacy": True,
            },
            "legacy_v1_fixture": {
                "path": "Integration/SAR/spf-sar-interface.fixture.json",
                "sha256": sha256_file(old_fixture),
                "immutable_legacy": True,
                "known_defect": "2 cost.status values NOT_MEASURED_UE are outside legacy schema enum; corrected only in v2 language via semantic mapping to NOT_MEASURED + environment=UE_RUNTIME + value=null; v1.0 files left untouched.",
            },
            "v2_schema": {
                "path": "Integration/SAR/spf-sar-contract.v2.schema.json",
                "sha256": sha256_file(SCHEMA_PATH),
                "contract_version": CONTRACT_VERSION,
                "json_schema_draft": "2020-12",
            },
            "v2_fixture_manifest": {
                "path": "Integration/SAR/v2/fixture-manifest.json",
                "sha256": sha256_file(FIXTURE_MANIFEST_PATH),
                "fixture_count": len(fixtures),
                "positive_count": sum(1 for f in fixtures if f["expected_valid"]),
                "negative_count": sum(1 for f in fixtures if not f["expected_valid"]),
            },
            "v2_behavioral_scenarios": {
                "path": "Integration/SAR/v2/behavioral-scenarios.json",
                "sha256": sha256_file(BEHAVIORAL_PATH),
                "scenario_count": len(BEHAVIORAL_SCENARIOS),
            },
            "interface_doc": "SPF-SAR-INTERFACE.md",
            "requirements_contract": "Integration/SAR/requirements-contract.txt",
            "evidence": "Evidence/sar-contract-v2.json",
        },
        "field_mapping": [
            {
                "concept": "authority",
                "spf_v1": "authority {spf_owns, sar_owns, ue_chaos_owns, actuator_grant=NONE_IN_THIS_GATE}",
                "spf_v2": "authority {physical_authority=SPF, budget_authority=SAR, authority_grant=NONE_IN_THIS_GATE, automatic_actuator=false} on every message",
                "sar_mock": "provider_id/owner_id/mandatory_support plus scenario actuator_grant=NONE_IN_THIS_GATE, automatic_actuator=false; no serialized authority block",
                "migration": "SAR adapter must serialize authority block; preserve provider_id/owner mapping; no actuator",
            },
            {
                "concept": "contract_version_negotiation",
                "spf_v1": "schema_version const '1.0'; no explicit negotiation/reject fields",
                "spf_v2": "schema_version const '2.0', contract_version const 'SPF-SAR-2.0', version_negotiation {supported_versions contains '2.0', minimum_required_version='2.0', unsupported_version_behavior='REJECT_EXPLICIT', silent_downgrade_allowed=false}",
                "sar_mock": "kSpfContractVersion='SAR-SPF-CONTRACT-MOCK-1.0'; SubmitsOffer only checks provider_version nonempty",
                "migration": "SAR adapter must send contract_version='SPF-SAR-2.0'+schema_version='2.0' or explicit REJECT_UNSUPPORTED_CONTRACT_VERSION; mock version is NOT schema match",
            },
            {
                "concept": "stable_ids_and_owner",
                "spf_v1": "no offer/decision/transaction/ack/reconcile IDs; authority object only",
                "spf_v2": "message_id, offer_id, transaction_id, decision_id, ack_id, reconcile_id, cancel_id, expiry_id, notice_id; owner {owner_id, owner_role SPF|SAR|UE_CHAOS}",
                "sar_mock": "offer_id, ack_id, owner_id, provider_id, provider_version; no transaction_id/decision_id/cancel_id/expiry_id",
                "migration": "Generate stable transaction_id; map offer_id/ack_id; SAR ack_id/offer_id map to v2; add decision/cancel/expiry ids",
            },
            {
                "concept": "locality_representation",
                "spf_v1": "locality {kind, unit, count, ids?} on operations/options",
                "spf_v2": "locality {scope WORLD|REGION|CELL|BODY|SINGLE_MATERIAL, world_id, region_id, coordinate_system, coordinate_system_version, representation_ids[], count, ids?} with conditional requirements",
                "sar_mock": "matter_id + region_id strings only; no structured locality/coordinate system/representation IDs",
                "migration": "SAR must add structured locality; matter_id can map to region/cell id, region_id to region_id; coordinate_system/version/representation_ids must be supplied; explicit incompatibility until added",
            },
            {
                "concept": "cost_vector_units",
                "spf_v1": "separate cost objects {value, unit, kind, status} and resourceCap array",
                "spf_v2": "costComponent {kind CPU_TIME|GPU_TIME|MEMORY|IO|WORK_UNITS, unit ms|us|s|bytes|MB|GB|io_ops|work_units|chunks|cells, status, value nullable, confidence nullable, sample_age_s nullable, environment, measurement_source}; resource_vector {estimated, theoretical, measured, temporary_peak, old_resource_release, new_resource_resident}",
                "sar_mock": "SpfCostVector {cpu_ms_estimate, gpu_ms_estimate, vram_mb_estimate, confidence, units='ms,ms,mb', measured bool}; scalar old_vram_mb/new_vram_mb/peak_transitional_vram_mb",
                "migration": "Map cpu_ms_estimate->kind CPU_TIME/ms, gpu_ms_estimate->GPU_TIME/ms, vram_mb_estimate->MEMORY/MB; split measured bool into explicit status/environment; add per-axis units/sample_age_s/measurement_source",
            },
            {
                "concept": "cost_status_semantics",
                "spf_v1": "status enum SYNTHETIC_ESTIMATE|MEASURED_STANDALONE|MEASURED_UE|NOT_MEASURED|NOT_APPLICABLE (legacy fixture wrongly used NOT_MEASURED_UE in 2 places)",
                "spf_v2": "status enum SYNTHETIC_ESTIMATE|MEASURED_STANDALONE|MEASURED_UE|NOT_MEASURED|NOT_APPLICABLE|UNKNOWN; not-measured/unknown/not-applicable require value=null, confidence=null, sample_age_s=null; NOT_MEASURED may carry environment=UE_RUNTIME to express 'not measured in UE'",
                "sar_mock": "measured bool + confidence; no status enum/environment/sample age; cannot distinguish estimated vs measured vs unknown vs not applicable",
                "migration": "SAR adapter must emit explicit status/environment; NOT_MEASURED_UE -> NOT_MEASURED + environment='UE_RUNTIME' + value=null; absence is NOT zero and NOT measured savings",
            },
            {
                "concept": "measured_vs_theoretical_savings",
                "spf_v1": "estimated_cost/measured_cost per operation; no reconciliation credit ledger",
                "spf_v2": "separate estimated/theoretical/measured vectors; reconcile measured_release/measured_new/measured_savings vs theoretical_cost; only authoritative-provider measured savings may credit after reconciliation; double_credit_allowed=false",
                "sar_mock": "Reconcile(measured_freed_mb, measured_new_mb) credits once; no explicit theoretical cost field/status",
                "migration": "SAR must keep theoretical_cost separate from measured_savings and only grant resource credit after authoritative reconciliation; never credit estimate/theoretical",
            },
            {
                "concept": "validity_epoch",
                "spf_v1": "validity_epoch {epoch string, tick, sequence, state_revision}; note runtime callers reject stale",
                "spf_v2": "validity_epoch {epoch, generation, state_revision, material_revision, model_revision, solver_revision, representation_revision, capability_revision}; missing/stale -> refusal",
                "sar_mock": "uint64 validity_epoch/current_epoch + state_generation/state_revision; no string epoch/model/solver/material/representation/capability revisions",
                "migration": "Map state_generation->generation, state_revision->state_revision; add epoch string and material/model/solver/representation/capability revision strings; reject missing/stale with explicit code",
            },
            {
                "concept": "predicates_protected_support_preconditions",
                "spf_v1": "predicates array + transition_preconditions + protected_state; protected_support block at top level",
                "spf_v2": "per-offer physical_predicates[{id,expression,required}], protected_state[], protected_support[], transition_preconditions[], atomic_transition_required=true, requires_reserve_before_allocate=true; declaration protected_support_policy",
                "sar_mock": "physical_preconditions string; protected_state vector; dependencies vector; mandatory_support bool; no structured predicates/atomic transition fields",
                "migration": "SAR adapter must map physical_preconditions string into structured predicate list or explicitly reject until adapter exists; preserve protected_state and mandatory_support protection",
            },
            {
                "concept": "temporary_peak_reserve_before_allocate",
                "spf_v1": "temporary_peak cost object; no explicit reserve-before-allocate or overcommit field",
                "spf_v2": "resource_vector.temporary_peak costVector; requires_reserve_before_allocate=true; reserve before allocate; old_resource_release/new_resource_resident explicit; capacity shrink overcommitted behavior",
                "sar_mock": "peak_transitional_vram_mb scalar; old/new/peak scalar MB; transitional_reserved_mb ledger; overcommitted on shrink",
                "migration": "Map old/new/peak scalar MB into costVector MEMORY/MB with explicit status/unit; preserve reserve-before-allocate and overcommitted no-forced-deallocation semantics",
            },
            {
                "concept": "lifecycle_states_decision_enums",
                "spf_v1": "decision.status ACCEPTED|REFUSED|PENDING|UNRESOLVED; accepted/refused/pending/unresolved option lists",
                "spf_v2": "decision_outcome ACCEPTED|REFUSED|PENDING|UNRESOLVED and separate lifecycle_state REQUESTED|RESERVED|PENDING|APPLIED_ACK_AWAITING_RECONCILE|APPLIED_RECONCILED|REFUSED|FAILED|CANCELLED|EXPIRED|UNRESOLVED",
                "sar_mock": "SpfStatus REQUESTED|RESERVED|PENDING|ACK_AWAITING_RECONCILE|APPLIED_RECONCILED|REFUSED|FAILED|CANCELLED|EXPIRED|UNRESOLVED; no ACCEPTED literal",
                "migration": "Map SAR status values to v2 lifecycle_state; decision_outcome is a separate SPF decision-level enum; do not conflate ACK state with reconciled state",
            },
            {
                "concept": "ack_reconciliation_lifecycle",
                "spf_v1": "no ACK/RECONCILE/CANCEL/EXPIRE message objects (decision object only)",
                "spf_v2": "explicit ACK (credits_resource=false, acknowledged_generation/revision), RECONCILE (authoritative_provider, measured_*, theoretical_cost, credits_resource=true, double_credit_allowed=false), CANCEL, EXPIRE, CAPACITY_SHRINK; lifecycle state machine idempotency",
                "sar_mock": "DeliverAck/Reconcile/CancelOffer/Expire/SetVramBudget implemented behaviorally; ACK separate from resource credit; duplicate ACK/reconcile idempotent",
                "migration": "SAR adapter must expose typed messages matching v2 fields and preserve behavioral semantics; no runtime bridge yet; SAR own session must implement and test",
            },
            {
                "concept": "idempotency_duplicates",
                "spf_v1": "not specified in schema",
                "spf_v2": "duplicate offer_id refused/idempotent; duplicate ack_id ignored; duplicate reconcile_id/offer reconciled no double credit; duplicate request/ACK/reconcile produce no extra reservation/credit",
                "sar_mock": "SubmitOffer duplicate_offer_id refused; DeliverAck duplicate_ackId ignored; Reconcile reconciled flag returns duplicate reason no double credit",
                "migration": "Preserve SAR idempotency; v2 state machine tests duplicate request/ACK/reconcile separately from JSON schema",
            },
            {
                "concept": "cancellation_expiry_owner_conflict",
                "spf_v1": "absent",
                "spf_v2": "CANCEL requested_by_owner_id, mandatory_support_cancellable const false, releases_reservation; EXPIRE expired_at_ms, releases_reservation const true; owner conflict refused; mandatory protected",
                "sar_mock": "CancelOffer owner conflict refused, mandatory_support protected, releases reservation; Expire releases; late ACK rejected",
                "migration": "SAR adapter must expose cancel/expiry/owner conflict messages; mandatory support is never cancellable/released",
            },
            {
                "concept": "protected_support_invariant",
                "spf_v1": "protected_support {mandatory_required_count, hard_cap, admission_status, aging_policy, unsatisfied_required}; decision protected_support_released=false",
                "spf_v2": "per-message protected_support[], declaration protected_support_policy mandatory never rotated/released, optional aging only, mandatory over cap REFUSED all unsatisfied; decision protected_support_released=false const",
                "sar_mock": "mandatory_support bool, AdmissionOrder mandatory first optional aged, mandatory not cancellable, mandatory conflict UNRESOLVED_MANDATORY_SUPPORT_CONFLICT; no dedicated counters/unsatisfied list shape",
                "migration": "Preserve mandatory-never-rotated/released and over-cap explicit refusal/unsatisfied report; add counters/unsatisfied list in SAR adapter if it needs full schema match",
            },
            {
                "concept": "overcommitted_capacity_shrink",
                "spf_v1": "no capacity shrink/overcommit behavior",
                "spf_v2": "CAPACITY_SHRINK new_cap/current_committed, forced_deallocation_allowed=false const, new_allocations_allowed_when_overcommitted=false const, overcommitted_behavior=UNRESOLVED_EXPLICIT_NO_FORCED_DEALLOCATION_SAFE_RELEASES_ONLY",
                "sar_mock": "SetVramBudget sets overcommitted explicit, forbids forced dealloc/new allocations, safe releases only; mock has no serialized CAPACITY_SHRINK message",
                "migration": "SAR adapter must emit/accept typed CAPACITY_SHRINK notice and keep overcommitted refusal semantics; do not force-deallocate",
            },
        ],
        "enum_mappings": {
            "legacy_v1_fixture_cost_status_NOT_MEASURED_UE": {
                "v2_status": "NOT_MEASURED",
                "v2_environment": "UE_RUNTIME",
                "v2_value": None,
                "v2_confidence": None,
                "v2_sample_age_s": None,
                "semantics": "Measurement absent in UE runtime; absence is NOT zero and NOT measured savings.",
            },
            "cost_status_new_values": {
                "UNKNOWN": "explicit unknown value (value null, env UNKNOWN)",
                "NOT_APPLICABLE": "explicit not applicable (value null, env NOT_APPLICABLE)",
                "NOT_MEASURED": "explicit absence of measurement (value null; environment says where not measured)",
            },
            "lifecycle_states": LIFECYCLE_STATES,
            "decision_outcomes": DECISION_OUTCOMES,
            "ack_statuses": ACK_STATUSES,
        },
        "incompatibilities": [
            {
                "id": "INC-001",
                "severity": "HIGH",
                "area": "version_negotiation",
                "description": "SAR mock uses SAR-SPF-CONTRACT-MOCK-1.0 and only checks provider_version nonempty; does not negotiate/reject SPF-SAR-2.0/schema 2.0 explicitly.",
                "migration_action": "SAR adapter must negotiate contract_version/schema_version and return explicit REJECT_UNSUPPORTED_CONTRACT_VERSION; never silently downgrade.",
            },
            {
                "id": "INC-002",
                "severity": "HIGH",
                "area": "locality",
                "description": "SAR mock has matter_id + region_id strings only; v2 requires structured locality world/region scope, coordinate_system/version, representation_ids, count/ids.",
                "migration_action": "Add structured locality fields in SAR adapter; map matter_id/region_id and supply coordinate system/version and representation IDs.",
            },
            {
                "id": "INC-003",
                "severity": "HIGH",
                "area": "cost_vector_units_status",
                "description": "SAR SpfCostVector is VRAM/cpu/gpu scalar bundle with units string and measured bool/confidence; v2 requires per-component kind/unit/status/value/confidence/sample_age_s/environment and resource_vector phases.",
                "migration_action": "Emit canonical costComponent vectors; split estimated/theoretical/measured/temporary_peak/old_release/new_resident; map scalar units to explicit per-kind units.",
            },
            {
                "id": "INC-004",
                "severity": "HIGH",
                "area": "measured_vs_theoretical",
                "description": "SAR mock has measured_freed/new reconciliation but no explicit theoretical cost/top-level separation and no schema fields for measured savings provenance.",
                "migration_action": "Add theoretical_cost separate from measured_savings; credit only authoritative measured reconciliation; never credit estimate/theoretical.",
            },
            {
                "id": "INC-005",
                "severity": "HIGH",
                "area": "validity_epoch",
                "description": "SAR uses uint64 validity_epoch/current_epoch + state_generation/state_revision; v2 requires string epoch plus generation/state_revision plus material/model/solver/representation/capability revisions.",
                "migration_action": "Map generation/revision and populate full validity_epoch revision strings; reject missing/stale epochs explicitly.",
            },
            {
                "id": "INC-006",
                "severity": "MEDIUM",
                "area": "predicates_preconditions",
                "description": "SAR mock uses physical_preconditions string/dependencies; v2 requires structured physical_predicates[{id,expression,required}], transition_preconditions[], atomic_transition_required=true.",
                "migration_action": "Adapter converts or exposes structured predicates; until then explicit incompatibility and server-side validation gap must be reported.",
            },
            {
                "id": "INC-007",
                "severity": "MEDIUM",
                "area": "lifecycle_decision_enums",
                "description": "SAR SpfStatus has REQUESTED/RESERVED/PENDING/ACK_AWAITING_RECONCILE/APPLIED_RECONCILED/REFUSED/FAILED/REFUSED_OR_UNRESOLVED/CANCELLED/EXPIRED; v1 SPF decision enum lacked lifecycle states and used ACCEPTED; v2 separates decision_outcome and lifecycle_state.",
                "migration_action": "Map SAR status to v2 lifecycle_state and add separate SPF decision_outcome; rename ACK_AWAITING_RECONCILE mapping carefully without changing semantics.",
            },
            {
                "id": "INC-008",
                "severity": "HIGH",
                "area": "typed_messages_ack_reconcile_cancel_expire",
                "description": "SAR mock implements ACK/reconcile/cancel/expire/capacity-shrink behaviorally in C++ methods but has no serialized typed message fields matching v2 ACK/RECONCILE/CANCEL/EXPIRE/CAPACITY_SHRINK.",
                "migration_action": "Add typed message schema/adapter in SAR future gate; preserve behavior (ACK pending reconcile/no credit, duplicate idempotency, authoritative reconcile once, late ACK rejection, owner conflict, mandatory protection).",
            },
            {
                "id": "INC-009",
                "severity": "MEDIUM",
                "area": "protected_support_shape",
                "description": "SAR mock has mandatory_support bool and behavior but no dedicated protected_support block with counters/unsatisfied_required list and policy fields.",
                "migration_action": "Add protected_support_policy/protected_support counters in adapter; preserve mandatory never rotated/released and over-cap explicit refusal.",
            },
            {
                "id": "INC-010",
                "severity": "MEDIUM",
                "area": "overcommitted_capacity_shrink_typed_notice",
                "description": "SAR mock SetVramBudget sets overcommitted behavior but has no typed CAPACITY_SHRINK notice with explicit const flags.",
                "migration_action": "Add typed CAPACITY_SHRINK notice mapping; preserve forced_deallocation_allowed=false and new allocations refused while overcommitted.",
            },
            {
                "id": "INC-011",
                "severity": "HIGH",
                "area": "legacy_v1_fixture_defect",
                "description": "Published SPF-SAR-INTERFACE v1.0 fixture uses NOT_MEASURED_UE in 2 measured_cost.status fields outside its own schema enum; v1.0 left immutable and superseded by v2.0 canonical schema/migration.",
                "migration_action": "Consume v2.0 fixtures and map NOT_MEASURED_UE -> NOT_MEASURED + environment UE_RUNTIME + value null; do not treat fixed v1.0 fixture as complete solution.",
            },
            {
                "id": "INC-012",
                "severity": "HIGH",
                "area": "schema_match_not_claimed",
                "description": "SPF cannot claim SAR_SCHEMA_MATCH without SAR's own session validating/migrating its adapter against SPF-SAR-2.0.",
                "migration_action": "SAR must implement adapter and run its own contract verification; SPF status remains CONTRACT_VERIFIED_IN_SPF with PARTIAL migration packet, no runtime integration.",
            },
        ],
        "migration_actions_for_sar": [
            "Acknowledge SPF-SAR-2.0 canonical schema and explicit version negotiation; reject unsupported versions explicitly.",
            "Add serialized authority/owner/stable transaction/decision/cancel/expiry IDs and structured locality/representation fields.",
            "Replace/adapt SpfCostVector into per-component costVector with kind/unit/status/value/confidence/sample_age_s/environment and explicit estimated/theoretical/measured phases.",
            "Split theoretical cost from measured savings; credit resource only after authoritative reconciliation and only once; ACK never credits.",
            "Add typed ACK/RECONCILE/CANCEL/EXPIRE/CAPACITY_SHRINK messages preserving behavioral semantics and duplicate/owner-conflict/late-ACK handling.",
            "Add full validity_epoch revision fields and explicit stale/missing rejection codes.",
            "Add protected_support policy/counters/unsatisfied list if full schema match is sought; preserve mandatory never rotated/released and over-cap explicit refusal.",
            "Run SAR-side schema validation and behavioral tests against SPF-SAR-2.0 before claiming SAR_SCHEMA_MATCH; no runtime bridge/actuator in this gate.",
        ],
        "note": "Migration packet only; SAR repository is READ-ONLY and untouched. SPF-SAR-CONTRACT-1 does not claim SAR_SCHEMA_MATCH, runtime integration or any automatic actuator.",
    }
    write_json(MIGRATION_PATH, packet)


def main() -> int:
    schema = build_schema()
    write_json(SCHEMA_PATH, schema)
    fixtures = write_fixtures()
    write_behavioral_scenarios()
    write_migration_packet(fixtures)
    try:
        import jsonschema
        from jsonschema import Draft202012Validator, FormatChecker

        Draft202012Validator.check_schema(schema)
        validator = Draft202012Validator(schema, format_checker=FormatChecker())
        errors = []
        for fx in fixtures:
            doc = json.loads((ROOT / fx["path"]).read_text(encoding="utf-8"))
            errs = sorted(validator.iter_errors(doc), key=lambda e: list(e.absolute_path))
            valid = len(errs) == 0
            if valid != fx["expected_valid"]:
                errors.append(f"{fx['path']}: expected_valid={fx['expected_valid']} actual={valid} errors={[e.message for e in errs]}")
                continue
            if not fx["expected_valid"]:
                found = False
                for e in errs:
                    p = "/".join(str(x) for x in e.absolute_path)
                    if fx.get("expected_error_path_contains", "") in p and (
                        not fx.get("expected_keyword_contains") or fx["expected_keyword_contains"] == e.validator
                    ):
                        found = True
                        break
                if not found:
                    errors.append(f"{fx['path']}: expected error path/keyword not found: {[(list(e.absolute_path), e.validator, e.message) for e in errs]}")
        if errors:
            print("BUILD_VALIDATION_ERRORS:")
            for e in errors:
                print(" -", e)
            return 1
        print(json.dumps({"schema": str(SCHEMA_PATH.relative_to(ROOT)).replace("\\", "/"), "fixtures": len(fixtures), "behavioral_scenarios": len(BEHAVIORAL_SCENARIOS)}, indent=2))
        return 0
    except ImportError:
        print("jsonschema not installed; files were written but not validated")
        return 0


if __name__ == "__main__":
    raise SystemExit(main())
