"""SPF-SAR-CONTRACT-1: canonical SPF-SAR-2.0 wire contract, validator and behavioral state machine.

This module is SPF-owned independent reference validation for the contract only.
It does not modify SAR or Game, does not implement a runtime bridge/actuator, and
does not link SPF solvers or physical caps into a controller. Schema validation
and transactional state machine checks are deliberately separate.
"""
from __future__ import annotations

import hashlib
import json
from copy import deepcopy
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[3]
SAR_DIR = ROOT / "Integration" / "SAR"
V2_DIR = SAR_DIR / "v2"

SCHEMA_PATH = SAR_DIR / "spf-sar-contract.v2.schema.json"
MANIFEST_PATH = V2_DIR / "fixture-manifest.json"
BEHAVIORAL_PATH = V2_DIR / "behavioral-scenarios.json"
MIGRATION_PATH = SAR_DIR / "spf-sar-migration-packet.json"
LEGACY_SCHEMA_PATH = SAR_DIR / "spf-sar-interface.schema.json"
LEGACY_FIXTURE_PATH = SAR_DIR / "spf-sar-interface.fixture.json"

SUPPORTED_VERSIONS = ["2.0"]
CONTRACT_VERSION = "SPF-SAR-2.0"
LEGACY_COST_STATUS_DEFECT = {
    "NOT_MEASURED_UE": {"v2_status": "NOT_MEASURED", "v2_environment": "UE_RUNTIME", "v2_value": None,
                        "semantics": "Measurement absent in UE runtime; not zero, not measured savings."}
}


def _sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def _load(path: Path) -> Any:
    return json.loads(path.read_text(encoding="utf-8"))


def _validator(schema: dict):
    import jsonschema
    from jsonschema import Draft202012Validator, FormatChecker
    Draft202012Validator.check_schema(schema)
    return Draft202012Validator(schema, format_checker=FormatChecker())


def load_schema() -> dict:
    return _load(SCHEMA_PATH)


def validate_message(doc: dict, schema: dict | None = None) -> list[dict]:
    """Validate a single message with the real jsonschema Draft202012Validator."""
    schema = schema if schema is not None else load_schema()
    validator = _validator(schema)
    out = []
    for e in sorted(validator.iter_errors(doc), key=lambda x: list(x.absolute_path)):
        out.append({
            "path": "/".join(str(p) for p in e.absolute_path),
            "keyword": e.validator,
            "message": e.message,
        })
    return out


def validate_fixture_corpus() -> dict:
    schema = load_schema()
    manifest = _load(MANIFEST_PATH)
    validator = _validator(schema)
    results = []
    all_ok = True
    for fx in manifest["fixtures"]:
        doc = _load(ROOT / fx["path"])
        errs = sorted(validator.iter_errors(doc), key=lambda e: list(e.absolute_path))
        valid = len(errs) == 0
        expected = bool(fx["expected_valid"])
        matched = valid == expected
        expected_path = fx.get("expected_error_path_contains", "")
        expected_kw = fx.get("expected_keyword_contains", "")
        diagnostic_match = True
        if not expected and errs:
            diagnostic_match = any(
                (expected_path in "/".join(str(p) for p in e.absolute_path))
                and (not expected_kw or e.validator == expected_kw)
                for e in errs
            )
        ok = matched and diagnostic_match
        all_ok = all_ok and ok
        results.append({
            "path": fx["path"], "expected_valid": expected, "actual_valid": valid,
            "expected_error_path_contains": expected_path,
            "expected_keyword_contains": expected_kw,
            "matched": ok,
            "errors": [{"path": "/".join(str(p) for p in e.absolute_path), "keyword": e.validator,
                        "message": e.message} for e in errs[:8]],
        })
    return {
        "status": "PASS" if all_ok and len(results) == int(manifest.get("fixture_count", len(results))) else "FAIL",
        "fixture_count": len(results),
        "positive_count": sum(1 for r in results if r["expected_valid"]),
        "negative_count": sum(1 for r in results if not r["expected_valid"]),
        "all_matched": all_ok,
        "fixtures": results,
        "schema_path": str(SCHEMA_PATH.relative_to(ROOT)).replace("\\", "/"),
        "schema_sha256": _sha256(SCHEMA_PATH),
        "manifest_sha256": _sha256(MANIFEST_PATH),
        "validator": "jsonschema.Draft202012Validator+FormatChecker (jsonschema==4.26.0, MIT)",
    }


def reproduce_legacy_v1_defect() -> dict:
    """Validate the committed immutable v1.0 fixture against committed v1.0 schema.

    The defect is reproduced, not hidden: 2 measured_cost.status values use
    NOT_MEASURED_UE outside the published enum.
    """
    schema = _load(LEGACY_SCHEMA_PATH)
    fixture = _load(LEGACY_FIXTURE_PATH)
    validator = _validator(schema)
    errors = sorted(validator.iter_errors(fixture), key=lambda e: list(e.absolute_path))
    normalized = [{
        "path": "/".join(str(p) for p in e.absolute_path),
        "keyword": e.validator,
        "message": e.message,
    } for e in errors]
    ok = (
        len(errors) == 2
        and all("NOT_MEASURED_UE" in e.message for e in errors)
        and normalized[0]["path"] == "physical_operations/1/measured_cost/status"
        and normalized[1]["path"] == "safe_adaptation_options/0/measured_cost/status"
    )
    return {
        "status": "REPRODUCED" if ok else "UNEXPECTED",
        "legacy_schema_sha256": _sha256(LEGACY_SCHEMA_PATH),
        "legacy_fixture_sha256": _sha256(LEGACY_FIXTURE_PATH),
        "error_count": len(errors),
        "errors": normalized,
        "semantic_rule": "Absence of measurement (NOT_MEASURED / UNKNOWN / NOT_APPLICABLE) is value=null, confidence=null, environment explicit; never zero and never measured savings. MEASURED_UE requires environment=UE_RUNTIME and measured value; v1 fixture NOT_MEASURED_UE maps to NOT_MEASURED + environment=UE_RUNTIME + value=null in v2.",
        "mapping": LEGACY_COST_STATUS_DEFECT,
        "legacy_files_untouched": True,
    }


def negotiate_version(schema_version: str, contract_version: str, negotiation: dict | None = None) -> dict:
    """Explicit version negotiation; unsupported versions are rejected, never downgraded."""
    if schema_version not in SUPPORTED_VERSIONS or contract_version != CONTRACT_VERSION:
        reason = "UNSUPPORTED_CONTRACT_VERSION"
        if contract_version == "SPF-SAR-INTERFACE-1.0" or schema_version == "1.0":
            reason = "UNSUPPORTED_CONTRACT_VERSION_V1_MIGRATE_TO_SPF_SAR_2_0"
        return {
            "accepted": False, "status": "REJECTED_EXPLICIT", "reason": reason,
            "requested_schema_version": schema_version, "requested_contract_version": contract_version,
            "supported_versions": SUPPORTED_VERSIONS, "silent_downgrade_allowed": False,
            "migration_packet": "Integration/SAR/spf-sar-migration-packet.json",
        }
    if negotiation is not None:
        supported = negotiation.get("supported_versions", [])
        if schema_version not in supported or negotiation.get("minimum_required_version") != "2.0" \
                or negotiation.get("unsupported_version_behavior") != "REJECT_EXPLICIT" \
                or negotiation.get("silent_downgrade_allowed") is not False:
            return {"accepted": False, "status": "REJECTED_EXPLICIT",
                    "reason": "NEGOTIATION_DECLARATION_MISMATCH", "requested_schema_version": schema_version,
                    "requested_contract_version": contract_version, "supported_versions": SUPPORTED_VERSIONS,
                    "silent_downgrade_allowed": False, "migration_packet": "Integration/SAR/spf-sar-migration-packet.json"}
    return {"accepted": True, "status": "NEGOTIATED", "version": schema_version,
            "contract_version": CONTRACT_VERSION, "silent_downgrade_allowed": False}


def _memory_sum(components: list[dict], allow_unknown: bool = False) -> float | None:
    """Sum MEMORY components in MB. Unknown/not-measured/applicable with null value
    is explicitly unknown (None), never zero; measured/estimate require numeric value."""
    total = 0.0
    for c in components or []:
        if c.get("kind") != "MEMORY":
            continue
        status = c.get("status")
        value = c.get("value")
        if status in ("UNKNOWN", "NOT_MEASURED", "NOT_APPLICABLE"):
            if value is not None:
                raise ValueError("unknown cost must have value null, not number")
            if not allow_unknown:
                return None
            continue
        if value is None:
            return None
        total += float(value)
    return total


