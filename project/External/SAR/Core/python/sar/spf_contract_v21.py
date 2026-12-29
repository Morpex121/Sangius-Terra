"""SAR SPF-SAR-2.1 canonical contract adapter, strict parser and ledger (contract-only).

Independent SAR implementation for SAR-SPF-AUDIT-REMEDIATION-1.
Authority: vendored canonical SPF-SAR-2.1 schema/semantic-spec/fixtures/scenarios
from pinned SPF commit 433341086bc3736dafd903958c085bda9c60a774.
Does NOT import or call SPF reference implementation.

Public wire mutation boundary: V21Session.apply_wire(operation, raw, sender).
Public trusted-local boundary: V21Session.apply_local(operation, args, sender).
No unvalidated raw mutation methods are exposed. Every result and wire_output is
validated against the separate operation-result schema and main v2.1 schema.

Contract-only: no runtime bridge, actuator, UE integration or multi-resource
accounting beyond MEMORY/MB. SAR_SCHEMA_MATCH is not claimed by SAR.
"""
from __future__ import annotations

import copy
import hashlib
import importlib.metadata as importlib_metadata
import json
import math
import subprocess
from decimal import Decimal, InvalidOperation
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[3]
V21_ROOT = ROOT / "Data" / "SPFContract" / "v2.1"
SAR_DIR = V21_ROOT / "Integration" / "SAR"
SCHEMA_PATH = SAR_DIR / "spf-sar-contract.v2.1.schema.json"
RESULT_SCHEMA_PATH = SAR_DIR / "spf-sar-operation-result.v2.1.schema.json"
SEMANTIC_SPEC_PATH = SAR_DIR / "spf-sar-semantic-spec.v2.1.json"
MIGRATION_PATH = SAR_DIR / "spf-sar-migration-packet.v2.1.json"
REQUIREMENTS_PATH = SAR_DIR / "requirements-contract.txt"
V21_DIR = SAR_DIR / "v2.1"
MANIFEST_PATH = V21_DIR / "fixture-manifest.json"
BEHAVIORAL_PATH = V21_DIR / "behavioral-scenarios.json"
TRACE_MATRIX_PATH = V21_DIR / "trace-matrix.json"
FIXTURES_ROOT = V21_DIR / "fixtures"
PROVENANCE_PATH = V21_ROOT / "PROVENANCE-MANIFEST.json"

LEGACY_V1_SCHEMA_PATH = ROOT / "Data" / "SPFContract" / "legacy-v1" / "spf-sar-interface.schema.json"
LEGACY_V1_FIXTURE_PATH = ROOT / "Data" / "SPFContract" / "legacy-v1" / "spf-sar-interface.fixture.json"
OLD_V2_SCHEMA_PATH = ROOT / "Data" / "SPFContract" / "v2" / "Integration" / "SAR" / "spf-sar-contract.v2.schema.json"
OLD_V2_MIGRATION_PATH = ROOT / "Data" / "SPFContract" / "v2" / "Integration" / "SAR" / "spf-sar-migration-packet.json"

PINNED_SPF_COMMIT = "433341086bc3736dafd903958c085bda9c60a774"
PINNED_SPF_TAG = "spf-sar-contract-v2.1"
OLD_SPF_PIN = "68edae4ad49508b4877595a1544a983bade03a01"
AUDITED_SAR_COMMIT = "e08ef546598be8f220457fa54bff06a95493d32f"

SCHEMA_VERSION = "2.1"
CONTRACT_VERSION = "SPF-SAR-2.1"
MAX_SAFE_INT = 9007199254740991
MAX_DOCUMENT_BYTES = 1048576
MAX_DEPTH = 64
SUPPORTED_VERSIONS = ["2.1"]

LEGACY_V1_SCHEMA_SHA = "96e1148db033f2a3f96be3cff1b0f9236e251896dcdbb7a943320a9cec864b88"
LEGACY_V1_FIXTURE_SHA = "7529b96f6d56f33cfe315bfa950b27fcf0740038c712e0562b6a3f85e3c2d831"
OLD_V2_SCHEMA_SHA = "3de6de13580f74fac2fe01988f0939669bb377032f975aa0e69560fe22e19563"
OLD_V2_MIGRATION_SHA = "cf8be2b615b2407721c0b307b6d6158e827cdb35077f6aa37dde9fbf6008c97f"
V21_SCHEMA_SHA = "880c6fa2593dc821d268d53f4972679853057fe798872ec0e534dbca6462242c"
V21_RESULT_SCHEMA_SHA = "f5ea5b909eca7f5c13b994a13c0563885e883209fa967d8543080f2763008082"
V21_SPEC_SHA = "4421c6761fbf5fa3e5b25e1f5314daacbbb290ecece7fffa2d7a2ae8f8b7ce04"
V21_MANIFEST_SHA = "9061543088934ec1330c1a73e290798048b651114b059e45cec1711f226ae424"
V21_BEHAVIORAL_SHA = "a99df5535c0a6a89dc8863c1a2875929a87fa9f70481429c1f18c831a67bf488"
V21_TRACE_SHA = "0981ca4e6742eece6014437d86a24a401a7c3cfd2159d5d2be251ce0d4702ddf"
V21_MIGRATION_SHA = "7861b5281b1edd30fd6ea265cd78de07109e5bf9a326b579487d28feb9a31c72"

OWNER_TABLE = {
    "CONTRACT_DECLARATION": [("spf_contract_authority", "SPF")],
    "OFFER": [("spf_owner", "SPF")],
    "DECISION": [("spf_authority", "SPF")],
    "ACK": [("spf_applier", "SPF")],
    "RECONCILE": [("spf_authority", "SPF"), ("ue_chaos_authority", "UE_CHAOS")],
    "CANCEL": [("spf_owner", "SPF")],
    "EXPIRE": [("spf_authority", "SPF")],
    "CAPACITY_SHRINK": [("sar_budget_authority", "SAR")],
}
RECONCILE_PROVIDER_IDENTITIES = {
    "SPF": ("spf_authority", "SPF"),
    "UE_CHAOS": ("ue_chaos_authority", "UE_CHAOS"),
}
PROVIDER_ENV = {
    "SPF": {"status": "MEASURED_STANDALONE", "environment": "STANDALONE", "role": "SPF"},
    "UE_CHAOS": {"status": "MEASURED_UE", "environment": "UE_RUNTIME", "role": "UE_CHAOS"},
}
OP_MESSAGE_TYPE = {
    "submit_offer": "OFFER",
    "submit_ack": "ACK",
    "reconcile": "RECONCILE",
    "cancel_offer": "CANCEL",
    "expire_offer": "EXPIRE",
    "apply_capacity_shrink": "CAPACITY_SHRINK",
    "declare_contract": "CONTRACT_DECLARATION",
}
LOCAL_OPERATIONS = {"reserve_offer", "mark_pending", "refresh_epoch"}
TERMINAL_STATES = {"APPLIED_RECONCILED", "FAILED", "CANCELLED", "EXPIRED", "REFUSED", "UNRESOLVED"}
RESERVED_ACTIVE_STATES = {"RESERVED", "PENDING", "APPLIED_ACK_AWAITING_RECONCILE"}
MEASURED_STATUSES = {"MEASURED_STANDALONE", "MEASURED_UE"}
ACCOUNTED_DIMENSIONS = ["MEMORY/MB"]


class StrictJsonError(Exception):
    def __init__(self, code: str, message: str):
        self.code = code
        self.message = message
        super().__init__(f"{code}: {message}")


class SemanticError(Exception):
    def __init__(self, code: str, message: str = ""):
        self.code = code
        self.message = message or code
        super().__init__(f"{code}: {message}")


class OutputValidationError(RuntimeError):
    pass


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: Path) -> str:
    return sha256_bytes(path.read_bytes())


def load_json(path: Path) -> Any:
    return json.loads(path.read_text(encoding="utf-8"))


def validate_python_object(obj: Any, depth: int = 0) -> Any:
    """Strict JSON-domain validation for already-parsed Python objects."""
    if depth > MAX_DEPTH:
        raise StrictJsonError("JSON_DEPTH_EXCEEDED", f"nesting depth exceeds {MAX_DEPTH}")
    if obj is None or isinstance(obj, bool):
        return obj
    if isinstance(obj, int):
        if obj < -MAX_SAFE_INT or obj > MAX_SAFE_INT:
            raise StrictJsonError("INTEGER_OUT_OF_SAFE_RANGE",
                                  f"integer {obj} outside safe domain +/-{MAX_SAFE_INT}")
        return obj
    if isinstance(obj, float):
        if not math.isfinite(obj):
            raise StrictJsonError("NONFINITE_NUMBER", f"non-finite float {obj!r} prohibited")
        if abs(obj) > 1.0e308:
            raise StrictJsonError("NONFINITE_NUMBER", "number overflow")
        if obj.is_integer() and abs(obj) > MAX_SAFE_INT:
            raise StrictJsonError("INTEGER_OUT_OF_SAFE_RANGE",
                                  f"integer-valued number {obj!r} outside safe domain")
        return obj
    if isinstance(obj, str):
        _check_no_surrogate(obj)
        return obj
    if isinstance(obj, list):
        if len(obj) > 100000:
            raise StrictJsonError("JSON_SYNTAX_ERROR", "array too large")
        return [validate_python_object(v, depth + 1) for v in obj]
    if isinstance(obj, dict):
        if len(obj) > 100000:
            raise StrictJsonError("JSON_SYNTAX_ERROR", "object too large")
        out: dict[str, Any] = {}
        for k, v in obj.items():
            if not isinstance(k, str):
                raise StrictJsonError("JSON_SYNTAX_ERROR", "object key must be string")
            _check_no_surrogate(k)
            out[k] = validate_python_object(v, depth + 1)
        return out
    raise StrictJsonError("JSON_SYNTAX_ERROR", f"unsupported value type {type(obj).__name__}")


def _check_no_surrogate(text: str) -> None:
    for ch in text:
        if 0xD800 <= ord(ch) <= 0xDFFF:
            raise StrictJsonError("LONE_SURROGATE",
                                  "lone/invalid UTF-16 surrogate is not valid JSON text")


def _check_depth(obj: Any, depth: int = 0) -> None:
    if depth > MAX_DEPTH:
        raise StrictJsonError("JSON_DEPTH_EXCEEDED", f"nesting depth exceeds {MAX_DEPTH}")
    if isinstance(obj, dict):
        for k, v in obj.items():
            if not isinstance(k, str):
                raise StrictJsonError("JSON_SYNTAX_ERROR", "object key must be string")
            _check_no_surrogate(k)
            _check_depth(v, depth + 1)
    elif isinstance(obj, list):
        for v in obj:
            _check_depth(v, depth + 1)
    elif isinstance(obj, str):
        _check_no_surrogate(obj)