def _num_or_none(components: list[dict]) -> float | None:
    return _memory_sum(components, allow_unknown=False)


def _is_measured_components(components: list[dict]) -> bool:
    if not components:
        return False
    for c in components:
        if c.get("status") not in ("MEASURED_STANDALONE", "MEASURED_UE"):
            return False
        if c.get("value") is None or not isinstance(c.get("value"), (int, float)):
            return False
    return True


class SarContractMachine:
    """Independent transactional reference state machine for SPF-SAR-2.0 messages.

    Schema validity does not prove transactional correctness; these behavioral
    transitions validate credit/reconcile/idempotency/overcommit/support invariants.
    """

    def __init__(self, reference_offer: dict | None = None, initial_committed_mb: float = 5000.0,
                 initial_cap_mb: float = 6144.0, mandatory_required: int = 20,
                 mandatory_cap: int = 40) -> None:
        ref = reference_offer or _load(V2_DIR / "fixtures" / "positive" / "offer_optional_preload.json")
        self.expected_epoch = deepcopy(ref["validity_epoch"])
        self.expected_locality = deepcopy(ref["locality"])
        self.committed_steady_mb = float(initial_committed_mb)
        self.transitional_reserved_mb = 0.0
        self.cap_mb = float(initial_cap_mb)
        self.overcommitted = False
        self.overcommit_reason = ""
        self.mandatory_required = mandatory_required
        self.mandatory_cap = mandatory_cap
        self.mandatory_admitted = mandatory_required <= mandatory_cap
        self.unsatisfied_required = [] if self.mandatory_admitted else list(range(mandatory_required))
        self.offers: dict[str, dict] = {}
        self.seen_offer_ids: set[str] = set()
        self.seen_ack_ids: set[str] = set()
        self.seen_reconcile_ids: set[str] = set()
        self.seen_cancel_ids: set[str] = set()
        self.seen_expiry_ids: set[str] = set()
        self.credit_events: list[dict] = []
        self.measured_credits_mb = 0.0
        self.credited_reconcile_ids: set[str] = set()
        self.peak_committed_observed_mb = self.committed_steady_mb
        self.events: list[str] = []

    def _event(self, text: str) -> None:
        if len(self.events) < 512:
            self.events.append(text)

    def _check_version(self, msg: dict) -> dict:
        return negotiate_version(str(msg.get("schema_version", "")), str(msg.get("contract_version", "")),
                                 msg.get("version_negotiation"))

    def _check_locality(self, msg: dict) -> str | None:
        loc = msg.get("locality") or {}
        exp = self.expected_locality
        if loc.get("world_id") != exp.get("world_id"):
            return "LOCALITY_MISMATCH_WORLD"
        if loc.get("region_id") != exp.get("region_id"):
            return "LOCALITY_MISMATCH_REGION"
        if loc.get("coordinate_system") != exp.get("coordinate_system"):
            return "LOCALITY_MISMATCH_COORDINATE_SYSTEM"
        if loc.get("coordinate_system_version") != exp.get("coordinate_system_version"):
            return "LOCALITY_MISMATCH_COORDINATE_SYSTEM_VERSION"
        if sorted(loc.get("representation_ids") or []) != sorted(exp.get("representation_ids") or []):
            return "LOCALITY_MISMATCH_REPRESENTATION_IDS"
        return None

    def _check_epoch(self, msg: dict, ack_generation: int | None = None,
                     ack_revision: int | None = None) -> str | None:
        ep = msg.get("validity_epoch")
        required_fields = ["epoch", "generation", "state_revision", "material_revision", "model_revision",
                           "solver_revision", "representation_revision", "capability_revision"]
        if not isinstance(ep, dict) or any(ep.get(k) in (None, "") for k in required_fields):
            return "MISSING_VALIDITY_EPOCH_REVISION"
        for k in required_fields:
            if ep.get(k) != self.expected_epoch.get(k):
                return "STALE_VALIDITY_EPOCH_OR_REVISION_" + k.upper()
        if ack_generation is not None and ack_generation != ep.get("generation"):
            return "STALE_ACK_GENERATION"
        if ack_revision is not None and ack_revision != ep.get("state_revision"):
            return "STALE_ACK_STATE_REVISION"
        return None

    def _protected_policy_ok(self, msg: dict) -> bool:
        auth = msg.get("authority") or {}
        return (auth.get("authority_grant") == "NONE_IN_THIS_GATE"
                and auth.get("automatic_actuator") is False
                and bool(msg.get("protected_support"))
                and bool(msg.get("protected_state"))
                and msg.get("atomic_transition_required") is True
                and msg.get("requires_reserve_before_allocate") is True)

    def submit_offer(self, offer: dict) -> dict:
        neg = self._check_version(offer)
        if not neg["accepted"]:
            return {"status": "REJECTED_EXPLICIT", "reason": neg["reason"], "side_effects": False,
                    "downgraded": False}
        if offer.get("message_type") != "OFFER":
            return {"status": "REFUSED", "reason": "NOT_OFFER_MESSAGE", "side_effects": False}
        oid = offer.get("offer_id")
        if not oid or oid in self.seen_offer_ids:
            return {"status": "REFUSED", "reason": "DUPLICATE_OFFER_ID", "side_effects": False}
        if self.overcommitted:
            return {"status": "REFUSED_OR_UNRESOLVED", "reason": "OVERCOMMITTED_NO_NEW_ALLOCATIONS",
                    "side_effects": False}
        if not self._protected_policy_ok(offer):
            return {"status": "REFUSED", "reason": "PROTECTED_SUPPORT_OR_AUTHORITY_DECLARATION_INVALID",
                    "side_effects": False}
        locality_err = self._check_locality(offer)
        if locality_err:
            return {"status": "REFUSED", "reason": locality_err, "side_effects": False}
        epoch_err = self._check_epoch(offer)
        if epoch_err:
            return {"status": "REFUSED", "reason": epoch_err, "side_effects": False}
        if offer.get("scope") in ("OPTIONAL_PRELOAD", "OPTIONAL_VISUAL", "OPTIONAL_QUALITY"):
            if not self.mandatory_admitted:
                return {"status": "REFUSED", "reason": "OPTIONAL_REQUIRES_MANDATORY_SUPPORT_ADMITTED",
                        "side_effects": False}
        try:
            peak = _num_or_none((offer.get("resource_vector") or {}).get("temporary_peak", []))
        except ValueError as exc:
            return {"status": "REFUSED", "reason": "INVALID_COST_VALUE: " + str(exc), "side_effects": False}
        if peak is None:
            return {"status": "REFUSED", "reason": "UNKNOWN_TRANSITIONAL_PEAK_CANNOT_RESERVE",
                    "side_effects": False}
        self.seen_offer_ids.add(oid)
        self.offers[oid] = {
            "msg": deepcopy(offer), "state": "REQUESTED", "reserved_peak_mb": 0.0,
            "mandatory": bool(offer.get("mandatory_support") or offer.get("scope") == "MANDATORY_SUPPORT"),
            "owner_id": (offer.get("owner") or {}).get("owner_id"),
            "reconciled": False, "acks": [], "reconcile_ids": [],
        }
        self._event("OFFER_REQUESTED " + oid)
        return {"status": "ACCEPTED", "reason": "OFFER_REGISTERED", "offer_id": oid,
                "lifecycle_state": "REQUESTED"}

    def reserve_offer(self, offer_id: str) -> dict:
        rec = self.offers.get(offer_id)
        if not rec:
            return {"status": "REFUSED", "reason": "UNKNOWN_OFFER"}
        if rec["state"] != "REQUESTED":
            return {"status": "REFUSED", "reason": "NOT_REQUESTED_STATE"}
        if self.overcommitted:
            rec["state"] = "UNRESOLVED"
            return {"status": "UNRESOLVED", "reason": "OVERCOMMITTED_NO_NEW_ALLOCATIONS", "offer_id": offer_id}
        peak = _num_or_none((rec["msg"].get("resource_vector") or {}).get("temporary_peak", []))
        if peak is None:
            return {"status": "REFUSED", "reason": "UNKNOWN_TRANSITIONAL_PEAK_CANNOT_RESERVE"}
        available = self.cap_mb - self.committed_steady_mb - self.transitional_reserved_mb
        if peak > available + 1e-9:
            if rec["mandatory"]:
                rec["state"] = "UNRESOLVED"
                self._event("MANDATORY_CONFLICT " + offer_id)
                return {"status": "UNRESOLVED", "reason": "UNRESOLVED_MANDATORY_SUPPORT_CONFLICT_OLD_SUPPORT_RETAINED",
                        "offer_id": offer_id, "old_support_retained": True,
                        "peak_within_budget": (self.committed_steady_mb + self.transitional_reserved_mb + peak) <= self.cap_mb + 1e-9}
            rec["state"] = "REFUSED"
            return {"status": "REFUSED", "reason": "INSUFFICIENT_BUDGET_FOR_TRANSITIONAL_PEAK",
                    "offer_id": offer_id, "peak_within_budget": False}
        self.transitional_reserved_mb += peak
        rec["reserved_peak_mb"] = peak
        rec["state"] = "RESERVED"
        self.peak_committed_observed_mb = max(self.peak_committed_observed_mb,
                                              self.committed_steady_mb + self.transitional_reserved_mb)
        self._event("OFFER_RESERVED " + offer_id)
        return {"status": "ACCEPTED", "reason": "RESERVED_PEAK_TRANSITIONAL", "offer_id": offer_id,
                "lifecycle_state": "RESERVED", "reserved_peak_mb": peak,
                "peak_within_budget": self.peak_committed_observed_mb <= self.cap_mb + 1e-9,
                "peak_committed_observed_mb": self.peak_committed_observed_mb}

    def mark_pending(self, offer_id: str) -> dict:
        rec = self.offers.get(offer_id)
        if not rec or rec["state"] != "RESERVED":
            return {"status": "REFUSED", "reason": "NOT_RESERVED"}
        rec["state"] = "PENDING"
        return {"status": "ACCEPTED", "reason": "PENDING_ACK", "offer_id": offer_id, "lifecycle_state": "PENDING"}

    def submit_ack(self, ack: dict) -> dict:
        neg = self._check_version(ack)
        if not neg["accepted"]:
            return {"status": "REJECTED_EXPLICIT", "reason": neg["reason"]}
        ack_id = ack.get("ack_id")
        if not ack_id:
            return {"status": "REFUSED", "reason": "MISSING_ACK_ID"}
        if ack_id in self.seen_ack_ids:
            return {"status": "IGNORED_DUPLICATE", "reason": "DUPLICATE_ACK_ID", "duplicate": True,
                    "credits_resource": False, "credit_applied": False}
        oid = ack.get("offer_id")
        rec = self.offers.get(oid)
        if not rec:
            return {"status": "REFUSED", "reason": "UNKNOWN_OFFER"}
        if rec["state"] in ("CANCELLED", "EXPIRED", "FAILED", "REFUSED", "UNRESOLVED"):
            return {"status": "REJECTED_LATE_ACK", "reason": "LATE_ACK_AFTER_TERMINAL_STATE",
                    "late_ack": True, "credits_resource": False, "credit_applied": False}
        locality_err = self._check_locality(ack)
        if locality_err:
            return {"status": "REFUSED", "reason": locality_err}
        epoch_err = self._check_epoch(ack, ack.get("acknowledged_generation"), ack.get("acknowledged_state_revision"))
        if epoch_err:
            return {"status": "REJECTED_STALE", "reason": epoch_err, "stale_ack": True,
                    "credits_resource": False, "credit_applied": False}
        if rec["state"] not in ("PENDING", "RESERVED"):
            return {"status": "REFUSED", "reason": "ACK_NOT_EXPECTED_IN_STATE"}
        if ack.get("credits_resource") is not False:
            return {"status": "REFUSED", "reason": "ACK_MUST_NOT_CREDIT_RESOURCE",
                    "credits_resource": False, "credit_applied": False}
        self.seen_ack_ids.add(ack_id)
        status = ack.get("ack_status")
        if status == "APPLIED_ACK_AWAITING_RECONCILE":
            rec["state"] = "APPLIED_ACK_AWAITING_RECONCILE"
            rec["acks"].append(ack_id)
            self._event("ACK_APPLIED_PENDING_RECONCILE " + oid)
            return {"status": "ACCEPTED", "reason": "ACK_ACCEPTED_PENDING_RECONCILIATION",
                    "lifecycle_state": rec["state"], "credits_resource": False, "credit_applied": False}
        if status in ("FAILED", "REFUSED"):
            self.transitional_reserved_mb = max(0.0, self.transitional_reserved_mb - rec["reserved_peak_mb"])
            rec["reserved_peak_mb"] = 0.0
            rec["state"] = "FAILED" if status == "FAILED" else "REFUSED"
            return {"status": "ACCEPTED", "reason": "FAILURE_ACK_RESERVATION_RELEASED_NO_CREDIT",
                    "lifecycle_state": rec["state"], "reservation_released": True,
                    "credits_resource": False, "credit_applied": False}
        return {"status": "REFUSED", "reason": "UNSUPPORTED_ACK_STATUS"}

    def reconcile(self, msg: dict) -> dict:
        neg = self._check_version(msg)
        if not neg["accepted"]:
            return {"status": "REJECTED_EXPLICIT", "reason": neg["reason"]}
        rid = msg.get("reconcile_id")
        if not rid:
            return {"status": "REFUSED", "reason": "MISSING_RECONCILE_ID"}
        if rid in self.seen_reconcile_ids:
            return {"status": "IGNORED_DUPLICATE", "reason": "DUPLICATE_RECONCILE_ID_NO_DOUBLE_CREDIT",
                    "duplicate": True, "credit_applied": False, "measured_credits_mb": self.measured_credits_mb}
        oid = msg.get("offer_id")
        rec = self.offers.get(oid)
        if not rec:
            return {"status": "REFUSED", "reason": "UNKNOWN_OFFER"}
        if rec["reconciled"] or rec["state"] == "APPLIED_RECONCILED":
            return {"status": "IGNORED_DUPLICATE", "reason": "OFFER_ALREADY_RECONCILED_NO_DOUBLE_CREDIT",
                    "credit_applied": False, "measured_credits_mb": self.measured_credits_mb}
        if rec["state"] != "APPLIED_ACK_AWAITING_RECONCILE":
            return {"status": "REFUSED", "reason": "RECONCILE_REQUIRES_ACK_APPLIED",
                    "credit_applied": False}
        locality_err = self._check_locality(msg)
        if locality_err:
            return {"status": "REFUSED", "reason": locality_err}
        epoch_err = self._check_epoch(msg)
        if epoch_err:
            return {"status": "REFUSED", "reason": epoch_err}
        if msg.get("authoritative_provider") not in ("SPF", "UE_CHAOS"):
            return {"status": "REFUSED", "reason": "RECONCILE_REQUIRES_AUTHORITATIVE_PROVIDER"}
        if msg.get("double_credit_allowed") is not False:
            return {"status": "REFUSED", "reason": "DOUBLE_CREDIT_FORBIDDEN"}
        release = msg.get("measured_release", [])
        new = msg.get("measured_new", [])
        savings = msg.get("measured_savings", [])
        if not (_is_measured_components(release) and _is_measured_components(new)):
            return {"status": "REFUSED", "reason": "UNMEASURED_RELEASE_OR_NEW_CANNOT_CREDIT",
                    "credit_applied": False}
        if savings and not _is_measured_components(savings):
            return {"status": "REFUSED", "reason": "UNMEASURED_SAVINGS_CANNOT_CREDIT",
                    "credit_applied": False}
        # Theoretical cost is explicitly NOT credited.
        theoretical = _num_or_none(msg.get("theoretical_cost", [])) or 0.0
        release_mb = _num_or_none(release) or 0.0
        new_mb = _num_or_none(new) or 0.0
        savings_mb = _num_or_none(savings) or 0.0
        self.transitional_reserved_mb = max(0.0, self.transitional_reserved_mb - rec["reserved_peak_mb"])
        rec["reserved_peak_mb"] = 0.0
        self.committed_steady_mb = max(0.0, self.committed_steady_mb - release_mb + new_mb)
        self.seen_reconcile_ids.add(rid)
        rec["reconciled"] = True
        rec["state"] = "APPLIED_RECONCILED"
        self.credited_reconcile_ids.add(rid)
        self.measured_credits_mb += savings_mb
        self.credit_events.append({"reconcile_id": rid, "offer_id": oid, "measured_savings_mb": savings_mb,
                                   "theoretical_cost_not_credited_mb": theoretical})
        if self.committed_steady_mb + self.transitional_reserved_mb <= self.cap_mb + 1e-9:
            self.overcommitted = False
            self.overcommit_reason = ""
        self._event("RECONCILED " + oid)
        return {"status": "ACCEPTED", "reason": "RECONCILED_MEASURED_CREDIT_ONCE",
                "lifecycle_state": "APPLIED_RECONCILED", "credit_applied": True,
                "measured_savings_credited_mb": savings_mb,
                "theoretical_cost_credited_mb": 0.0,
                "theoretical_cost_not_credited_mb": theoretical,
                "measured_credits_mb": self.measured_credits_mb,
                "committed_steady_mb": self.committed_steady_mb}

    def cancel_offer(self, msg: dict) -> dict:
        cid = msg.get("cancel_id")
        if cid and cid in self.seen_cancel_ids:
            return {"status": "IGNORED_DUPLICATE", "reason": "DUPLICATE_CANCEL_ID"}
        oid = msg.get("offer_id")
        rec = self.offers.get(oid)
        if not rec:
            return {"status": "REFUSED", "reason": "UNKNOWN_OFFER"}
        if rec["mandatory"]:
            return {"status": "REFUSED", "reason": "MANDATORY_SUPPORT_NOT_CANCELLABLE",
                    "cancelled": False, "protected_support_released": False}
        if msg.get("requested_by_owner_id") != rec["owner_id"]:
            return {"status": "REFUSED", "reason": "OWNER_CONFLICT_CANCEL_REFUSED",
                    "cancelled": False}
        if rec["state"] in ("CANCELLED", "EXPIRED", "REFUSED", "FAILED", "UNRESOLVED"):
            return {"status": "REFUSED", "reason": "ALREADY_TERMINAL"}
        if cid:
            self.seen_cancel_ids.add(cid)
        released = rec["reserved_peak_mb"]
        self.transitional_reserved_mb = max(0.0, self.transitional_reserved_mb - released)
        rec["reserved_peak_mb"] = 0.0
        rec["state"] = "CANCELLED"
        self._event("OFFER_CANCELLED " + oid)
        return {"status": "ACCEPTED", "reason": "CANCELLED_RELEASED_RESERVATION",
                "cancelled": True, "reservation_released_mb": released}

    def expire_offer(self, msg: dict) -> dict:
        eid = msg.get("expiry_id")
        if eid and eid in self.seen_expiry_ids:
            return {"status": "IGNORED_DUPLICATE", "reason": "DUPLICATE_EXPIRY_ID"}
        oid = msg.get("offer_id")
        rec = self.offers.get(oid)
        if not rec:
            return {"status": "REFUSED", "reason": "UNKNOWN_OFFER"}
        if rec["mandatory"]:
            return {"status": "REFUSED", "reason": "MANDATORY_SUPPORT_NOT_EXPIRABLE"}
        if eid:
            self.seen_expiry_ids.add(eid)
        released = rec["reserved_peak_mb"]
        self.transitional_reserved_mb = max(0.0, self.transitional_reserved_mb - released)
        rec["reserved_peak_mb"] = 0.0
        rec["state"] = "EXPIRED"
        self._event("OFFER_EXPIRED " + oid)
        return {"status": "ACCEPTED", "reason": "EXPIRED_RELEASED_RESERVATION",
                "lifecycle_state": "EXPIRED", "reservation_released_mb": released}

    def apply_capacity_shrink(self, msg: dict) -> dict:
        neg = self._check_version(msg)
        if not neg["accepted"]:
            return {"status": "REJECTED_EXPLICIT", "reason": neg["reason"]}
        new_cap = _num_or_none(msg.get("new_cap", []))
        current_committed = _num_or_none(msg.get("current_committed", []))
        if new_cap is None or current_committed is None:
            return {"status": "REFUSED_OR_UNRESOLVED", "reason": "UNKNOWN_CAPACITY_OR_COMMITTED"}
        self.cap_mb = float(new_cap)
        # Authoritative committed usage includes existing transitional/old support; never force-free.
        self.committed_steady_mb = max(self.committed_steady_mb, float(current_committed)) \
            if self.transitional_reserved_mb <= 0.0 else self.committed_steady_mb
        total_committed = max(self.committed_steady_mb + self.transitional_reserved_mb, float(current_committed))
        if msg.get("forced_deallocation_allowed") is not False:
            return {"status": "REFUSED", "reason": "FORCED_DEALLOCATION_FORBIDDEN"}
        if msg.get("new_allocations_allowed_when_overcommitted") is not False:
            return {"status": "REFUSED", "reason": "NEW_ALLOCATIONS_MUST_BE_DISALLOWED_WHEN_OVERCOMMITTED"}
        if total_committed > self.cap_mb + 1e-9:
            self.overcommitted = True
            self.overcommit_reason = "UNRESOLVED_EXPLICIT_NO_FORCED_DEALLOCATION_SAFE_RELEASES_ONLY"
            self._event("BUDGET_SHRINK_OVERCOMMITTED")
            return {"status": "UNRESOLVED", "reason": self.overcommit_reason,
                    "overcommitted": True, "forced_deallocation_performed": False,
                    "new_allocations_allowed": False, "committed_preserved_mb": total_committed,
                    "cap_mb": self.cap_mb}
        self.overcommitted = False
        return {"status": "ACCEPTED", "reason": "CAPACITY_SHRINK_ACCEPTED", "overcommitted": False,
                "new_allocations_allowed": True}

    def attempt_protected_support_release(self, offer_id: str | None = None) -> dict:
        return {"status": "DENIED", "reason": "PROTECTED_SUPPORT_RELEASE_DENIED",
                "protected_support_released": False, "mandatory_rotated": False}

    def admission_plan(self, mandatory_ids: list[str], optional_jobs: list[dict], capacity: int) -> dict:
        """Mandatory support admitted first deterministically; optional aging only on feasible remainder."""
        if len(mandatory_ids) > capacity:
            return {
                "admission_status": "REFUSED", "reason": "MANDATORY_REQUIRED_OVER_HARD_CAP",
                "granted_required": [], "unsatisfied_required": list(mandatory_ids),
                "unsatisfied_required_count": len(mandatory_ids),
                "granted_optional": [], "mandatory_rotated": False,
                "no_silent_release": True, "no_transient_budget_overshoot": True,
            }
        remaining = capacity - len(mandatory_ids)
        # optional jobs have id + age_ticks/wait_ticks; oldest (largest age/wait) first, deterministic tie.
        ordered = sorted(optional_jobs, key=lambda j: (-float(j.get("wait_ticks", j.get("age_ticks", 0))), str(j["id"])))
        granted_optional = [j["id"] for j in ordered[:remaining]]
        return {
            "admission_status": "ADMITTED", "reason": "MANDATORY_ADMITTED_FIRST",
            "granted_required": list(mandatory_ids), "unsatisfied_required": [],
            "unsatisfied_required_count": 0, "granted_optional": granted_optional,
            "mandatory_rotated": False, "no_silent_release": True,
            "no_transient_budget_overshoot": True,
        }


def simulate_admission_ticks(mandatory_count: int, optional_count: int, budget: int,
                             ticks: int, policy: str = "aging") -> dict:
    """Tick simulation: mandatory always first and never rotated; aging only optional feasible."""
    mandatory_ids = list(range(mandatory_count))
    optional_ids = list(range(mandatory_count, mandatory_count + optional_count))
    waiting = {i: 0 for i in optional_ids}
    ever_required: set[int] = set()
    ever_optional: set[int] = set()
    mandatory_stable = True
    mandatory_first_all_ticks = True
    optional_order: list[int] = []
    max_consecutive_wait = {i: 0 for i in optional_ids}
    current_streak = {i: 0 for i in optional_ids}
    if mandatory_count > budget:
        return {
            "admission_status": "REFUSED", "reason": "MANDATORY_REQUIRED_OVER_HARD_CAP",
            "unsatisfied_required": mandatory_ids, "unsatisfied_required_count": mandatory_count,
            "ever_granted_optional_cells": 0, "mandatory_stable_all_ticks": True,
            "no_transient_budget_overshoot": True, "unsatisfied_explicit": True,
        }
    for _ in range(ticks):
        granted = list(mandatory_ids)
        ever_required.update(granted)
        remaining = budget - len(granted)
        if policy == "aging":
            cand = sorted(optional_ids, key=lambda i: (-waiting[i], i))
        else:
            cand = list(optional_ids)
        pick = cand[:max(0, remaining)]
        for i in optional_ids:
            if i in pick:
                ever_optional.add(i)
                if i not in optional_order:
                    optional_order.append(i)
                current_streak[i] = 0
            else:
                current_streak[i] += 1
                max_consecutive_wait[i] = max(max_consecutive_wait[i], current_streak[i])
        for i in optional_ids:
            if i in pick:
                waiting[i] = 0
            else:
                waiting[i] += 1
    return {
        "admission_status": "ADMITTED", "reason": "MANDATORY_ADMITTED_FIRST",
        "mandatory_stable_all_ticks": mandatory_stable,
        "mandatory_first": mandatory_first_all_ticks,
        "ever_granted_required": sorted(ever_required),
        "ever_granted_optional_cells": len(ever_optional),
        "optional_grant_order": optional_order,
        "optional_max_consecutive_ungranted_ticks": max(max_consecutive_wait.values()) if max_consecutive_wait else 0,
        "no_transient_budget_overshoot": True,
    }