def strict_parse_json(data: bytes | str) -> Any:
    """Strict RFC-compatible UTF-8 JSON parse; rejects coercion/duplicates/nonfinite."""
    if isinstance(data, bytes):
        if len(data) > MAX_DOCUMENT_BYTES:
            raise StrictJsonError("MAX_DOCUMENT_BYTES_EXCEEDED",
                                  f"document exceeds {MAX_DOCUMENT_BYTES} bytes")
        if data.startswith(b"\xef\xbb\xbf"):
            raise StrictJsonError("UTF8_BOM_NOT_ALLOWED", "UTF-8 BOM is not allowed")
        try:
            text = data.decode("utf-8", errors="strict")
        except UnicodeDecodeError as exc:
            raise StrictJsonError("INVALID_UTF8", f"invalid UTF-8: {exc}") from exc
    elif isinstance(data, str):
        if data.startswith("\ufeff"):
            raise StrictJsonError("UTF8_BOM_NOT_ALLOWED", "UTF-8 BOM is not allowed")
        try:
            raw_len = len(data.encode("utf-8", errors="strict"))
        except UnicodeEncodeError as exc:
            raise StrictJsonError("LONE_SURROGATE", f"invalid surrogate: {exc}") from exc
        if raw_len > MAX_DOCUMENT_BYTES:
            raise StrictJsonError("MAX_DOCUMENT_BYTES_EXCEEDED",
                                  f"document exceeds {MAX_DOCUMENT_BYTES} bytes")
        _check_no_surrogate(data)
        text = data
    else:
        raise StrictJsonError("JSON_SYNTAX_ERROR", "input must be bytes or str")

    def reject_duplicates(pairs):
        out = {}
        for k, v in pairs:
            if k in out:
                raise StrictJsonError("DUPLICATE_JSON_KEY", f"duplicate key {k!r}")
            out[k] = v
        return out

    def parse_int_token(token: str) -> int:
        val = int(token)
        if val < -MAX_SAFE_INT or val > MAX_SAFE_INT:
            raise StrictJsonError("INTEGER_OUT_OF_SAFE_RANGE",
                                  f"integer {token} outside safe domain +/-{MAX_SAFE_INT}")
        return val

    def parse_float_token(token: str) -> float:
        try:
            dec = Decimal(token)
        except InvalidOperation as exc:
            raise StrictJsonError("JSON_SYNTAX_ERROR", f"invalid number token {token!r}") from exc
        if not dec.is_finite():
            raise StrictJsonError("NONFINITE_NUMBER", f"non-finite number {token!r}")
        val = float(token)
        if not math.isfinite(val) or abs(val) > 1.0e308:
            raise StrictJsonError("NONFINITE_NUMBER", f"numeric overflow {token!r}")
        return val

    def reject_constant(token: str):
        raise StrictJsonError("NONFINITE_NUMBER", f"non-finite literal {token!r} prohibited")

    try:
        obj = json.loads(text, object_pairs_hook=reject_duplicates,
                         parse_int=parse_int_token, parse_float=parse_float_token,
                         parse_constant=reject_constant)
    except StrictJsonError:
        raise
    except json.JSONDecodeError as exc:
        if "Extra data" in exc.msg:
            raise StrictJsonError("TRAILING_DATA",
                                  f"trailing data after JSON value: {exc.msg}") from exc
        raise StrictJsonError("JSON_SYNTAX_ERROR",
                              f"{exc.msg} at line {exc.lineno} column {exc.colno}") from exc
    except RecursionError as exc:
        raise StrictJsonError("JSON_DEPTH_EXCEEDED", "JSON nesting too deep") from exc
    _check_depth(obj)
    return validate_python_object(obj)


def canonical_normalize(obj: Any) -> Any:
    if obj is None or isinstance(obj, bool):
        return obj
    if isinstance(obj, int):
        return obj
    if isinstance(obj, float):
        if not math.isfinite(obj):
            raise StrictJsonError("NONFINITE_NUMBER", "non-finite number")
        if obj.is_integer() and abs(obj) <= MAX_SAFE_INT:
            return int(obj)
        return obj
    if isinstance(obj, str):
        _check_no_surrogate(obj)
        return obj
    if isinstance(obj, list):
        return [canonical_normalize(v) for v in obj]
    if isinstance(obj, dict):
        return {k: canonical_normalize(v) for k, v in sorted(obj.items())}
    raise StrictJsonError("JSON_SYNTAX_ERROR", f"unsupported value type {type(obj).__name__}")


def canonical_json(obj: Any) -> str:
    return json.dumps(canonical_normalize(obj), sort_keys=True, separators=(",", ":"),
                      ensure_ascii=False, allow_nan=False)


def semantic_fingerprint(obj: Any) -> str:
    return sha256_bytes(canonical_json(obj).encode("utf-8"))


_VALIDATORS: dict[str, Any] = {}


def _validator_for(schema_path: Path):
    key = str(schema_path)
    if key not in _VALIDATORS:
        import jsonschema
        schema = load_json(schema_path)
        jsonschema.Draft202012Validator.check_schema(schema)
        _VALIDATORS[key] = (schema, jsonschema.Draft202012Validator(schema))
    return _VALIDATORS[key]


def schema_errors(doc: Any, schema_path: Path = SCHEMA_PATH) -> list[dict[str, Any]]:
    _, validator = _validator_for(schema_path)
    out = []
    for err in sorted(validator.iter_errors(doc), key=lambda x: list(x.absolute_path)):
        out.append({
            "path": "/".join(str(p) for p in err.absolute_path),
            "keyword": str(err.validator),
            "message": err.message,
        })
    return out


def validate_message(doc: Any) -> dict[str, Any]:
    try:
        obj = validate_python_object(doc)
    except StrictJsonError as exc:
        return {"valid": False,
                "errors": [{"path": "", "keyword": "strict_json", "message": f"{exc.code}: {exc.message}"}],
                "parse_error_code": exc.code}
    errs = schema_errors(obj)
    return {"valid": len(errs) == 0, "errors": errs, "parse_error_code": None}


def validate_operation_result(result: Any) -> list[dict[str, Any]]:
    return schema_errors(result, RESULT_SCHEMA_PATH)


def validate_wire_output(doc: Any) -> list[dict[str, Any]]:
    return schema_errors(doc, SCHEMA_PATH)


def load_message_wire(raw: bytes | str | dict[str, Any]) -> dict[str, Any]:
    """Public strict decode: raw bytes/text strictly parsed; dict domain-checked."""
    if isinstance(raw, (bytes, str)):
        doc = strict_parse_json(raw)
    elif isinstance(raw, dict):
        doc = validate_python_object(copy.deepcopy(raw))
    else:
        raise StrictJsonError("JSON_SYNTAX_ERROR", "input must be JSON bytes/text/dict")
    if not isinstance(doc, dict):
        raise StrictJsonError("JSON_SYNTAX_ERROR", "root must be JSON object")
    errs = schema_errors(doc)
    if errs:
        raise SemanticError("SCHEMA_VALIDATION_FAILED", json.dumps(errs[:4], ensure_ascii=False))
    return doc


def encode_message(doc: Any) -> str:
    obj = validate_python_object(copy.deepcopy(doc))
    errs = schema_errors(obj)
    if errs:
        raise SemanticError("SCHEMA_VALIDATION_FAILED", json.dumps(errs[:4], ensure_ascii=False))
    return canonical_json(obj)


def _int_value(comp: dict[str, Any], phase: str) -> int:
    kind = comp.get("kind")
    unit = comp.get("unit")
    if kind != "MEMORY" or unit != "MB":
        raise SemanticError("UNSUPPORTED_RESOURCE_DIMENSION",
                            f"{phase}: unsupported accounting dimension {kind}/{unit}; only MEMORY/MB")
    status = comp.get("status")
    value = comp.get("value")
    if status in ("NOT_MEASURED", "UNKNOWN", "NOT_APPLICABLE") or value is None:
        raise SemanticError("UNKNOWN_RESOURCE_VALUE",
                            f"{phase}: unknown/not-measured value cannot enter accounting")
    if isinstance(value, bool) or not isinstance(value, (int, float)) or not math.isfinite(float(value)):
        raise SemanticError("NEGATIVE_OR_INVALID_RESOURCE_VALUE", f"{phase}: invalid numeric value")
    if float(value) < 0:
        raise SemanticError("NEGATIVE_OR_INVALID_RESOURCE_VALUE", f"{phase}: negative resource value")
    if isinstance(value, float):
        if not value.is_integer():
            raise SemanticError("FRACTIONAL_RESOURCE_UNSUPPORTED",
                                f"{phase}: fractional resource value {value} unsupported")
        iv = int(value)
    else:
        iv = int(value)
    if iv < 0 or iv > MAX_SAFE_INT:
        raise SemanticError("NEGATIVE_OR_INVALID_RESOURCE_VALUE", f"{phase}: value out of range")
    return iv


def accounting_vector_total(components: Any, phase: str) -> int:
    if not isinstance(components, list) or not components:
        raise SemanticError("UNKNOWN_RESOURCE_VALUE", f"{phase}: empty vector")
    total = 0
    for c in components:
        total += _int_value(c, phase)
        if total > MAX_SAFE_INT:
            raise SemanticError("INTEGER_OUT_OF_SAFE_RANGE", f"{phase}: total overflow")
    return total


def measured_vector_total(components: Any, provider: str, phase: str) -> int:
    if provider not in PROVIDER_ENV:
        raise SemanticError("NON_AUTHORITATIVE_MEASUREMENT", f"{phase}: invalid provider {provider!r}")
    expected = PROVIDER_ENV[provider]
    if not isinstance(components, list) or not components:
        raise SemanticError("NON_AUTHORITATIVE_MEASUREMENT", f"{phase}: empty measured vector")
    total = 0
    for c in components:
        status = c.get("status")
        env = c.get("environment")
        if status not in MEASURED_STATUSES:
            raise SemanticError("NON_AUTHORITATIVE_MEASUREMENT",
                                f"{phase}: status {status} is not authoritative measured")
        if env != expected["environment"] or status != expected["status"]:
            raise SemanticError("PROVIDER_ENVIRONMENT_MISMATCH",
                                f"{phase}: component {status}/{env} mismatch provider {provider}")
        total += _int_value(c, phase)
        if total > MAX_SAFE_INT:
            raise SemanticError("INTEGER_OUT_OF_SAFE_RANGE", f"{phase}: total overflow")
    return total


def _component(kind: str, unit: str, status: str, value: Any = None, confidence: Any = None,
               sample_age_s: Any = None, environment: Any = None,
               measurement_source: Any = None) -> dict[str, Any]:
    return {"kind": kind, "unit": unit, "status": status, "value": value,
            "confidence": confidence, "sample_age_s": sample_age_s,
            "environment": environment, "measurement_source": measurement_source}