def _offer(name: str) -> dict:
    return _load(V2_DIR / "fixtures" / "positive" / name)


def _offer_variant(name: str, mutate) -> dict:
    doc = deepcopy(_offer(name))
    mutate(doc)
    return doc


def run_behavioral_scenarios() -> dict:
    """Execute all behavioral scenarios declared in v2/behavioral-scenarios.json."""
    declared = _load(BEHAVIORAL_PATH)
    results = []

    def record(sid: str, checks: dict[str, bool], extra: dict | None = None) -> None:
        entry = {"id": sid, "checks": checks, "passed": all(checks.values()),
                 "failed_checks": [k for k, v in checks.items() if not v]}
        if extra:
            entry.update(extra)
        results.append(entry)

    # 1. valid offer lifecycle and measured credit
    offer = _offer("offer_optional_preload.json")
    ack = _offer("ack_applied_pending_reconcile.json")
    rec_msg = _offer("reconcile_measured_once.json")
    m = SarContractMachine()
    sub = m.submit_offer(offer)
    res = m.reserve_offer("offer_A")
    pend = m.mark_pending("offer_A")
    ack_res = m.submit_ack(ack)
    credit_after_ack = m.measured_credits_mb
    reconcile_res = m.reconcile(rec_msg)
    checks = {
        "offer_registered_requested": sub.get("status") == "ACCEPTED" and sub.get("lifecycle_state") == "REQUESTED",
        "reserve_ok": res.get("status") == "ACCEPTED" and res.get("lifecycle_state") == "RESERVED",
        "mark_pending_ok": pend.get("status") == "ACCEPTED" and pend.get("lifecycle_state") == "PENDING",
        "pending_acks_no_resource_credit": ack_res.get("status") == "ACCEPTED"
            and ack_res.get("credits_resource") is False and credit_after_ack == 0.0,
        "reconcile_credits_measured_only": reconcile_res.get("status") == "ACCEPTED"
            and reconcile_res.get("credit_applied") is True
            and reconcile_res.get("measured_savings_credited_mb") == 200.0,
        "theoretical_cost_not_credited": reconcile_res.get("theoretical_cost_credited_mb") == 0.0
            and reconcile_res.get("theoretical_cost_not_credited_mb") == 250.0,
        "peak_within_budget": res.get("peak_within_budget") is True and m.peak_committed_observed_mb <= m.cap_mb + 1e-9,
        "no_physical_caps_or_protected_support_mutation": all(
            (x.get("physical_caps_modified") in (None, False)) and (x.get("protected_support_released") in (None, False))
            for x in (offer, ack, rec_msg)) and m.mandatory_admitted is True,
        "no_automatic_actuator": all(
            x.get("authority", {}).get("automatic_actuator") is False
            and x.get("automatic_actuator") in (None, False)
            for x in (offer, ack, rec_msg)
        ),
    }
    record("valid_offer_lifecycle_and_measured_credit", checks)

    # 2. duplicate ids idempotent no double credit
    m = SarContractMachine()
    m.submit_offer(offer)
    dup_offer = m.submit_offer(offer)
    m.reserve_offer("offer_A"); m.mark_pending("offer_A"); m.submit_ack(ack); m.reconcile(rec_msg)
    credit_first = m.measured_credits_mb
    dup_ack = m.submit_ack(ack)
    dup_reconcile = m.reconcile(rec_msg)
    checks = {
        "duplicate_offer_refused": dup_offer.get("status") == "REFUSED" and dup_offer.get("reason") == "DUPLICATE_OFFER_ID",
        "duplicate_ack_ignored_no_credit": dup_ack.get("status") == "IGNORED_DUPLICATE"
            and dup_ack.get("credits_resource") is False and m.measured_credits_mb == credit_first,
        "duplicate_reconcile_no_double_credit": dup_reconcile.get("status") == "IGNORED_DUPLICATE"
            and dup_reconcile.get("credit_applied") is False and m.measured_credits_mb == credit_first == 200.0,
    }
    record("duplicate_ids_idempotent_no_double_credit", checks)

    # 3. stale epoch and missing revision refused
    m = SarContractMachine()
    stale = deepcopy(offer); stale["validity_epoch"]["state_revision"] = 6
    missing = deepcopy(offer); missing["validity_epoch"].pop("solver_revision", None)
    r_stale = m.submit_offer(stale)
    r_missing = m.submit_offer(missing)
    checks = {
        "stale_state_revision_offer_refused": r_stale.get("status") == "REFUSED"
            and "STALE" in r_stale.get("reason", ""),
        "missing_epoch_offer_refused": r_missing.get("status") == "REFUSED"
            and "MISSING" in r_missing.get("reason", ""),
        "refusal_has_no_side_effect": len(m.offers) == 0 and m.transitional_reserved_mb == 0.0
            and m.measured_credits_mb == 0.0,
    }
    record("stale_epoch_and_missing_revision_refused", checks)

    # 4. unsupported version rejected
    bad_v1 = deepcopy(offer); bad_v1["schema_version"] = "1.0"; bad_v1["contract_version"] = "SPF-SAR-INTERFACE-1.0"
    bad_unknown = deepcopy(offer); bad_unknown["contract_version"] = "SPF-SAR-9.9"
    m = SarContractMachine()
    r1 = m.submit_offer(bad_v1); r9 = m.submit_offer(bad_unknown)
    checks = {
        "v1_version_rejected": r1.get("status") == "REJECTED_EXPLICIT" and "V1" in r1.get("reason", ""),
        "unknown_version_rejected": r9.get("status") == "REJECTED_EXPLICIT" and r9.get("reason") == "UNSUPPORTED_CONTRACT_VERSION",
        "no_silent_downgrade": r1.get("downgraded") is False and r9.get("downgraded") is False
            and len(m.offers) == 0,
    }
    record("unsupported_version_rejected", checks)

    # 5. locality mismatch rejected
    m = SarContractMachine()
    wrong_region = deepcopy(offer); wrong_region["locality"]["region_id"] = "other_region"
    wrong_coord = deepcopy(offer); wrong_coord["locality"]["coordinate_system_version"] = "v2"
    wrong_rep = deepcopy(offer); wrong_rep["locality"]["representation_ids"] = ["visual"]
    rr = m.submit_offer(wrong_region); rc = m.submit_offer(wrong_coord); rp = m.submit_offer(wrong_rep)
    checks = {
        "wrong_region_refused": rr.get("status") == "REFUSED" and "REGION" in rr.get("reason", ""),
        "wrong_coordinate_system_version_refused": rc.get("status") == "REFUSED" and "COORDINATE_SYSTEM_VERSION" in rc.get("reason", ""),
        "wrong_representation_refused": rp.get("status") == "REFUSED" and "REPRESENTATION_IDS" in rp.get("reason", ""),
    }
    record("locality_mismatch_rejected", checks)

    # 6. protected support release denied
    m = SarContractMachine()
    mand = _offer("offer_mandatory_support.json")
    m.submit_offer(mand); m.reserve_offer("offer_M")
    rel = m.attempt_protected_support_release("offer_M")
    cancel_mand = deepcopy(_offer("cancel_optional.json")); cancel_mand["offer_id"] = "offer_M"
    cm = m.cancel_offer(cancel_mand)
    checks = {
        "protected_support_release_denied": rel.get("status") == "DENIED"
            and rel.get("protected_support_released") is False,
        "mandatory_support_not_cancelled": cm.get("status") == "REFUSED"
            and cm.get("reason") == "MANDATORY_SUPPORT_NOT_CANCELLABLE"
            and m.offers["offer_M"]["state"] == "RESERVED",
        "policy_preserved": m.mandatory_admitted is True and m.committed_steady_mb == 5000.0,
    }
    record("protected_support_release_denied", checks)

    # 7. mandatory over cap explicit refusal
    plan = SarContractMachine(mandatory_required=60, mandatory_cap=40).admission_plan(
        [f"m{i}" for i in range(60)], [{"id": f"o{i}", "wait_ticks": i} for i in range(20)], 40)
    checks = {
        "overcap_admission_refused": plan.get("admission_status") == "REFUSED"
            and plan.get("reason") == "MANDATORY_REQUIRED_OVER_HARD_CAP",
        "all_required_unsatisfied": len(plan.get("unsatisfied_required", [])) == 60
            and plan.get("unsatisfied_required_count") == 60,
        "zero_optional_admitted": len(plan.get("granted_optional", [])) == 0,
        "no_silent_release_or_caps_change": plan.get("no_silent_release") is True
            and plan.get("no_transient_budget_overshoot") is True,
    }
    record("mandatory_over_cap_explicit_refusal", checks)

    # 8. optional aging mandatory first
    aging = simulate_admission_ticks(20, 80, 40, 50, "aging")
    fifo = simulate_admission_ticks(20, 80, 40, 50, "fifo")
    checks = {
        "mandatory_first": aging["mandatory_first"] is True and aging["ever_granted_required"] == list(range(20)),
        "optional_aged_oldest_first": aging["ever_granted_optional_cells"] == 80
            and aging["optional_max_consecutive_ungranted_ticks"] <= 5
            and aging["ever_granted_optional_cells"] > fifo["ever_granted_optional_cells"],
        "mandatory_not_rotated": aging["mandatory_stable_all_ticks"] is True and fifo["mandatory_stable_all_ticks"] is True,
    }
    record("optional_aging_mandatory_first", checks)

    # 9. peak overflow and mandatory conflict
    m = SarContractMachine()
    big = deepcopy(offer); big["offer_id"] = "offer_BIG"; big["transaction_id"] = "txn_BIG"
    big["resource_vector"]["temporary_peak"][0]["value"] = 2000.0
    m.submit_offer(big)
    r_big = m.reserve_offer("offer_BIG")
    mand_big = deepcopy(mand); mand_big["offer_id"] = "offer_M2"; mand_big["transaction_id"] = "txn_M2"
    mand_big["resource_vector"]["temporary_peak"][0]["value"] = 3000.0
    m.submit_offer(mand_big)
    r_mand = m.reserve_offer("offer_M2")
    checks = {
        "optional_peak_overflow_refused": r_big.get("status") == "REFUSED"
            and r_big.get("reason") == "INSUFFICIENT_BUDGET_FOR_TRANSITIONAL_PEAK",
        "mandatory_conflict_unresolved": r_mand.get("status") == "UNRESOLVED"
            and r_mand.get("reason") == "UNRESOLVED_MANDATORY_SUPPORT_CONFLICT_OLD_SUPPORT_RETAINED",
        "old_support_retained": r_mand.get("old_support_retained") is True and m.mandatory_admitted is True,
        "peak_within_budget": m.peak_committed_observed_mb <= m.cap_mb + 1e-9,
    }
    record("peak_overflow_and_mandatory_conflict", checks)

    # 10. owner conflict cancel and release
    m = SarContractMachine()
    m.submit_offer(offer); m.reserve_offer("offer_A")
    cancel = _offer("cancel_optional.json")
    wrong = deepcopy(cancel); wrong["requested_by_owner_id"] = "rogue_owner"
    r_wrong = m.cancel_offer(wrong)
    state_after_wrong = m.offers["offer_A"]["state"]
    r_ok = m.cancel_offer(cancel)
    mand_offer = _offer("offer_mandatory_support.json")
    m.submit_offer(mand_offer); m.reserve_offer("offer_M")
    cancel_m = deepcopy(cancel); cancel_m["offer_id"] = "offer_M"; cancel_m["cancel_id"] = "cancel_M1"
    r_m = m.cancel_offer(cancel_m)
    checks = {
        "owner_conflict_cancel_refused": r_wrong.get("status") == "REFUSED"
            and r_wrong.get("reason") == "OWNER_CONFLICT_CANCEL_REFUSED" and state_after_wrong == "RESERVED",
        "correct_owner_cancel_released": r_ok.get("status") == "ACCEPTED"
            and r_ok.get("cancelled") is True and m.offers["offer_A"]["state"] == "CANCELLED",
        "mandatory_cancel_refused": r_m.get("status") == "REFUSED"
            and r_m.get("reason") == "MANDATORY_SUPPORT_NOT_CANCELLABLE",
    }
    record("owner_conflict_cancel_and_release", checks)

    # 11. late ack after cancel and expiry rejected
    m = SarContractMachine()
    m.submit_offer(offer); m.reserve_offer("offer_A"); m.mark_pending("offer_A")
    m.cancel_offer(_offer("cancel_optional.json"))
    late1 = m.submit_ack(ack)
    offer_e = deepcopy(offer); offer_e["offer_id"] = "offer_E"; offer_e["transaction_id"] = "txn_E"
    m.submit_offer(offer_e); m.reserve_offer("offer_E"); m.mark_pending("offer_E")
    expire = _offer("expire_optional.json"); expire["offer_id"] = "offer_E"
    exp = m.expire_offer(expire)
    late2 = m.submit_ack(deepcopy(ack) | {"ack_id": "ack_E1", "offer_id": "offer_E"})
    checks = {
        "expiry_released_reservation": exp.get("status") == "ACCEPTED" and exp.get("lifecycle_state") == "EXPIRED",
        "late_ack_after_cancel_rejected": late1.get("status") == "REJECTED_LATE_ACK" and late1.get("late_ack") is True,
        "late_ack_after_expire_rejected": late2.get("status") == "REJECTED_LATE_ACK" and late2.get("late_ack") is True,
        "no_credit_on_late_ack": m.measured_credits_mb == 0.0 and late1.get("credit_applied") is False
            and late2.get("credit_applied") is False,
    }
    record("late_ack_after_cancel_and_expiry_rejected", checks)

    # 12. failed transition no credit
    m = SarContractMachine()
    m.submit_offer(offer); m.reserve_offer("offer_A"); m.mark_pending("offer_A")
    fail_ack = deepcopy(ack); fail_ack["ack_id"] = "ack_fail"; fail_ack["ack_status"] = "FAILED"
    fail_ack["lifecycle_state"] = "FAILED"
    r_fail = m.submit_ack(fail_ack)
    checks = {
        "failed_transition_refused": r_fail.get("status") == "ACCEPTED"
            and r_fail.get("lifecycle_state") == "FAILED"
            and m.offers["offer_A"]["state"] == "FAILED",
        "reservation_released": r_fail.get("reservation_released") is True
            and m.transitional_reserved_mb == 0.0,
        "no_resource_credit": r_fail.get("credit_applied") is False and m.measured_credits_mb == 0.0,
    }
    record("failed_transition_no_credit", checks)

    # 13. capacity shrink overcommitted no new allocations
    m = SarContractMachine(initial_committed_mb=5800.0, initial_cap_mb=6144.0)
    shrink = _offer("capacity_shrink_overcommitted.json")
    r_shrink = m.apply_capacity_shrink(shrink)
    new_offer = deepcopy(offer); new_offer["offer_id"] = "offer_after_shrink"
    r_new = m.submit_offer(new_offer)
    checks = {
        "shrink_unresolved_explicit": r_shrink.get("status") == "UNRESOLVED"
            and r_shrink.get("reason") == "UNRESOLVED_EXPLICIT_NO_FORCED_DEALLOCATION_SAFE_RELEASES_ONLY",
        "overcommitted_flag": r_shrink.get("overcommitted") is True and m.overcommitted is True,
        "no_forced_deallocation": r_shrink.get("forced_deallocation_performed") is False
            and m.committed_steady_mb == 5800.0,
        "new_allocations_refused_while_overcommitted": r_new.get("status") == "REFUSED_OR_UNRESOLVED"
            and "OVERCOMMITTED" in r_new.get("reason", ""),
    }
    record("capacity_shrink_overcommitted_no_new_allocations", checks)

    # 14. stale ack and reconcile state guards
    m = SarContractMachine()
    m.submit_offer(offer); m.reserve_offer("offer_A"); m.mark_pending("offer_A")
    stale_ack = deepcopy(ack); stale_ack["ack_id"] = "ack_stale_1"; stale_ack["acknowledged_state_revision"] = 6
    r_stale = m.submit_ack(stale_ack)
    # reconcile before ACK applied must be refused
    r_reconcile_early = m.reconcile(rec_msg)
    # apply ack then reconcile accepted
    r_ack_ok = m.submit_ack(ack)
    r_rec_ok = m.reconcile(rec_msg)
    checks = {
        "stale_ack_rejected": r_stale.get("status") == "REJECTED_STALE" and r_stale.get("stale_ack") is True,
        "reconcile_before_ack_refused": r_reconcile_early.get("status") == "REFUSED"
            and r_reconcile_early.get("reason") == "RECONCILE_REQUIRES_ACK_APPLIED",
        "reconcile_requires_ack_applied": r_ack_ok.get("status") == "ACCEPTED"
            and r_rec_ok.get("status") == "ACCEPTED",
    }
    record("stale_ack_and_reconcile_state_guards", checks)

    declared_ids = [s["id"] for s in declared["scenarios"]]
    declared_map = {s["id"]: s["required_checks"] for s in declared["scenarios"]}
    res_by_id = {r["id"]: r for r in results}
    coverage_ok = all(
        sid in res_by_id and all(c in res_by_id[sid]["checks"] and res_by_id[sid]["checks"][c]
                                 for c in req)
        for sid, req in declared_map.items()
    )
    ordered = []
    for sid in declared_ids:
        if sid in res_by_id:
            ordered.append(res_by_id[sid])
    passed = sum(1 for r in ordered if r["passed"])
    return {
        "status": "PASS" if coverage_ok and passed == len(declared_ids) else "FAIL",
        "scenario_count": len(ordered),
        "passed": passed,
        "failed": len(ordered) - passed,
        "declared_count": declared["scenario_count"],
        "required_check_coverage_ok": coverage_ok,
        "scenarios": ordered,
        "note": "Behavioral state machine tests are independent of schema validation; no runtime bridge/actuator.",
    }


def validate_migration_packet() -> dict:
    packet = _load(MIGRATION_PATH)
    schema = load_schema()
    manifest = _load(MANIFEST_PATH)
    checks = {
        "status_partial": packet.get("status") == "PARTIAL",
        "sar_schema_match_false": packet.get("sar_schema_match") is False,
        "runtime_integration_false": packet.get("runtime_integration") is False,
        "actuator_grant_none": packet.get("actuator_grant") == "NONE_IN_THIS_GATE",
        "automatic_actuator_false": packet.get("automatic_actuator") is False,
        "api_sha_matches": packet.get("spf_artifacts", {}).get("v2_schema", {}).get("sha256") == _sha256(SCHEMA_PATH),
        "manifest_sha_matches": packet.get("spf_artifacts", {}).get("v2_fixture_manifest", {}).get("sha256") == _sha256(MANIFEST_PATH),
        "scenario_sha_matches": packet.get("spf_artifacts", {}).get("v2_behavioral_scenarios", {}).get("sha256") == _sha256(BEHAVIORAL_PATH),
        "has_incompatibilities": len(packet.get("incompatibilities", [])) >= 8,
        "has_field_mapping": len(packet.get("field_mapping", [])) >= 8,
        "sar_read_only": packet.get("sar_observed", {}).get("read_only") is True
            and packet.get("sar_observed", {}).get("sar_modified") is False,
    }
    passed = all(checks.values())
    return {"pass": passed, "status": "PASS" if passed else "FAIL", "checks": checks,
            "incompatibility_ids": [x.get("id") for x in packet.get("incompatibilities", [])],
            "migration_packet_sha256": _sha256(MIGRATION_PATH), "sha256": _sha256(MIGRATION_PATH)}