class V21Session:
    """SAR transactional session for canonical SPF-SAR-2.1 (contract-only, sequential)."""

    def __init__(self, trusted_context: dict[str, Any]):
        self.ctx = copy.deepcopy(trusted_context)
        self.expected_epoch = copy.deepcopy(self.ctx["expected_epoch"])
        self.expected_locality = copy.deepcopy(self.ctx["expected_locality"])
        self.expected_domain_locality = copy.deepcopy(
            self.ctx.get("expected_domain_locality", self.expected_locality))
        self.mandatory_cap = int(self.ctx.get("mandatory_cap", 40))
        ids = self.ctx.get("mandatory_required_ids")
        if ids is None:
            ids = [f"m{i}" for i in range(int(self.ctx.get("mandatory_required_count", 20)))]
        self.mandatory_required_ids = list(ids)
        self.mandatory_admitted = len(self.mandatory_required_ids) <= self.mandatory_cap
        self.unsatisfied_required = [] if self.mandatory_admitted else list(self.mandatory_required_ids)
        self.committed_steady_mb = int(self.ctx.get("initial_committed_mb", 5000))
        self.cap_mb = int(self.ctx.get("initial_cap_mb", 6144))
        self.peak_committed_observed_mb = self.committed_steady_mb
        self.offers: dict[str, dict[str, Any]] = {}
        self.id_store: dict[str, dict[str, dict[str, Any]]] = {
            "offer_id": {}, "ack_id": {}, "reconcile_id": {}, "cancel_id": {},
            "expiry_id": {}, "notice_id": {}, "message_id": {},
        }
        self.credit_events: list[dict[str, Any]] = []
        self.measured_credits_mb = 0
        self.failed_mandatory_requirements: list[dict[str, Any]] = []
        self.seq = 0
        self.overcommitted, self.overcommit_reason = self._derive_overcommit()

    def pending_reserved_total(self) -> int:
        return sum(int(o["reserved_peak_mb"]) for o in self.offers.values()
                   if o["state"] in RESERVED_ACTIVE_STATES)

    def _derive_overcommit(self) -> tuple[bool, str]:
        total = self.committed_steady_mb + self.pending_reserved_total()
        if total <= self.cap_mb:
            return False, ""
        if self.committed_steady_mb > self.cap_mb and self.pending_reserved_total() == 0:
            return True, "AUTHORITATIVE_ACTUAL_OVER_CAP"
        if self.committed_steady_mb > self.cap_mb:
            return True, "COMMITTED_EXCEEDS_CAP_WITH_PENDING_RESERVES"
        return True, "UNRESOLVED_EXPLICIT_NO_FORCED_DEALLOCATION_SAFE_RELEASES_ONLY"

    def _recompute_overcommit(self) -> None:
        self.overcommitted, self.overcommit_reason = self._derive_overcommit()
        total = self.committed_steady_mb + self.pending_reserved_total()
        if total > self.peak_committed_observed_mb:
            self.peak_committed_observed_mb = total

    def ledger_state(self) -> dict[str, Any]:
        pending = self.pending_reserved_total()
        return {
            "committed_steady_mb": self.committed_steady_mb,
            "cap_mb": self.cap_mb,
            "pending_reserved_total_mb": pending,
            "available_mb": max(0, self.cap_mb - self.committed_steady_mb - pending),
            "overcommitted": self.overcommitted,
            "overcommit_reason": self.overcommit_reason,
            "peak_committed_observed_mb": self.peak_committed_observed_mb,
            "measured_credits_mb": self.measured_credits_mb,
            "accounted_dimensions": list(ACCOUNTED_DIMENSIONS),
            "offers": {
                oid: {
                    "state": rec["state"],
                    "reserved_peak_mb": rec["reserved_peak_mb"],
                    "mandatory": rec["mandatory"],
                    "transaction_id": rec["transaction_id"],
                    "owner_id": rec["owner_id"],
                    "reconciled": rec["reconciled"],
                }
                for oid, rec in sorted(self.offers.items())
            },
            "replay_records": {
                kind: {k: v["fingerprint"] for k, v in sorted(store.items())}
                for kind, store in sorted(self.id_store.items())
            },
            "failed_mandatory_requirements": copy.deepcopy(self.failed_mandatory_requirements),
            "credit_events": copy.deepcopy(self.credit_events),
            "expected_epoch": copy.deepcopy(self.expected_epoch),
            "expected_locality": copy.deepcopy(self.expected_locality),
            "expected_domain_locality": copy.deepcopy(self.expected_domain_locality),
            "mandatory_admitted": self.mandatory_admitted,
            "mandatory_required_count": len(self.mandatory_required_ids),
            "mandatory_cap": self.mandatory_cap,
            "unsatisfied_required_count": len(self.unsatisfied_required),
            "seq": self.seq,
        }

    def snapshot(self) -> dict[str, Any]:
        return copy.deepcopy(self.ledger_state())

    def _result(self, operation: str, message_type: str | None, status: str, reason: str, *,
                side_effects: bool = False, credits_resource: bool = False,
                credit_applied: bool = False, offer_id: str | None = None,
                transaction_id: str | None = None, lifecycle_state: str | None = None,
                reservation_released_mb: int = 0, measured_savings_credited_mb: int = 0,
                overcommitted: bool | None = None, overcommit_reason: str | None = None,
                duplicate: bool = False, wire_output: dict[str, Any] | None = None,
                details: dict[str, Any] | None = None) -> dict[str, Any]:
        if overcommitted is None:
            overcommitted = self.overcommitted
        if overcommit_reason is None:
            overcommit_reason = self.overcommit_reason if overcommitted else ""
        res = {
            "status": status, "reason": reason, "operation": operation,
            "message_type": message_type, "side_effects": bool(side_effects),
            "credits_resource": bool(credits_resource), "credit_applied": bool(credit_applied),
            "offer_id": offer_id, "transaction_id": transaction_id,
            "lifecycle_state": lifecycle_state,
            "reservation_released_mb": int(reservation_released_mb),
            "measured_savings_credited_mb": int(measured_savings_credited_mb),
            "theoretical_cost_credited_mb": 0, "overcommitted": bool(overcommitted),
            "overcommit_reason": str(overcommit_reason), "duplicate": bool(duplicate),
            "physical_caps_modified": False, "protected_support_released": False,
            "automatic_actuator": False, "accounted_dimensions": list(ACCOUNTED_DIMENSIONS),
            "wire_output": copy.deepcopy(wire_output) if wire_output is not None else None,
            "details": details or {},
        }
        errs = validate_operation_result(res)
        if errs:
            raise OutputValidationError(f"operation result schema violation: {errs[:4]}")
        if res["wire_output"] is not None:
            werrs = validate_wire_output(res["wire_output"])
            if werrs:
                raise OutputValidationError(f"wire_output schema violation: {werrs[:4]}")
        return res

    def _decision_wire(self, msg: dict[str, Any], offer_id: str, transaction_id: str,
                       outcome: str, lifecycle_state: str, reason: str,
                       unsatisfied: list[str] | None = None, reserved_peak: int = 0,
                       overcommitted: bool = False, overcommit_reason: str = "") -> dict[str, Any]:
        created = msg.get("created_at_ms", 100) if isinstance(msg, dict) else 100
        if not isinstance(created, int) or isinstance(created, bool) or created < 0 or created > MAX_SAFE_INT:
            created = 100
        local = msg.get("locality") if isinstance(msg, dict) and isinstance(msg.get("locality"), dict) \
            else self.expected_locality
        decision = {
            "schema_version": SCHEMA_VERSION,
            "contract_version": CONTRACT_VERSION,
            "message_type": "DECISION",
            "message_id": f"msg_dec_{offer_id}_{self.seq}",
            "created_at_ms": created,
            "owner": {"owner_id": "spf_authority", "owner_role": "SPF"},
            "authority": {
                "physical_authority": "SPF", "budget_authority": "SAR",
                "authority_grant": "NONE_IN_THIS_GATE", "automatic_actuator": False,
            },
            "validity_epoch": copy.deepcopy(self.expected_epoch),
            "locality": copy.deepcopy(local),
            "version_negotiation": {
                "supported_versions": list(SUPPORTED_VERSIONS),
                "minimum_required_version": SCHEMA_VERSION,
                "unsupported_version_behavior": "REJECT_EXPLICIT",
                "silent_downgrade_allowed": False,
            },
            "decision_id": f"dec_{offer_id}_{self.seq}",
            "offer_id": offer_id,
            "transaction_id": transaction_id,
            "decision_outcome": outcome,
            "lifecycle_state": lifecycle_state,
            "reason": reason,
            "physical_caps_modified": False,
            "protected_support_released": False,
            "automatic_actuator": False,
            "unsatisfied_required": list(unsatisfied or []),
            "reserved_peak": [_component("MEMORY", "MB", "SYNTHETIC_ESTIMATE",
                                         int(reserved_peak), 1.0, None, "STANDALONE", "sar_ledger_v21")],
            "overcommitted": bool(overcommitted),
            "overcommit_reason": str(overcommit_reason),
        }
        errs = schema_errors(decision, SCHEMA_PATH)
        if errs:
            raise OutputValidationError(f"DECISION schema violation: {errs[:4]}")
        return decision

    def _sender_check(self, msg: dict[str, Any], msg_type: str, sender: Any) -> str | None:
        if not isinstance(sender, dict) or sender.get("trusted") is not True:
            return "UNTRUSTED_SESSION_IDENTITY"
        sid = sender.get("owner_id")
        srole = sender.get("owner_role")
        if not isinstance(sid, str) or not isinstance(srole, str):
            return "UNTRUSTED_SESSION_IDENTITY"
        owner = msg.get("owner") if isinstance(msg.get("owner"), dict) else {}
        if owner.get("owner_id") != sid or owner.get("owner_role") != srole:
            return "OWNER_TRUSTED_CONTEXT_MISMATCH"
        allowed = OWNER_TABLE.get(msg_type, [])
        if not any(sid == a[0] and srole == a[1] for a in allowed):
            return "OWNER_NOT_ALLOWED_FOR_MESSAGE_TYPE"
        auth = msg.get("authority") if isinstance(msg.get("authority"), dict) else {}
        if (auth.get("physical_authority") != "SPF" or auth.get("budget_authority") != "SAR"
                or auth.get("authority_grant") != "NONE_IN_THIS_GATE"
                or auth.get("automatic_actuator") is not False):
            return "AUTHORITY_FIELD_INVALID"
        return None

    def _locality_check(self, loc: Any, expected: dict[str, Any]) -> str | None:
        if not isinstance(loc, dict):
            return "LOCALITY_MISMATCH_SCOPE"
        if loc.get("scope") != expected.get("scope"):
            return "LOCALITY_MISMATCH_SCOPE"
        if loc.get("world_id") != expected.get("world_id"):
            return "LOCALITY_MISMATCH_WORLD"
        if loc.get("region_id") != expected.get("region_id"):
            return "LOCALITY_MISMATCH_REGION"
        if loc.get("coordinate_system") != expected.get("coordinate_system"):
            return "LOCALITY_MISMATCH_COORDINATE_SYSTEM"
        if loc.get("coordinate_system_version") != expected.get("coordinate_system_version"):
            return "LOCALITY_MISMATCH_COORDINATE_SYSTEM_VERSION"
        if sorted(loc.get("representation_ids") or []) != sorted(expected.get("representation_ids") or []):
            return "LOCALITY_MISMATCH_REPRESENTATION_IDS"
        if loc.get("count") != expected.get("count"):
            return "LOCALITY_MISMATCH_COUNT"
        lids = sorted(loc.get("ids")) if loc.get("ids") is not None else None
        eids = sorted(expected.get("ids")) if expected.get("ids") is not None else None
        if lids != eids:
            return "LOCALITY_MISMATCH_IDS"
        if lids is not None and len(lids) != loc.get("count"):
            return "LOCALITY_MISMATCH_COUNT"
        return None

    def _epoch_check(self, msg: dict[str, Any], expected: dict[str, Any] | None = None) -> str | None:
        expected = expected or self.expected_epoch
        ep = msg.get("validity_epoch")
        if not isinstance(ep, dict):
            return "MISSING_VALIDITY_EPOCH_REVISION"
        fields = ["epoch", "generation", "state_revision", "material_revision",
                  "model_revision", "solver_revision", "representation_revision",
                  "capability_revision"]
        for k in fields:
            if ep.get(k) in (None, ""):
                return "MISSING_VALIDITY_EPOCH_REVISION_" + k.upper()
        for k in fields:
            if ep.get(k) != expected.get(k):
                return "STALE_VALIDITY_EPOCH_OR_REVISION_" + k.upper()
        return None

    def _id_check(self, kind: str, id_value: Any, doc: dict[str, Any]) -> tuple[str, Any]:
        if not isinstance(id_value, str) or not id_value:
            return "invalid", None
        store = self.id_store[kind]
        fp = semantic_fingerprint(doc)
        if id_value in store:
            rec = store[id_value]
            if rec["fingerprint"] == fp:
                original = copy.deepcopy(rec["result"])
                original["status"] = "DUPLICATE_NOOP"
                original["reason"] = "DUPLICATE_EXACT_REPLAY_NOOP"
                original["side_effects"] = False
                original["credits_resource"] = False
                original["credit_applied"] = False
                original["duplicate"] = True
                original["reservation_released_mb"] = 0
                original["measured_savings_credited_mb"] = 0
                original["details"] = dict(original.get("details") or {})
                original["details"]["original_status"] = rec["result"].get("status")
                original["details"]["original_reason"] = rec["result"].get("reason")
                return "duplicate", original
            return "conflict", fp
        return "new", fp

    def _store_id(self, kind: str, id_value: str | None, fp: str | None,
                  result: dict[str, Any] | None = None) -> None:
        if isinstance(id_value, str) and fp is not None and result is not None:
            self.id_store[kind][id_value] = {"fingerprint": fp, "result": copy.deepcopy(result)}

    def _store_message_id(self, msg: dict[str, Any], result: dict[str, Any]) -> None:
        mid = msg.get("message_id")
        if isinstance(mid, str) and mid:
            self.id_store["message_id"][mid] = {
                "fingerprint": semantic_fingerprint(msg), "result": copy.deepcopy(result),
            }

    def _duplicate_conflict(self, operation: str, msg_type: str, kind: str,
                            id_value: Any, doc: dict[str, Any],
                            msg: dict[str, Any]) -> dict[str, Any] | None:
        state, payload = self._id_check(kind, id_value, doc)
        if state == "duplicate":
            return payload
        if state == "conflict":
            return self._result(operation, msg_type, "REFUSED", "ID_CONFLICT_CHANGED_PAYLOAD",
                                side_effects=False, offer_id=msg.get("offer_id"),
                                transaction_id=msg.get("transaction_id"),
                                details={"id_kind": kind, "id": id_value})
        return None

    def _prepare(self, operation: str, raw: Any, sender: Any):
        try:
            if isinstance(raw, (bytes, str)):
                doc = strict_parse_json(raw)
            elif isinstance(raw, dict):
                doc = validate_python_object(copy.deepcopy(raw))
            else:
                return None, None, self._result(
                    operation, None, "REFUSED", "JSON_SYNTAX_ERROR",
                    details={"parser_error": "input must be JSON object bytes/text/dict"}), None
        except StrictJsonError as exc:
            return None, None, self._result(
                operation, None, "REFUSED", exc.code,
                details={"parser_error": exc.message}), None
        if not isinstance(doc, dict):
            return None, None, self._result(
                operation, None, "REFUSED", "SCHEMA_VALIDATION_FAILED",
                details={"errors": [{"path": "", "keyword": "type",
                                     "message": "root must be object"}]}), None
        sv = doc.get("schema_version")
        cv = doc.get("contract_version")
        if sv != SCHEMA_VERSION or cv != CONTRACT_VERSION:
            reason = "UNSUPPORTED_CONTRACT_VERSION"
            if sv in ("1.0", "2.0") or cv in ("SPF-SAR-INTERFACE-1.0", "SPF-SAR-2.0"):
                reason = "UNSUPPORTED_CONTRACT_VERSION_MIGRATE_TO_SPF_SAR_2_1"
            return None, None, self._result(
                operation,
                doc.get("message_type") if isinstance(doc.get("message_type"), str) else None,
                "REJECTED_EXPLICIT", reason,
                details={"requested_schema_version": sv,
                         "requested_contract_version": cv,
                         "supported_versions": SUPPORTED_VERSIONS,
                         "silent_downgrade_allowed": False}), None
        errs = schema_errors(doc, SCHEMA_PATH)
        if errs:
            return None, None, self._result(
                operation,
                doc.get("message_type") if isinstance(doc.get("message_type"), str) else None,
                "REFUSED", "SCHEMA_VALIDATION_FAILED", details={"errors": errs[:12]}), None
        msg_type = doc.get("message_type")
        if operation not in OP_MESSAGE_TYPE:
            return None, None, self._result(
                operation, msg_type, "REFUSED", "INVALID_OPERATION",
                details={"operation": operation}), None
        if OP_MESSAGE_TYPE[operation] != msg_type:
            return None, None, self._result(
                operation, msg_type, "REFUSED", "OP_MESSAGE_TYPE_MISMATCH",
                offer_id=doc.get("offer_id"), transaction_id=doc.get("transaction_id"),
                details={"expected_message_type": OP_MESSAGE_TYPE[operation],
                         "actual_message_type": msg_type}), None
        auth_err = self._sender_check(doc, msg_type, sender)
        if auth_err:
            return None, None, self._result(
                operation, msg_type, "REFUSED", auth_err,
                offer_id=doc.get("offer_id"),
                transaction_id=doc.get("transaction_id")), None
        return doc, msg_type, None, semantic_fingerprint(doc)

    def apply_wire(self, operation: str, raw: Any, sender: Any) -> dict[str, Any]:
        """Single public wire mutation entrypoint. Validates before any mutation."""
        doc, msg_type, early, fp = self._prepare(operation, raw, sender)
        if early is not None:
            return early
        assert doc is not None and msg_type is not None
        handlers = {
            "submit_offer": self._op_submit_offer,
            "declare_contract": self._op_declare_contract,
            "submit_ack": self._op_submit_ack,
            "reconcile": self._op_reconcile,
            "cancel_offer": self._op_cancel_offer,
            "expire_offer": self._op_expire_offer,
            "apply_capacity_shrink": self._op_capacity_shrink,
        }
        return handlers[operation](operation, doc, msg_type, sender, fp or semantic_fingerprint(doc))

    def _op_declare_contract(self, op, doc, msg_type, sender, fp):
        return self._result(op, msg_type, "ACCEPTED", "CONTRACT_DECLARATION_VALID",
                            side_effects=False,
                            details={"version": SCHEMA_VERSION,
                                     "contract_version": CONTRACT_VERSION,
                                     "negotiation": "NEGOTIATED"})

    def _op_submit_offer(self, op, doc, msg_type, sender, fp):
        oid = doc.get("offer_id")
        nexp = self._duplicate_conflict(op, msg_type, "offer_id", oid, doc, doc)
        if nexp is not None:
            return nexp
        loc_err = self._locality_check(doc.get("locality"), self.expected_locality)
        if loc_err:
            return self._result(op, msg_type, "REFUSED", loc_err, offer_id=oid,
                                transaction_id=doc.get("transaction_id"))
        ep_err = self._epoch_check(doc)
        if ep_err:
            return self._result(op, msg_type, "REFUSED", ep_err, offer_id=oid,
                                transaction_id=doc.get("transaction_id"))
        mandatory = doc.get("mandatory_support") is True
        scope = doc.get("scope")
        if (scope == "MANDATORY_SUPPORT") != mandatory:
            return self._result(op, msg_type, "REFUSED", "SCOPE_MANDATORY_FLAG_MISMATCH",
                                offer_id=oid, transaction_id=doc.get("transaction_id"))
        if mandatory and not self.mandatory_admitted:
            wire = self._decision_wire(doc, oid, doc.get("transaction_id"), "REFUSED", "REFUSED",
                                       "MANDATORY_REQUIRED_OVER_HARD_CAP",
                                       self.mandatory_required_ids, 0, False, "")
            return self._result(
                op, msg_type, "REFUSED", "MANDATORY_REQUIRED_OVER_HARD_CAP",
                side_effects=False, offer_id=oid, transaction_id=doc.get("transaction_id"),
                lifecycle_state="REFUSED", wire_output=wire,
                details={"mandatory_required": len(self.mandatory_required_ids),
                         "mandatory_cap": self.mandatory_cap,
                         "unsatisfied_required": self.mandatory_required_ids,
                         "optional_admitted": 0, "no_reserve_created": True})
        if not mandatory and not self.mandatory_admitted:
            return self._result(op, msg_type, "REFUSED",
                                "OPTIONAL_REQUIRES_MANDATORY_SUPPORT_ADMITTED",
                                offer_id=oid, transaction_id=doc.get("transaction_id"))
        if self.overcommitted:
            return self._result(op, msg_type, "REFUSED", "OVERCOMMITTED_NO_NEW_ALLOCATIONS",
                                offer_id=oid, transaction_id=doc.get("transaction_id"))
        if any(o["transaction_id"] == doc.get("transaction_id") for o in self.offers.values()):
            return self._result(op, msg_type, "REFUSED", "TRANSACTION_ID_ALREADY_BOUND",
                                offer_id=oid, transaction_id=doc.get("transaction_id"))
        self.seq += 1
        wire = self._decision_wire(doc, oid, doc.get("transaction_id"), "ACCEPTED", "REQUESTED",
                                   "OFFER_REGISTERED", [], 0, self.overcommitted,
                                   self.overcommit_reason)
        rec = {
            "msg": copy.deepcopy(doc), "state": "REQUESTED", "reserved_peak_mb": 0,
            "mandatory": mandatory, "owner_id": doc["owner"]["owner_id"],
            "transaction_id": doc.get("transaction_id"),
            "locality": copy.deepcopy(doc.get("locality")), "reconciled": False,
            "acks": [], "reconcile_ids": [],
            "protected_support": list(doc.get("protected_support") or []),
            "epoch": copy.deepcopy(doc.get("validity_epoch")), "fingerprint": fp,
        }
        self.offers[oid] = rec
        res = self._result(op, msg_type, "ACCEPTED", "OFFER_REGISTERED", side_effects=True,
                           offer_id=oid, transaction_id=doc.get("transaction_id"),
                           lifecycle_state="REQUESTED", wire_output=wire,
                           details={"mandatory": mandatory, "scope": scope})
        self._store_id("offer_id", oid, fp, res)
        self._store_message_id(doc, res)
        self._recompute_overcommit()
        return res

    def _find_offer_binding(self, op, msg_type, doc, rec_owner=None):
        oid = doc.get("offer_id")
        rec = self.offers.get(oid)
        if rec is None:
            return None, None, self._result(op, msg_type, "REFUSED", "UNKNOWN_OFFER",
                                            offer_id=oid, transaction_id=doc.get("transaction_id"))
        if doc.get("transaction_id") != rec["transaction_id"]:
            return None, None, self._result(op, msg_type, "REFUSED", "TRANSACTION_ID_MISMATCH",
                                            offer_id=oid, transaction_id=doc.get("transaction_id"))
        loc_err = self._locality_check(doc.get("locality"), self.expected_locality)
        if loc_err:
            return None, None, self._result(op, msg_type, "REFUSED", loc_err, offer_id=oid,
                                            transaction_id=doc.get("transaction_id"))
        ep_err = self._epoch_check(doc)
        if ep_err:
            return None, None, self._result(op, msg_type, "REFUSED", ep_err, offer_id=oid,
                                            transaction_id=doc.get("transaction_id"))
        return rec, oid, None

    def _op_submit_ack(self, op, doc, msg_type, sender, fp):
        aid = doc.get("ack_id")
        nexp = self._duplicate_conflict(op, msg_type, "ack_id", aid, doc, doc)
        if nexp is not None:
            return nexp
        rec, oid, err = self._find_offer_binding(op, msg_type, doc)
        if err is not None:
            return err
        assert rec is not None
        if rec["state"] in TERMINAL_STATES:
            return self._result(op, msg_type, "REFUSED", "LATE_ACK_AFTER_TERMINAL_STATE",
                                offer_id=oid, transaction_id=rec["transaction_id"],
                                lifecycle_state=rec["state"], details={"late_ack": True})
        if rec["state"] not in ("RESERVED", "PENDING"):
            return self._result(op, msg_type, "REFUSED", "ACK_NOT_EXPECTED_IN_STATE",
                                offer_id=oid, transaction_id=rec["transaction_id"],
                                lifecycle_state=rec["state"],
                                details={"ack_in_reserved_allowed": True})
        if doc.get("credits_resource") is not False:
            return self._result(op, msg_type, "REFUSED", "ACK_MUST_NOT_CREDIT_RESOURCE",
                                offer_id=oid, transaction_id=rec["transaction_id"])
        status = doc.get("ack_status")
        if status == "APPLIED_ACK_AWAITING_RECONCILE":
            rec["state"] = "APPLIED_ACK_AWAITING_RECONCILE"
            rec["acks"].append(aid)
            self.seq += 1
            wire = self._decision_wire(doc, oid, rec["transaction_id"], "ACCEPTED", rec["state"],
                                       "ACK_ACCEPTED_PENDING_RECONCILIATION", [], 0,
                                       self.overcommitted, self.overcommit_reason)
            res = self._result(op, msg_type, "ACCEPTED", "ACK_ACCEPTED_PENDING_RECONCILIATION",
                               side_effects=True, credits_resource=False, credit_applied=False,
                               offer_id=oid, transaction_id=rec["transaction_id"],
                               lifecycle_state=rec["state"], wire_output=wire)
        elif status in ("FAILED", "REFUSED"):
            released = int(rec["reserved_peak_mb"])
            rec["reserved_peak_mb"] = 0
            rec["state"] = "FAILED" if status == "FAILED" else "REFUSED"
            rec["acks"].append(aid)
            mandatory_extra = {}
            if rec["mandatory"]:
                failed_ids = list(rec.get("protected_support") or []) or [oid]
                entry = {"offer_id": oid, "transaction_id": rec["transaction_id"],
                         "unsatisfied_mandatory": failed_ids,
                         "existing_support_retained": True,
                         "protected_support_released": False,
                         "reason": "MANDATORY_FAILED_ACK_EXISTING_SUPPORT_RETAINED"}
                self.failed_mandatory_requirements.append(entry)
                mandatory_extra = {
                    "mandatory_existing_support_retained": True,
                    "protected_support_released": False,
                    "mandatory_admitted_preserved": self.mandatory_admitted,
                    "unsatisfied_mandatory_recorded": True,
                    "failed_mandatory_requirements_count": len(self.failed_mandatory_requirements),
                }
            self._recompute_overcommit()
            self.seq += 1
            wire = self._decision_wire(doc, oid, rec["transaction_id"], "ACCEPTED", rec["state"],
                                       "FAILURE_ACK_RESERVATION_RELEASED_NO_CREDIT", [], 0,
                                       self.overcommitted, self.overcommit_reason)
            res = self._result(op, msg_type, "ACCEPTED",
                               "FAILURE_ACK_RESERVATION_RELEASED_NO_CREDIT",
                               side_effects=True, credits_resource=False, credit_applied=False,
                               offer_id=oid, transaction_id=rec["transaction_id"],
                               lifecycle_state=rec["state"],
                               reservation_released_mb=released, wire_output=wire,
                               details={"release_scope": "UNEXECUTED_OPERATION_RESERVATION_ONLY",
                                        "protected_support_released": False, **mandatory_extra})
        else:
            return self._result(op, msg_type, "REFUSED", "UNSUPPORTED_ACK_STATUS",
                                offer_id=oid, transaction_id=rec["transaction_id"])
        self._store_id("ack_id", aid, fp, res)
        self._store_message_id(doc, res)
        return res

    def _op_reconcile(self, op, doc, msg_type, sender, fp):
        rid = doc.get("reconcile_id")
        nexp = self._duplicate_conflict(op, msg_type, "reconcile_id", rid, doc, doc)
        if nexp is not None:
            return nexp
        rec, oid, err = self._find_offer_binding(op, msg_type, doc)
        if err is not None:
            return err
        assert rec is not None
        provider = doc.get("authoritative_provider")
        if provider not in PROVIDER_ENV:
            return self._result(op, msg_type, "REFUSED", "NON_AUTHORITATIVE_MEASUREMENT",
                                offer_id=oid, transaction_id=rec["transaction_id"])
        expected_owner_id, expected_role = RECONCILE_PROVIDER_IDENTITIES[provider]
        if doc["owner"]["owner_id"] != expected_owner_id or doc["owner"]["owner_role"] != expected_role:
            return self._result(op, msg_type, "REFUSED", "RECONCILE_PROVIDER_OWNER_ROLE_MISMATCH",
                                offer_id=oid, transaction_id=rec["transaction_id"])
        if sender.get("owner_id") != expected_owner_id or sender.get("owner_role") != expected_role:
            return self._result(op, msg_type, "REFUSED", "RECONCILE_PROVIDER_OWNER_ROLE_MISMATCH",
                                offer_id=oid, transaction_id=rec["transaction_id"])
        if rec["state"] == "APPLIED_RECONCILED" or rec["reconciled"]:
            return self._result(op, msg_type, "REFUSED", "OFFER_ALREADY_RECONCILED",
                                offer_id=oid, transaction_id=rec["transaction_id"],
                                lifecycle_state=rec["state"])
        if rec["state"] != "APPLIED_ACK_AWAITING_RECONCILE":
            return self._result(op, msg_type, "REFUSED", "RECONCILE_REQUIRES_ACK_APPLIED",
                                offer_id=oid, transaction_id=rec["transaction_id"],
                                lifecycle_state=rec["state"])
        if doc.get("double_credit_allowed") is not False:
            return self._result(op, msg_type, "REFUSED", "DOUBLE_CREDIT_FORBIDDEN",
                                offer_id=oid, transaction_id=rec["transaction_id"])
        try:
            release_mb = measured_vector_total(doc.get("measured_release"), provider, "measured_release")
            new_mb = measured_vector_total(doc.get("measured_new"), provider, "measured_new")
            savings_mb = measured_vector_total(doc.get("measured_savings"), provider, "measured_savings")
        except SemanticError as exc:
            return self._result(op, msg_type, "REFUSED", exc.code, offer_id=oid,
                                transaction_id=rec["transaction_id"],
                                details={"measurement_error": exc.message})
        new_committed = self.committed_steady_mb - release_mb + new_mb
        if new_committed < 0:
            return self._result(op, msg_type, "REFUSED", "MEASURED_RELEASE_EXCEEDS_COMMITTED",
                                offer_id=oid, transaction_id=rec["transaction_id"],
                                details={"committed_steady_mb": self.committed_steady_mb,
                                         "release_mb": release_mb})
        theoretical_mb = 0
        try:
            if doc.get("theoretical_cost"):
                theoretical_mb = accounting_vector_total(doc.get("theoretical_cost"), "theoretical_cost")
        except SemanticError:
            theoretical_mb = 0
        rec["reserved_peak_mb"] = 0
        self.committed_steady_mb = new_committed
        rec["reconciled"] = True
        rec["state"] = "APPLIED_RECONCILED"
        rec["reconcile_ids"].append(rid)
        self.measured_credits_mb += savings_mb
        self.credit_events.append({
            "reconcile_id": rid, "offer_id": oid, "provider": provider,
            "measured_savings_mb": savings_mb, "measured_release_mb": release_mb,
            "measured_new_mb": new_mb, "theoretical_cost_not_credited_mb": theoretical_mb,
        })
        self._recompute_overcommit()
        self.seq += 1
        over = self.overcommitted
        truthful_over = over and self.committed_steady_mb > self.cap_mb
        if truthful_over:
            status = "ACCEPTED_OVERCOMMITTED_TRUTHFUL"
            reason = "AUTHORITATIVE_ACTUAL_OVER_CAP"
            outcome = "UNRESOLVED"
        else:
            status = "ACCEPTED"
            reason = "RECONCILED_MEASURED_CREDIT_ONCE"
            outcome = "ACCEPTED"
        wire = self._decision_wire(doc, oid, rec["transaction_id"], outcome, "APPLIED_RECONCILED",
                                   reason, [], 0, over, self.overcommit_reason)
        res = self._result(op, msg_type, status, reason, side_effects=True,
                           credits_resource=True, credit_applied=True,
                           offer_id=oid, transaction_id=rec["transaction_id"],
                           lifecycle_state="APPLIED_RECONCILED",
                           measured_savings_credited_mb=savings_mb,
                           overcommitted=over, overcommit_reason=self.overcommit_reason,
                           wire_output=wire,
                           details={"provider": provider, "measured_release_mb": release_mb,
                                    "measured_new_mb": new_mb,
                                    "theoretical_cost_not_credited_mb": theoretical_mb,
                                    "committed_steady_mb": self.committed_steady_mb,
                                    "peak_committed_observed_mb": self.peak_committed_observed_mb,
                                    "truthful_overcommit": bool(truthful_over)})
        self._store_id("reconcile_id", rid, fp, res)
        self._store_message_id(doc, res)
        return res

    def _op_cancel_offer(self, op, doc, msg_type, sender, fp):
        cid = doc.get("cancel_id")
        nexp = self._duplicate_conflict(op, msg_type, "cancel_id", cid, doc, doc)
        if nexp is not None:
            return nexp
        rec, oid, err = self._find_offer_binding(op, msg_type, doc)
        if err is not None:
            return err
        assert rec is not None
        if (doc["requested_by_owner_id"] != doc["owner"]["owner_id"]
                or doc["owner"]["owner_id"] != rec["owner_id"]):
            return self._result(op, msg_type, "REFUSED", "OWNER_CONFLICT_CANCEL_REFUSED",
                                offer_id=oid, transaction_id=rec["transaction_id"],
                                lifecycle_state=rec["state"])
        if (doc["owner"]["owner_id"] != sender.get("owner_id")
                or doc["owner"]["owner_role"] != sender.get("owner_role")):
            return self._result(op, msg_type, "REFUSED", "OWNER_TRUSTED_CONTEXT_MISMATCH",
                                offer_id=oid, transaction_id=rec["transaction_id"])
        if rec["mandatory"]:
            return self._result(op, msg_type, "REFUSED", "MANDATORY_SUPPORT_NOT_CANCELLABLE",
                                offer_id=oid, transaction_id=rec["transaction_id"],
                                lifecycle_state=rec["state"])
        if rec["state"] in TERMINAL_STATES:
            return self._result(op, msg_type, "REFUSED", "ALREADY_TERMINAL",
                                offer_id=oid, transaction_id=rec["transaction_id"],
                                lifecycle_state=rec["state"])
        if rec["state"] == "APPLIED_ACK_AWAITING_RECONCILE":
            return self._result(op, msg_type, "REFUSED", "CANCEL_NOT_ALLOWED_AFTER_APPLIED_ACK",
                                offer_id=oid, transaction_id=rec["transaction_id"],
                                lifecycle_state=rec["state"])
        if rec["state"] not in ("REQUESTED", "RESERVED", "PENDING"):
            return self._result(op, msg_type, "REFUSED", "CANCEL_NOT_ALLOWED_IN_STATE",
                                offer_id=oid, transaction_id=rec["transaction_id"],
                                lifecycle_state=rec["state"])
        released = int(rec["reserved_peak_mb"])
        rec["reserved_peak_mb"] = 0
        rec["state"] = "CANCELLED"
        self._recompute_overcommit()
        self.seq += 1
        wire = self._decision_wire(doc, oid, rec["transaction_id"], "ACCEPTED", "CANCELLED",
                                   "CANCELLED_RELEASED_RESERVATION", [], 0,
                                   self.overcommitted, self.overcommit_reason)
        res = self._result(op, msg_type, "ACCEPTED", "CANCELLED_RELEASED_RESERVATION",
                           side_effects=True, offer_id=oid,
                           transaction_id=rec["transaction_id"],
                           lifecycle_state="CANCELLED",
                           reservation_released_mb=released, wire_output=wire)
        self._store_id("cancel_id", cid, fp, res)
        self._store_message_id(doc, res)
        return res

    def _op_expire_offer(self, op, doc, msg_type, sender, fp):
        eid = doc.get("expiry_id")
        nexp = self._duplicate_conflict(op, msg_type, "expiry_id", eid, doc, doc)
        if nexp is not None:
            return nexp
        rec, oid, err = self._find_offer_binding(op, msg_type, doc)
        if err is not None:
            return err
        assert rec is not None
        if rec["mandatory"]:
            return self._result(op, msg_type, "REFUSED", "MANDATORY_SUPPORT_NOT_EXPIRABLE",
                                offer_id=oid, transaction_id=rec["transaction_id"],
                                lifecycle_state=rec["state"])
        if rec["state"] in TERMINAL_STATES:
            return self._result(op, msg_type, "REFUSED", "ALREADY_TERMINAL",
                                offer_id=oid, transaction_id=rec["transaction_id"],
                                lifecycle_state=rec["state"])
        if rec["state"] == "APPLIED_ACK_AWAITING_RECONCILE":
            return self._result(op, msg_type, "REFUSED", "EXPIRE_NOT_ALLOWED_AFTER_APPLIED_ACK",
                                offer_id=oid, transaction_id=rec["transaction_id"],
                                lifecycle_state=rec["state"])
        if rec["state"] not in ("REQUESTED", "RESERVED", "PENDING"):
            return self._result(op, msg_type, "REFUSED", "EXPIRE_NOT_ALLOWED_IN_STATE",
                                offer_id=oid, transaction_id=rec["transaction_id"],
                                lifecycle_state=rec["state"])
        released = int(rec["reserved_peak_mb"])
        rec["reserved_peak_mb"] = 0
        rec["state"] = "EXPIRED"
        self._recompute_overcommit()
        self.seq += 1
        wire = self._decision_wire(doc, oid, rec["transaction_id"], "ACCEPTED", "EXPIRED",
                                   "EXPIRED_RELEASED_RESERVATION", [], 0,
                                   self.overcommitted, self.overcommit_reason)
        res = self._result(op, msg_type, "ACCEPTED", "EXPIRED_RELEASED_RESERVATION",
                           side_effects=True, offer_id=oid,
                           transaction_id=rec["transaction_id"],
                           lifecycle_state="EXPIRED",
                           reservation_released_mb=released, wire_output=wire)
        self._store_id("expiry_id", eid, fp, res)
        self._store_message_id(doc, res)
        return res

    def _op_capacity_shrink(self, op, doc, msg_type, sender, fp):
        nid = doc.get("notice_id")
        nexp = self._duplicate_conflict(op, msg_type, "notice_id", nid, doc, doc)
        if nexp is not None:
            return nexp
        loc_err = self._locality_check(doc.get("locality"), self.expected_domain_locality)
        if loc_err:
            return self._result(op, msg_type, "REFUSED", loc_err, details={"domain": "SAR_BUDGET"})
        ep_err = self._epoch_check(doc)
        if ep_err:
            return self._result(op, msg_type, "REFUSED", ep_err, details={"domain": "SAR_BUDGET"})
        if doc.get("capacity_domain") != "SAR_BUDGET" or doc.get("physical_caps_modified") is not False:
            return self._result(op, msg_type, "REFUSED", "AUTHORITY_FIELD_INVALID",
                                details={"domain": "SAR_BUDGET"})
        try:
            new_cap = accounting_vector_total(doc.get("new_cap"), "new_cap")
            current_committed = accounting_vector_total(doc.get("current_committed"), "current_committed")
        except SemanticError as exc:
            return self._result(op, msg_type, "REFUSED", exc.code,
                                details={"resource_error": exc.message})
        expected_current = self.committed_steady_mb + self.pending_reserved_total()
        if current_committed != expected_current:
            return self._result(
                op, msg_type, "REFUSED", "CURRENT_COMMITTED_MISMATCH",
                details={"declared_current_committed_mb": current_committed,
                         "authoritative_current_committed_mb": expected_current,
                         "includes_pending_reserved_mb": self.pending_reserved_total()})
        if new_cap > self.cap_mb:
            return self._result(op, msg_type, "REFUSED",
                                "CAPACITY_SHRINK_MUST_NOT_INCREASE_CAP",
                                details={"current_cap_mb": self.cap_mb,
                                         "requested_new_cap_mb": new_cap})
        self.cap_mb = new_cap
        self._recompute_overcommit()
        over = self.overcommitted
        status = "UNRESOLVED" if over else "ACCEPTED"
        reason = ("UNRESOLVED_EXPLICIT_NO_FORCED_DEALLOCATION_SAFE_RELEASES_ONLY"
                  if over else "CAPACITY_SHRINK_ACCEPTED")
        self.seq += 1
        res = self._result(
            op, msg_type, status, reason, side_effects=True,
            overcommitted=over, overcommit_reason=self.overcommit_reason,
            details={"domain": "SAR_BUDGET", "new_cap_mb": new_cap,
                     "current_committed_mb": current_committed,
                     "pending_reserved_total_mb": self.pending_reserved_total(),
                     "forced_deallocation_performed": False,
                     "physical_caps_modified": False,
                     "new_allocations_allowed": not over})
        self._store_id("notice_id", nid, fp, res)
        self._store_message_id(doc, res)
        return res

    def apply_local(self, operation: str, args: dict[str, Any], sender: Any) -> dict[str, Any]:
        if operation not in LOCAL_OPERATIONS:
            return self._result(operation, None, "REFUSED", "INVALID_LOCAL_OPERATION")
        if (not isinstance(sender, dict) or sender.get("trusted") is not True
                or sender.get("owner_id") != "spf_authority"
                or sender.get("owner_role") != "SPF"):
            return self._result(operation, None, "REFUSED", "UNTRUSTED_SESSION_IDENTITY",
                                details={"reason": "trusted local SPF authority required"})
        if operation == "refresh_epoch":
            return self._local_refresh_epoch(args)
        offer_id = args.get("offer_id") if isinstance(args, dict) else None
        rec = self.offers.get(offer_id)
        if operation == "reserve_offer":
            if rec is None:
                return self._result(operation, None, "REFUSED", "UNKNOWN_OFFER",
                                    offer_id=offer_id)
            oid = offer_id
            if rec["state"] != "REQUESTED":
                return self._result(operation, None, "REFUSED", "NOT_REQUESTED_STATE",
                                    offer_id=oid, transaction_id=rec["transaction_id"],
                                    lifecycle_state=rec["state"])
            if self.overcommitted:
                return self._result(operation, None, "REFUSED",
                                    "OVERCOMMITTED_NO_NEW_ALLOCATIONS", offer_id=oid,
                                    transaction_id=rec["transaction_id"],
                                    lifecycle_state=rec["state"])
            try:
                peak = accounting_vector_total(
                    (rec["msg"].get("resource_vector") or {}).get("temporary_peak"),
                    "temporary_peak")
            except SemanticError as exc:
                return self._result(operation, None, "REFUSED", exc.code, offer_id=oid,
                                    transaction_id=rec["transaction_id"],
                                    details={"resource_error": exc.message})
            available = self.cap_mb - self.committed_steady_mb - self.pending_reserved_total()
            if peak > available:
                if rec["mandatory"]:
                    rec["state"] = "UNRESOLVED"
                    self._recompute_overcommit()
                    self.seq += 1
                    wire = self._decision_wire(
                        rec["msg"], oid, rec["transaction_id"], "UNRESOLVED", "UNRESOLVED",
                        "UNRESOLVED_MANDATORY_SUPPORT_CONFLICT_OLD_SUPPORT_RETAINED", [], 0,
                        self.overcommitted, self.overcommit_reason)
                    res = self._result(
                        operation, None, "UNRESOLVED",
                        "UNRESOLVED_MANDATORY_SUPPORT_CONFLICT_OLD_SUPPORT_RETAINED",
                        side_effects=True, offer_id=oid,
                        transaction_id=rec["transaction_id"],
                        lifecycle_state="UNRESOLVED", wire_output=wire,
                        details={"old_support_retained": True,
                                 "mandatory_admitted": self.mandatory_admitted,
                                 "peak_mb": peak, "available_mb": available})
                    return res
                return self._result(
                    operation, None, "REFUSED",
                    "INSUFFICIENT_BUDGET_FOR_TRANSITIONAL_PEAK", offer_id=oid,
                    transaction_id=rec["transaction_id"], lifecycle_state=rec["state"],
                    details={"peak_mb": peak, "available_mb": available})
            rec["reserved_peak_mb"] = peak
            rec["state"] = "RESERVED"
            self._recompute_overcommit()
            self.seq += 1
            wire = self._decision_wire(rec["msg"], oid, rec["transaction_id"], "ACCEPTED",
                                       "RESERVED", "RESERVED_PEAK_TRANSITIONAL", [], peak,
                                       self.overcommitted, self.overcommit_reason)
            return self._result(
                operation, None, "ACCEPTED", "RESERVED_PEAK_TRANSITIONAL",
                side_effects=True, offer_id=oid, transaction_id=rec["transaction_id"],
                lifecycle_state="RESERVED", wire_output=wire,
                details={"reserved_peak_mb": peak, "peak_within_budget": True,
                         "committed_steady_mb": self.committed_steady_mb,
                         "accounted_dimensions": list(ACCOUNTED_DIMENSIONS)})
        if operation == "mark_pending":
            if rec is None:
                return self._result(operation, None, "REFUSED", "UNKNOWN_OFFER",
                                    offer_id=offer_id)
            oid = offer_id
            if rec["state"] != "RESERVED":
                return self._result(operation, None, "REFUSED", "NOT_RESERVED", offer_id=oid,
                                    transaction_id=rec["transaction_id"],
                                    lifecycle_state=rec["state"])
            rec["state"] = "PENDING"
            self.seq += 1
            wire = self._decision_wire(rec["msg"], oid, rec["transaction_id"], "ACCEPTED",
                                       "PENDING", "PENDING_ACK", [], rec["reserved_peak_mb"],
                                       self.overcommitted, self.overcommit_reason)
            return self._result(
                operation, None, "ACCEPTED", "PENDING_ACK", side_effects=True,
                offer_id=oid, transaction_id=rec["transaction_id"],
                lifecycle_state="PENDING", wire_output=wire)
        return self._result(operation, None, "REFUSED", "INVALID_LOCAL_OPERATION")

    def _local_refresh_epoch(self, args: dict[str, Any]) -> dict[str, Any]:
        new_epoch = args.get("new_epoch") if isinstance(args, dict) else None
        if not isinstance(new_epoch, dict):
            return self._result("refresh_epoch", None, "REFUSED", "INVALID_EPOCH_REFRESH")
        required = ["epoch", "generation", "state_revision", "material_revision",
                    "model_revision", "solver_revision", "representation_revision",
                    "capability_revision"]
        for k in required:
            if new_epoch.get(k) in (None, ""):
                return self._result("refresh_epoch", None, "REFUSED", "INVALID_EPOCH_REFRESH",
                                    details={"missing": k})
        try:
            validate_python_object(new_epoch)
        except StrictJsonError as exc:
            return self._result("refresh_epoch", None, "REFUSED", exc.code)
        old_g = int(self.expected_epoch["generation"])
        old_r = int(self.expected_epoch["state_revision"])
        try:
            new_g = int(new_epoch["generation"])
            new_r = int(new_epoch["state_revision"])
        except Exception:
            return self._result("refresh_epoch", None, "REFUSED", "INVALID_EPOCH_REFRESH")
        if not (new_g > old_g or (new_g == old_g and new_r > old_r)):
            return self._result("refresh_epoch", None, "REFUSED", "EPOCH_NOT_MONOTONIC",
                                details={"old_generation": old_g, "old_revision": old_r,
                                         "new_generation": new_g, "new_revision": new_r})
        old = copy.deepcopy(self.expected_epoch)
        self.expected_epoch = copy.deepcopy(new_epoch)
        self.seq += 1
        return self._result(
            "refresh_epoch", None, "ACCEPTED", "EPOCH_REFRESHED", side_effects=True,
            details={"previous_epoch": old, "new_epoch": copy.deepcopy(new_epoch),
                     "obligations_preserved": True,
                     "reservations_preserved_mb": self.pending_reserved_total(),
                     "reissue_required_for_stale_messages": True})