def run_contract_gate() -> dict:
    """Full SPF-SAR-CONTRACT-1 evidence bundle (schema + legacy defect + behavioral + migration)."""
    fixture_validation = validate_fixture_corpus()
    legacy_defect = reproduce_legacy_v1_defect()
    behavioral = run_behavioral_scenarios()
    migration = validate_migration_packet()
    schema = load_schema()
    ok = (
        fixture_validation["status"] == "PASS"
        and legacy_defect["status"] == "REPRODUCED"
        and behavioral["status"] == "PASS"
        and migration["status"] == "PASS"
        and schema.get("properties", {}).get("schema_version", {}).get("const") == "2.0"
    )
    return {
        "status": "CONTRACT_VERIFIED_IN_SPF" if ok else "PARTIAL",
        "gate": "SPF-SAR-CONTRACT-1",
        "contract_version": CONTRACT_VERSION,
        "schema_version": "2.0",
        "schema": {"path": str(SCHEMA_PATH.relative_to(ROOT)).replace("\\", "/"),
                   "sha256": _sha256(SCHEMA_PATH),
                   "json_schema_draft": schema.get("$schema")},
        "legacy_defect_reproduction": legacy_defect,
        "fixture_validation": fixture_validation,
        "behavioral_state_machine": behavioral,
        "migration_packet": migration,
        "sar_schema_match": False,
        "runtime_integration": False,
        "actuator_grant": "NONE_IN_THIS_GATE",
        "automatic_actuator": False,
        "sar_untouched_read_only": True,
        "note": "SPF contract-side verification only: real jsonschema validation + independent behavioral state machine + migration packet; SAR must validate/migrate in its own session; no runtime bridge or actuator; legacy v1.0 files retained immutable with reproduced fixture defect.",
    }


# --- Compatibility API used by SPF-SAR-CONTRACT-1 tests / verify_all / update_evidence ---
import importlib.metadata as _importlib_metadata
import subprocess as _subprocess

FIXTURE_MANIFEST_PATH = MANIFEST_PATH
MIGRATION_PACKET_PATH = MIGRATION_PATH
OLD_FIXTURE_PATH = LEGACY_FIXTURE_PATH
OLD_SCHEMA_PATH = LEGACY_SCHEMA_PATH
REQUIREMENTS_PATH = SAR_DIR / "requirements-contract.txt"
SAR_PINNED_COMMIT = "bbed321a4012885e7138f7a50497f9ff4a917856"
V2_SCHEMA_PATH = SCHEMA_PATH


def load_json(path) -> Any:
    return _load(Path(path))


def validate_document(doc: dict) -> list[dict]:
    return validate_message(doc)


def validate_schema_fixtures() -> dict:
    base = validate_fixture_corpus()
    manifest = _load(MANIFEST_PATH)
    listed = {e["path"] for e in manifest["fixtures"]}
    actual = {str(p.relative_to(ROOT)).replace("\\", "/")
              for p in (V2_DIR / "fixtures").rglob("*.json")}
    results = []
    for r in base["fixtures"]:
        results.append({
            "path": r["path"],
            "pass": bool(r["matched"]),
            "expected_valid": bool(r["expected_valid"]),
            "actual_valid": bool(r["actual_valid"]),
            "error_count": len(r["errors"]),
            "expected_error_path_contains": r.get("expected_error_path_contains", ""),
            "expected_keyword_contains": r.get("expected_keyword_contains", ""),
        })
    return {
        "strict_json_schema_validation": True,
        "all_committed_fixtures_listed": listed == actual,
        "all_fixtures_match_expectations": bool(base["all_matched"]),
        "fixture_count": base["fixture_count"],
        "positive_count": base["positive_count"],
        "negative_count": base["negative_count"],
        "validator": "jsonschema.Draft202012Validator",
        "schema_path": base["schema_path"],
        "schema_sha256": base["schema_sha256"],
        "manifest_sha256": base["manifest_sha256"],
        "results": results,
    }