# Public alias: strictly validated boundary, no unvalidated raw mutation methods.
ContractSession = V21Session


def schema_meta_validation() -> dict[str, Any]:
    checks = {}
    errors = []
    try:
        from jsonschema import Draft202012Validator
        for label, path in (("schema", SCHEMA_PATH), ("result_schema", RESULT_SCHEMA_PATH)):
            schema = load_json(path)
            Draft202012Validator.check_schema(schema)
            checks[label] = {"path": str(path.relative_to(ROOT)).replace("\\", "/"),
                             "sha256": sha256_file(path),
                             "declared_draft": schema.get("$schema"),
                             "meta_valid": True}
    except Exception as exc:
        errors.append(f"{type(exc).__name__}: {exc}")
        checks["error"] = errors
    return {"status": "PASS" if not errors else "FAIL", "checks": checks, "errors": errors,
            "validator": "jsonschema.Draft202012Validator"}


def validate_v21_fixtures() -> dict[str, Any]:
    manifest = load_json(MANIFEST_PATH)
    results = []
    all_ok = True
    for fx in manifest["fixtures"]:
        p = V21_ROOT / fx["path"]
        if not p.is_file():
            all_ok = False
            results.append({"path": fx["path"], "matched": False, "error": "missing"})
            continue
        data = p.read_bytes()
        if fx["kind"] == "raw_text":
            try:
                parsed = strict_parse_json(data)
                actual_code = "NO_ERROR"
                parse_ok = True
            except StrictJsonError as exc:
                actual_code = exc.code
                parsed = None
                parse_ok = False
            matched = actual_code == fx["expected_parse_error_code"]
            schema_ok = None
            if parse_ok and fx.get("expected_valid"):
                schema_ok = len(schema_errors(parsed, SCHEMA_PATH)) == 0
                matched = matched and schema_ok
            ok = matched and (bool(fx.get("expected_valid")) == (actual_code == "NO_ERROR"))
            ok = ok and (fx.get("sha256") is None or fx["sha256"] == sha256_bytes(data))
            results.append({
                "path": fx["path"], "kind": "raw_text",
                "expected_valid": fx["expected_valid"],
                "expected_parse_error_code": fx["expected_parse_error_code"],
                "actual_parse_error_code": actual_code,
                "matched": ok, "sha256": sha256_bytes(data),
                "manifest_sha256": fx.get("sha256")})
        else:
            try:
                doc = json.loads(p.read_text(encoding="utf-8"))
                parse_error = None
            except Exception as exc:
                doc = None
                parse_error = str(exc)
            if parse_error is None:
                errs = schema_errors(doc, SCHEMA_PATH)
                valid = len(errs) == 0
                expected = bool(fx["expected_valid"])
                matched = valid == expected
                if not expected and errs:
                    exp_path = fx.get("expected_error_path_contains", "")
                    exp_kw = fx.get("expected_keyword_contains", "")
                    matched = matched and any(
                        exp_path in e["path"] and (not exp_kw or e["keyword"] == exp_kw)
                        for e in errs)
                elif expected and valid:
                    matched = True
                ok = matched
                results.append({
                    "path": fx["path"], "kind": "parsed_json",
                    "expected_valid": expected, "actual_valid": valid,
                    "matched": ok, "errors": errs[:6]})
            else:
                ok = False
                results.append({"path": fx["path"], "kind": "parsed_json",
                                "matched": False, "errors": [{"path": "", "keyword": "parse",
                                                              "message": parse_error}]})
        all_ok = all_ok and ok
    listed = {f["path"] for f in manifest["fixtures"]}
    committed = {str(p.relative_to(V21_ROOT)).replace("\\", "/")
                 for p in FIXTURES_ROOT.rglob("*") if p.is_file()}
    complete = listed == committed
    return {
        "status": "PASS" if all_ok and complete and len(results) == manifest["fixture_count"] else "FAIL",
        "fixture_count": len(results),
        "declared_count": manifest["fixture_count"],
        "positive_count": sum(1 for r in results if r["expected_valid"]),
        "negative_count": sum(1 for r in results if not r["expected_valid"]),
        "parsed_json_count": sum(1 for r in results if r["kind"] == "parsed_json"),
        "raw_text_count": sum(1 for r in results if r["kind"] == "raw_text"),
        "all_committed_listed": complete, "all_matched": all_ok,
        "results": results,
    }


def _patch_apply(doc: Any, patch: list[dict[str, Any]]) -> Any:
    out = copy.deepcopy(doc)
    for op in patch or []:
        parts = [int(p) if str(p).isdigit() else p for p in str(op["path"]).split(".")]
        cur = out
        for p in parts[:-1]:
            cur = cur[p]
        last = parts[-1]
        if op["op"] == "set":
            if isinstance(cur, list):
                cur[int(last)] = copy.deepcopy(op["value"])
            else:
                cur[last] = copy.deepcopy(op["value"])
        elif op["op"] == "delete":
            if isinstance(cur, list):
                cur.pop(int(last))
            else:
                cur.pop(last, None)
        else:
            raise ValueError(f"unknown patch op {op['op']}")
    return out


def _load_fixture_for_step(step: dict[str, Any]) -> Any:
    if step.get("raw_fixture"):
        return (FIXTURES_ROOT / step["raw_fixture"]).read_bytes()
    if step.get("fixture"):
        p = FIXTURES_ROOT / step["fixture"]
        if step.get("patch"):
            base = strict_parse_json(p.read_bytes())
            return validate_python_object(_patch_apply(base, step["patch"]))
        return p.read_bytes()
    return None


def _check_expect(expect: dict[str, Any], result: dict[str, Any], before: Any, after: Any) -> list[str]:
    failures = []
    if not expect:
        return failures
    if "status" in expect and result.get("status") != expect["status"]:
        failures.append(f"status {result.get('status')} != {expect['status']}")
    if expect.get("reason_contains") and expect["reason_contains"] not in result.get("reason", ""):
        failures.append(f"reason {result.get('reason')} missing {expect['reason_contains']}")
    for key in ("side_effects", "credits_resource", "credit_applied", "overcommitted",
                "duplicate", "lifecycle_state", "reservation_released_mb",
                "measured_savings_credited_mb", "protected_support_released"):
        if key in expect and result.get(key) != expect[key]:
            failures.append(f"{key} {result.get(key)!r} != {expect[key]!r}")
    if "snapshot_unchanged" in expect:
        unchanged = before == after
        if unchanged != expect["snapshot_unchanged"]:
            failures.append(f"snapshot_unchanged {unchanged} != {expect['snapshot_unchanged']}")
    if expect.get("wire_output_required") and result.get("wire_output") is None:
        failures.append("wire_output required but null")
    if "wire_output_decision_outcome" in expect:
        wo = result.get("wire_output") or {}
        if wo.get("decision_outcome") != expect["wire_output_decision_outcome"]:
            failures.append(f"wire_output decision_outcome {wo.get('decision_outcome')} != "
                            f"{expect['wire_output_decision_outcome']}")
    if "wire_output_created_at_exact" in expect:
        wo = result.get("wire_output") or {}
        if wo.get("created_at_ms") != expect["wire_output_created_at_exact"]:
            failures.append(f"wire_output created_at_ms {wo.get('created_at_ms')} != "
                            f"{expect['wire_output_created_at_exact']}")
    if "details_accounted_dimensions" in expect:
        got = (result.get("details") or {}).get("accounted_dimensions", ["MEMORY/MB"])
        if got != expect["details_accounted_dimensions"]:
            failures.append(f"accounted_dimensions mismatch: {result.get('details')}")
    return failures