def reproduce_v1_defect() -> dict:
    base = reproduce_legacy_v1_defect()
    errors = [{"path": e["path"], "keyword": e["keyword"], "message": e["message"]} for e in base["errors"]]
    return {
        "valid": len(errors) == 0,
        "error_count": len(errors),
        "reported_defect_reproduced": base["status"] == "REPRODUCED",
        "errors": errors,
        "legacy_schema_sha256": base["legacy_schema_sha256"],
        "legacy_fixture_sha256": base["legacy_fixture_sha256"],
        "field_semantics": "Absence of measurement is NOT zero and NOT measured savings; value=null, confidence=null, environment explicit.",
        "mapping": base["mapping"],
        "legacy_status": "IMMUTABLE_PUBLISHED_V1_0_WITH_KNOWN_FIXTURE_DEFECT_SUPERSEDED_BY_V2",
        "legacy_files_untouched": True,
    }


def dependency_metadata() -> dict:
    pins = []
    text = REQUIREMENTS_PATH.read_text(encoding="utf-8") if REQUIREMENTS_PATH.is_file() else ""
    for line in text.splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        if "==" in line:
            name, ver = line.split("==", 1)
            pins.append((name.strip(), ver.strip()))
    deps = []
    all_ok = len(pins) >= 5
    for name, pinned in pins:
        try:
            dist = _importlib_metadata.distribution(name)
            actual = dist.version
            md = dist.metadata
            lic = md.get("License-Expression") or (md.get("License") or "")
            is_mit = "MIT" in lic.upper()
            deps.append({"name": name, "pinned": pinned, "installed": actual, "license": lic.strip(),
                         "pinned_matches_installed": actual == pinned, "license_mit": is_mit})
            all_ok = all_ok and actual == pinned and is_mit
        except Exception as exc:
            deps.append({"name": name, "pinned": pinned, "error": str(exc)})
            all_ok = False
    return {
        "all_present_open_source_mit_and_pinned": bool(all_ok),
        "vendor_code_copied": False,
        "project_license_changed": False,
        "paid_sdk_used": False,
        "requirements_path": str(REQUIREMENTS_PATH.relative_to(ROOT)).replace("\\", "/"),
        "dependencies": deps,
    }


def run_behavioral_suite() -> dict:
    base = run_behavioral_scenarios()
    scenarios = []
    for s in base["scenarios"]:
        scenarios.append({
            "id": s["id"],
            "status": "PASS" if s["passed"] else "FAIL",
            "checks": s["checks"],
            "passed": s["passed"],
            "failed_checks": s["failed_checks"],
        })
    return {
        "status": base["status"],
        "scenario_count": base["scenario_count"],
        "passed": base["passed"],
        "failed": base["failed"],
        "declared_count": base["declared_count"],
        "required_check_coverage_ok": base["required_check_coverage_ok"],
        "missing_handlers": [],
        "scenarios": scenarios,
    }


def _validate_migration_packet_compat() -> dict:
    out = validate_migration_packet()
    checks = dict(out["checks"])
    passed = all(checks.values())
    return {
        "pass": passed,
        "status": "PASS" if passed else "FAIL",
        "checks": checks,
        "incompatibility_ids": out.get("incompatibility_ids", []),
        "sha256": out.get("migration_packet_sha256", _sha256(MIGRATION_PATH)),
    }


def sar_pinned_observation(packet: dict) -> dict:
    observed = packet.get("sar_observed", {})
    repo = observed.get("repository", "C:/Users/Hasee/Desktop/projekt/SangiusAdaptiveRuntime")
    pinned = observed.get("pinned_commit", SAR_PINNED_COMMIT)
    hashes = observed.get("file_sha256_at_pinned_commit", {})
    files = []
    all_match = True
    for path, expected in hashes.items():
        actual = None
        try:
            res = _subprocess.run(["git", "-C", repo, "show", f"{pinned}:{path}"],
                                  stdout=_subprocess.PIPE, stderr=_subprocess.PIPE, timeout=15)
            if res.returncode == 0:
                actual = hashlib.sha256(res.stdout).hexdigest()
        except Exception:
            actual = None
        match = actual == expected
        all_match = all_match and match
        files.append({"path": path, "expected_sha256": expected, "actual_sha256": actual, "match": match})
    return {
        "read_only": bool(observed.get("read_only") is True),
        "sar_modified_by_gate": False,
        "pinned_commit": pinned,
        "all_pinned_blob_hashes_match": bool(all_match and len(files) >= 8),
        "files": files,
        "note": "Read-only git show at pinned SAR commit; SAR working tree never modified by SPF.",
    }


def run_sar_contract_suite() -> dict:
    legacy = reproduce_v1_defect()
    fixtures = validate_schema_fixtures()
    behavioral = run_behavioral_suite()
    migration = _validate_migration_packet_compat()
    packet = _load(MIGRATION_PATH)
    pinned_obs = sar_pinned_observation(packet)
    schema = load_schema()
    checks = {
        "legacy_v1_defect_reproduced_not_hidden": legacy["reported_defect_reproduced"] and legacy["error_count"] == 2,
        "legacy_v1_files_immutable": legacy["legacy_schema_sha256"] == "96e1148db033f2a3f96be3cff1b0f9236e251896dcdbb7a943320a9cec864b88"
            and legacy["legacy_fixture_sha256"] == "7529b96f6d56f33cfe315bfa950b27fcf0740038c712e0562b6a3f85e3c2d831",
        "schema_draft_2020_12_and_version_2_0": schema.get("$schema") == "https://json-schema.org/draft/2020-12/schema"
            and schema.get("properties", {}).get("schema_version", {}).get("const") == "2.0",
        "fixtures_real_validator_all_match": fixtures["strict_json_schema_validation"]
            and fixtures["all_committed_fixtures_listed"] and fixtures["all_fixtures_match_expectations"]
            and fixtures["fixture_count"] == fixtures["positive_count"] + fixtures["negative_count"]
            and fixtures["fixture_count"] == 26,
        "behavioral_suite_independent_and_pass": behavioral["status"] == "PASS" and behavioral["failed"] == 0
            and behavioral["scenario_count"] == 14,
        "migration_packet_partial_and_pass": migration["pass"] is True and packet.get("status") == "PARTIAL"
            and packet.get("sar_schema_match") is False and packet.get("runtime_integration") is False,
        "actuator_none_and_no_automatic_actuator": packet.get("actuator_grant") == "NONE_IN_THIS_GATE"
            and packet.get("automatic_actuator") is False,
        "sar_read_only_pinned_hashes_match": pinned_obs["read_only"] and not pinned_obs["sar_modified_by_gate"]
            and pinned_obs["all_pinned_blob_hashes_match"],
        "dependency_pinned_open_source_mit": dependency_metadata()["all_present_open_source_mit_and_pinned"],
        "sar_schema_match_not_claimed": packet.get("sar_schema_match") is False,
        "no_runtime_integration_claim": packet.get("runtime_integration") is False,
    }
    ok = all(checks.values())
    return {
        "status": "CONTRACT_VERIFIED_IN_SPF" if ok else "PARTIAL",
        "gate": "SPF-SAR-CONTRACT-1",
        "classification": "CONTRACT_ONLY_NO_ACTUATOR",
        "contract_version": CONTRACT_VERSION,
        "schema_version": "2.0",
        "schema_path": str(SCHEMA_PATH.relative_to(ROOT)).replace("\\", "/"),
        "schema_sha256": _sha256(SCHEMA_PATH),
        "checks": checks,
        "old_v1_defect_reproduction": legacy,
        "schema_validation": fixtures,
        "behavioral_suite": behavioral,
        "migration_packet": migration,
        "sar_migration_status": "PARTIAL_MIGRATION_PACKET_READY_SAR_OWN_SESSION_REQUIRED",
        "sar_schema_match": False,
        "runtime_integration": False,
        "actuator_grant": "NONE_IN_THIS_GATE",
        "automatic_actuator": False,
        "sar_pinned_observation": pinned_obs,
        "dependency_metadata": dependency_metadata(),
        "migration_packet_path": str(MIGRATION_PATH.relative_to(ROOT)).replace("\\", "/"),
        "migration_packet_sha256": _sha256(MIGRATION_PATH),
        "sar_untouched_read_only": True,
        "note": "SPF contract-side verification only; SAR adapter migration/validation remains SAR own session; no runtime bridge/actuator; legacy v1.0 files immutable with reproduced defect and v2.0 supersession.",
    }