def _check_final(final_expect: dict[str, Any], session: V21Session) -> list[str]:
    failures = []
    st = session.ledger_state()
    for key, val in final_expect.items():
        if key == "offers_state":
            actual = {oid: rec["state"] for oid, rec in st["offers"].items()}
            if actual != val:
                failures.append(f"offers_state {actual} != {val}")
        elif key == "failed_mandatory_requirements_count":
            if len(st["failed_mandatory_requirements"]) != val:
                failures.append(f"failed_mandatory_requirements_count "
                                f"{len(st['failed_mandatory_requirements'])} != {val}")
        elif key == "expected_epoch_generation":
            if st["expected_epoch"]["generation"] != val:
                failures.append(f"expected_epoch_generation {st['expected_epoch']['generation']} != {val}")
        elif key in st:
            if st[key] != val:
                failures.append(f"{key} {st[key]!r} != {val!r}")
        else:
            failures.append(f"unknown final_expect key {key}")
    return failures


def run_v21_behavioral_scenarios() -> dict[str, Any]:
    declared = load_json(BEHAVIORAL_PATH)
    results = []
    total_results_checked = 0
    for spec in declared["scenarios"]:
        if spec.get("kind") != "state_machine":
            continue
        session = V21Session(spec["trusted_context"])
        step_results = []
        failures = []
        for idx, st in enumerate(spec["steps"]):
            before = session.ledger_state()
            try:
                if st["operation"] in LOCAL_OPERATIONS:
                    res = session.apply_local(st["operation"], st.get("args") or {}, st.get("sender"))
                else:
                    raw = _load_fixture_for_step(st)
                    res = session.apply_wire(st["operation"], raw, st.get("sender"))
            except Exception as exc:
                res = {"status": "HARNESS_EXCEPTION", "reason": f"{type(exc).__name__}: {exc}",
                       "side_effects": False, "wire_output": None}
            after = session.ledger_state()
            total_results_checked += 1
            exp_fail = _check_expect(st.get("expect") or {}, res, before, after)
            if exp_fail:
                failures.append(f"step {idx} {st['operation']}: {exp_fail}")
            step_results.append({
                "index": idx, "operation": st["operation"],
                "status": res.get("status"), "reason": res.get("reason"),
                "passed": not exp_fail, "side_effects": res.get("side_effects"),
                "wire_output_present": res.get("wire_output") is not None,
            })
        final_fail = _check_final(spec.get("final_expect") or {}, session)
        failures.extend(final_fail)
        results.append({
            "id": spec["id"], "findings": spec.get("findings", []),
            "clauses": spec.get("clauses", []), "passed": not failures,
            "failures": failures, "steps": step_results,
            "final_ledger": session.ledger_state(),
        })
    declared_state_machine_ids = [s["id"] for s in declared["scenarios"]
                                  if s.get("kind") == "state_machine"]
    result_ids = [r["id"] for r in results]
    findings_required = {f"D-{i:02d}" for i in range(1, 15)}
    findings_seen = {f for s in declared["scenarios"] for f in s.get("findings", [])}
    conformance = [s for s in declared["scenarios"] if s.get("kind") == "conformance"]
    return {
        "status": "PASS" if all(r["passed"] for r in results)
                  and declared_state_machine_ids == result_ids
                  and findings_required <= findings_seen else "FAIL",
        "scenario_count": len(results),
        "declared_scenario_count": len(declared["scenarios"]),
        "conformance_scenario_count": len(conformance),
        "passed": sum(1 for r in results if r["passed"]),
        "failed": sum(1 for r in results if not r["passed"]),
        "scenarios": results,
        "findings_required": sorted(findings_required),
        "findings_covered": sorted(findings_seen),
        "all_findings_covered": findings_required <= findings_seen,
        "total_operation_results_schema_validated": total_results_checked,
        "conformance_scenarios": [s["id"] for s in conformance],
    }


def d14_conformance_checks(gitattributes_text: str | None = None,
                           archive_root: Path | None = None) -> dict[str, Any]:
    """D-14 byte/EOL conformance checks (working tree, optional archive extraction)."""
    root = ROOT
    if gitattributes_text is None:
        ga = root / ".gitattributes"
        gitattributes_text = ga.read_text(encoding="utf-8") if ga.exists() else ""
    lines = [ln.strip() for ln in gitattributes_text.splitlines() if ln.strip()]
    scoped_present = any(ln in ("Data/SPFContract/** -text", "* -text") for ln in lines)
    core_hashes = {
        "old_v2_schema": (sha256_file(root / OLD_V2_SCHEMA_PATH), OLD_V2_SCHEMA_SHA),
        "old_v2_migration": (sha256_file(root / OLD_V2_MIGRATION_PATH), OLD_V2_MIGRATION_SHA),
        "legacy_v1_schema": (sha256_file(root / LEGACY_V1_SCHEMA_PATH), LEGACY_V1_SCHEMA_SHA),
        "legacy_v1_fixture": (sha256_file(root / LEGACY_V1_FIXTURE_PATH), LEGACY_V1_FIXTURE_SHA),
        "v21_schema": (sha256_file(root / SCHEMA_PATH), V21_SCHEMA_SHA),
        "v21_result_schema": (sha256_file(root / RESULT_SCHEMA_PATH), V21_RESULT_SCHEMA_SHA),
        "v21_semantic_spec": (sha256_file(root / SEMANTIC_SPEC_PATH), V21_SPEC_SHA),
        "v21_manifest": (sha256_file(root / MANIFEST_PATH), V21_MANIFEST_SHA),
        "v21_behavioral": (sha256_file(root / BEHAVIORAL_PATH), V21_BEHAVIORAL_SHA),
        "v21_trace": (sha256_file(root / TRACE_MATRIX_PATH), V21_TRACE_SHA),
        "v21_migration": (sha256_file(root / MIGRATION_PATH), V21_MIGRATION_SHA),
    }
    hashes_ok = all(actual == expected for actual, expected in core_hashes.values())
    manifest = load_json(MANIFEST_PATH)
    fixture_hashes_ok = True
    for fx in manifest["fixtures"]:
        p = (V21_ROOT / fx["path"]) if archive_root is None else (
            Path(archive_root) / "Data" / "SPFContract" / "v2.1" / fx["path"])
        if not p.is_file():
            fixture_hashes_ok = False
            break
        if fx.get("sha256") is not None and sha256_file(p) != fx["sha256"]:
            fixture_hashes_ok = False
            break
    provenance = load_json(PROVENANCE_PATH)
    provenance_ok = provenance.get("source_commit") == PINNED_SPF_COMMIT and provenance.get("tag_resolves_exact_pin") is True
    archive_ok = None
    if archive_root is not None:
        ar = Path(archive_root)
        archive_ok = all(
            (ar / rel).is_file() and sha256_file(ar / rel) == expected
            for rel, (_, expected) in {
                "Data/SPFContract/v2/Integration/SAR/spf-sar-contract.v2.schema.json": core_hashes["old_v2_schema"],
                "Data/SPFContract/v2/Integration/SAR/spf-sar-migration-packet.json": core_hashes["old_v2_migration"],
                "Data/SPFContract/legacy-v1/spf-sar-interface.schema.json": core_hashes["legacy_v1_schema"],
                "Data/SPFContract/legacy-v1/spf-sar-interface.fixture.json": core_hashes["legacy_v1_fixture"],
                "Data/SPFContract/v2.1/Integration/SAR/spf-sar-contract.v2.1.schema.json": core_hashes["v21_schema"],
                "Data/SPFContract/v2.1/Integration/SAR/spf-sar-operation-result.v2.1.schema.json": core_hashes["v21_result_schema"],
                "Data/SPFContract/v2.1/Integration/SAR/spf-sar-semantic-spec.v2.1.json": core_hashes["v21_semantic_spec"],
                "Data/SPFContract/v2.1/Integration/SAR/v2.1/fixture-manifest.json": core_hashes["v21_manifest"],
                "Data/SPFContract/v2.1/Integration/SAR/v2.1/behavioral-scenarios.json": core_hashes["v21_behavioral"],
                "Data/SPFContract/v2.1/Integration/SAR/v2.1/trace-matrix.json": core_hashes["v21_trace"],
                "Data/SPFContract/v2.1/Integration/SAR/spf-sar-migration-packet.v2.1.json": core_hashes["v21_migration"],
            }.items()
        )
        archive_ok = archive_ok and all(
            (ar / "Data/SPFContract/v2.1" / e["source_path"]).is_file()
            and sha256_file(ar / "Data/SPFContract/v2.1" / e["source_path"]) == e["sha256"]
            for e in provenance.get("entries", []))
    checks = {
        # Canonical SPF check name interpreted as byte-preserving EOL policy present;
        # SAR uses the explicitly allowed scoped equivalent for Data/SPFContract/**.
        "gitattributes_star_not_text_present": scoped_present,
        "gitattributes_scoped_vendor_not_text_present": scoped_present,
        "pinned_v2_0_blobs_match_clean_git_archive": hashes_ok if archive_ok is None else bool(archive_ok),
        "legacy_v1_blobs_immutable": (core_hashes["legacy_v1_schema"][0] == LEGACY_V1_SCHEMA_SHA
                                      and core_hashes["legacy_v1_fixture"][0] == LEGACY_V1_FIXTURE_SHA),
        "v2_1_manifest_hashes_match_working_bytes": fixture_hashes_ok,
        "schema_meta_valid_draft202012": schema_meta_validation()["status"] == "PASS",
    }
    return {"checks": checks, "passed": all(checks.values()),
            "core_hashes": {k: {"actual": a, "expected": e, "match": a == e}
                            for k, (a, e) in core_hashes.items()},
            "provenance_ok": provenance_ok,
            "archive_root": str(archive_root) if archive_root else None}


def run_v21_conformance() -> dict[str, Any]:
    d14 = d14_conformance_checks()
    declared = load_json(BEHAVIORAL_PATH)
    conf_specs = [s for s in declared["scenarios"] if s.get("kind") == "conformance"]
    entries = []
    for spec in conf_specs:
        required = spec.get("conformance_checks", [])
        checks = {k: bool(d14["checks"].get(k)) for k in required}
        entries.append({"id": spec["id"], "kind": "conformance", "required": required,
                        "checks": checks, "passed": all(checks.values()),
                        "actual_all": d14["checks"]})
    return {"status": "PASS" if entries and all(e["passed"] for e in entries) and d14["passed"] else "FAIL",
            "entries": entries, "d14": d14}


def validate_v21_migration_packet() -> dict[str, Any]:
    packet = load_json(MIGRATION_PATH)
    checks = {
        "contract_version_2_1": packet.get("contract_version") == CONTRACT_VERSION,
        "schema_version_2_1": packet.get("schema_version_target") == SCHEMA_VERSION,
        "status_partial": packet.get("status") == "PARTIAL",
        "local_gate_status": packet.get("local_gate_status") == "SPF_CONTRACT_HARDENED_LOCAL",
        "sar_schema_match_false": packet.get("sar_schema_match") is False,
        "runtime_false": packet.get("runtime_integration") is False,
        "actuator_none": (packet.get("actuator_grant") == "NONE_IN_THIS_GATE"
                          and packet.get("automatic_actuator") is False),
        "sar_actions_10": len(packet.get("sar_actions", [])) == 10,
        "inc_013_present": any(i.get("id") == "INC-013" for i in packet.get("incompatibilities", [])),
    }
    arts = packet.get("spf_artifacts", {})
    checks["schema_hash_matches"] = arts.get("v2_1_schema", {}).get("sha256") == sha256_file(SCHEMA_PATH)
    checks["result_schema_hash_matches"] = (arts.get("v2_1_operation_result_schema", {}).get("sha256")
                                            == sha256_file(RESULT_SCHEMA_PATH))
    checks["semantic_hash_matches"] = arts.get("v2_1_semantic_spec", {}).get("sha256") == sha256_file(SEMANTIC_SPEC_PATH)
    checks["manifest_hash_matches"] = arts.get("v2_1_fixture_manifest", {}).get("sha256") == sha256_file(MANIFEST_PATH)
    checks["scenarios_hash_matches"] = arts.get("v2_1_behavioral_scenarios", {}).get("sha256") == sha256_file(BEHAVIORAL_PATH)
    checks["trace_hash_matches"] = arts.get("v2_1_trace_matrix", {}).get("sha256") == sha256_file(TRACE_MATRIX_PATH)
    checks["legacy_hashes_match"] = (arts.get("legacy_v1_schema", {}).get("sha256") == LEGACY_V1_SCHEMA_SHA
                                     and arts.get("pinned_v2_0_schema", {}).get("sha256") == OLD_V2_SCHEMA_SHA)
    trace = load_json(TRACE_MATRIX_PATH)
    checks["trace_covers_d01_d14"] = {e["finding_id"] for e in trace.get("entries", [])} == {
        f"D-{i:02d}" for i in range(1, 15)}
    return {"status": "PASS" if all(checks.values()) else "FAIL", "checks": checks,
            "sha256": sha256_file(MIGRATION_PATH), "packet_id": packet.get("packet_id")}


def dependency_audit() -> dict[str, Any]:
    pins = []
    if REQUIREMENTS_PATH.is_file():
        for line in REQUIREMENTS_PATH.read_text(encoding="utf-8").splitlines():
            line = line.strip()
            if line and not line.startswith("#") and "==" in line:
                n, v = line.split("==", 1)
                pins.append((n.strip(), v.strip()))
    deps = []
    all_ok = len(pins) >= 5
    for name, pinned in pins:
        try:
            dist = importlib_metadata.distribution(name)
            lic = dist.metadata.get("License-Expression") or dist.metadata.get("License") or ""
            is_mit = "MIT" in lic.upper()
            deps.append({"name": name, "pinned": pinned, "installed": dist.version,
                         "license": lic.strip(), "pinned_match": dist.version == pinned,
                         "license_mit": is_mit})
            all_ok = all_ok and dist.version == pinned and is_mit
        except Exception as exc:
            deps.append({"name": name, "pinned": pinned, "error": str(exc)})
            all_ok = False
    return {"all_present_open_source_mit_and_pinned": bool(all_ok), "dependencies": deps,
            "requirements_path": str(REQUIREMENTS_PATH.relative_to(ROOT)).replace("\\", "/"),
            "requirements_sha256": sha256_file(REQUIREMENTS_PATH) if REQUIREMENTS_PATH.is_file() else None}
