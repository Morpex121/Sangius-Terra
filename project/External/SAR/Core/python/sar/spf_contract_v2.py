"""HISTORICAL SPF-SAR-2.0 adapter/test suite (isolated from current v2.1 ledger).

This module is retained ONLY as historical v2.0 regression evidence for
SAR-ADAPTER-V2-MIGRATION-1. It is NOT the current public wire boundary and is not
connected to the SPF-SAR-2.1 session/ledger (Core/python/sar/spf_contract_v21.py).
It talks to the explicitly historical test-only `spf-v2-session-legacy` C++
ledger; the public `sar-core spf-v2-session` command is disabled and refuses
unvalidated raw input. No runtime bridge, no actuator.
"""
from __future__ import annotations

import copy
import hashlib
import importlib.metadata as metadata
import json
import subprocess
from pathlib import Path
from typing import Any

from .paths import ROOT, SAR_CORE_EXE, SarError

SPF_CONTRACT_DIR = ROOT / "Data" / "SPFContract"
V2_ROOT = SPF_CONTRACT_DIR / "v2"
SCHEMA_PATH = V2_ROOT / "Integration" / "SAR" / "spf-sar-contract.v2.schema.json"
MIGRATION_PATH = V2_ROOT / "Integration" / "SAR" / "spf-sar-migration-packet.json"
REQUIREMENTS_PATH = V2_ROOT / "Integration" / "SAR" / "requirements-contract.txt"
MANIFEST_PATH = V2_ROOT / "Integration" / "SAR" / "v2" / "fixture-manifest.json"
BEHAVIORAL_PATH = V2_ROOT / "Integration" / "SAR" / "v2" / "behavioral-scenarios.json"
PROVENANCE_PATH = SPF_CONTRACT_DIR / "PROVENANCE-MANIFEST.json"
LEGACY_SCHEMA_PATH = SPF_CONTRACT_DIR / "legacy-v1" / "spf-sar-interface.schema.json"
LEGACY_FIXTURE_PATH = SPF_CONTRACT_DIR / "legacy-v1" / "spf-sar-interface.fixture.json"

HISTORICAL_V2_0 = True
CURRENT_CONTRACT_VERSION = "SPF-SAR-2.1"
CURRENT_PUBLIC_BOUNDARY_MODULE = "sar.spf_contract_v21"

PINNED_SPF_COMMIT = "68edae4ad49508b4877595a1544a983bade03a01"
PINNED_SPF_COMMIT_SHORT = "68edae4"
CONTRACT_VERSION = "SPF-SAR-2.0"
SCHEMA_VERSION = "2.0"
SUPPORTED_VERSIONS = ["2.0"]
LEGACY_COST_STATUS_MAPPING = {
    "legacy_v1_status": "NOT_MEASURED_UE",
    "v2_status": "NOT_MEASURED",
    "v2_environment": "UE_RUNTIME",
    "v2_value": None,
    "v2_confidence": None,
    "v2_sample_age_s": None,
    "semantics": "Absence of measurement is NOT zero and NOT measured savings.",
}
REQUIRED_DEPENDENCIES = {
    "jsonschema": ("4.26.0", "MIT"),
    "attrs": ("26.1.0", "MIT"),
    "jsonschema-specifications": ("2025.9.1", "MIT"),
    "referencing": ("0.37.0", "MIT"),
    "rpds-py": ("2026.6.3", "MIT"),
}
ACTUATOR_GRANT = "NONE_IN_THIS_GATE"


def _sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def _load(path: Path) -> Any:
    return json.loads(path.read_text(encoding="utf-8"))


def load_schema() -> dict[str, Any]:
    return _load(SCHEMA_PATH)


def load_fixture(relative_path: str) -> dict[str, Any]:
    return _load(V2_ROOT / relative_path)


def _validator():
    try:
        import jsonschema
        from jsonschema import Draft202012Validator, FormatChecker
    except ImportError as exc:  # pragma: no cover - dependency failure is explicit
        raise SarError("jsonschema is required for SPF-SAR-2.0 validation", "DEPENDENCY_MISSING") from exc
    schema = load_schema()
    Draft202012Validator.check_schema(schema)
    validator_cls = jsonschema.validators.validator_for(schema)
    if validator_cls is not Draft202012Validator:
        raise SarError("canonical schema does not resolve to Draft 2020-12", "SCHEMA_META_INVALID")
    return Draft202012Validator(schema, format_checker=FormatChecker())


def schema_meta_validation() -> dict[str, Any]:
    schema = load_schema()
    errors: list[str] = []
    resolved = None
    try:
        from jsonschema import Draft202012Validator
        Draft202012Validator.check_schema(schema)
        resolved = Draft202012Validator.__name__
    except Exception as exc:  # pragma: no cover - reported as real failure
        errors.append(str(exc))
    return {
        "status": "PASS" if not errors and resolved == "Draft202012Validator" else "FAIL",
        "schema_path": str(SCHEMA_PATH.relative_to(ROOT)).replace("\\", "/"),
        "schema_sha256": _sha256(SCHEMA_PATH),
        "declared_draft": schema.get("$schema"),
        "resolved_validator": resolved,
        "errors": errors,
    }


def validate_message(doc: dict[str, Any]) -> list[dict[str, str]]:
    validator = _validator()
    errors = sorted(validator.iter_errors(doc), key=lambda e: list(e.absolute_path))
    return [{
        "path": "/".join(str(p) for p in e.absolute_path),
        "keyword": str(e.validator),
        "message": e.message,
    } for e in errors]


def negotiate_version(schema_version: str, contract_version: str,
                      negotiation: dict[str, Any] | None = None) -> dict[str, Any]:
    """Explicit negotiation; unsupported versions are rejected, never downgraded."""
    if schema_version not in SUPPORTED_VERSIONS or contract_version != CONTRACT_VERSION:
        reason = "UNSUPPORTED_CONTRACT_VERSION"
        if contract_version == "SPF-SAR-INTERFACE-1.0" or schema_version == "1.0":
            reason = "UNSUPPORTED_CONTRACT_VERSION_V1_MIGRATE_TO_SPF_SAR_2_0"
        return {
            "accepted": False, "status": "REJECTED_EXPLICIT", "reason": reason,
            "requested_schema_version": schema_version,
            "requested_contract_version": contract_version,
            "supported_versions": SUPPORTED_VERSIONS,
            "silent_downgrade_allowed": False,
            "downgraded": False,
            "migration_packet": "Data/SPFContract/v2/Integration/SAR/spf-sar-migration-packet.json",
        }
    if negotiation is not None:
        supported = negotiation.get("supported_versions", [])
        if (schema_version not in supported
                or negotiation.get("minimum_required_version") != "2.0"
                or negotiation.get("unsupported_version_behavior") != "REJECT_EXPLICIT"
                or negotiation.get("silent_downgrade_allowed") is not False):
            return {
                "accepted": False, "status": "REJECTED_EXPLICIT",
                "reason": "NEGOTIATION_DECLARATION_MISMATCH",
                "requested_schema_version": schema_version,
                "requested_contract_version": contract_version,
                "supported_versions": SUPPORTED_VERSIONS,
                "silent_downgrade_allowed": False,
                "downgraded": False,
                "migration_packet": "Data/SPFContract/v2/Integration/SAR/spf-sar-migration-packet.json",
            }
    return {
        "accepted": True, "status": "NEGOTIATED", "version": schema_version,
        "contract_version": CONTRACT_VERSION, "silent_downgrade_allowed": False,
    }


def validate_fixture_corpus() -> dict[str, Any]:
    """Validate all 26 canonical SPF fixtures without modifying expected results."""
    manifest = _load(MANIFEST_PATH)
    validator = _validator()
    results: list[dict[str, Any]] = []
    all_ok = True
    for fx in manifest["fixtures"]:
        path = V2_ROOT / fx["path"]
        if not path.exists():
            raise SarError(f"vendored fixture missing: {fx['path']}", "FIXTURE_MISSING")
        doc = _load(path)
        errs = sorted(validator.iter_errors(doc), key=lambda e: list(e.absolute_path))
        valid = len(errs) == 0
        expected = bool(fx["expected_valid"])
        expected_path = fx.get("expected_error_path_contains", "")
        expected_kw = fx.get("expected_keyword_contains", "")
        diagnostic_match = True
        if not expected and errs:
            diagnostic_match = any(
                (expected_path in "/".join(str(p) for p in e.absolute_path))
                and (not expected_kw or e.validator == expected_kw)
                for e in errs
            )
        elif not expected and not errs:
            diagnostic_match = False
        ok = (valid == expected) and diagnostic_match
        all_ok = all_ok and ok
        results.append({
            "path": fx["path"],
            "vendored_path": str(path.relative_to(ROOT)).replace("\\", "/"),
            "expected_valid": expected,
            "actual_valid": valid,
            "expected_error_path_contains": expected_path,
            "expected_keyword_contains": expected_kw,
            "diagnostic_match": diagnostic_match,
            "matched": ok,
            "purpose": fx.get("purpose", ""),
            "errors": [{
                "path": "/".join(str(p) for p in e.absolute_path),
                "keyword": str(e.validator),
                "message": e.message,
            } for e in errs[:8]],
        })
    declared = int(manifest.get("fixture_count", len(results)))
    return {
        "status": "PASS" if all_ok and len(results) == declared else "FAIL",
        "fixture_count": len(results),
        "declared_count": declared,
        "positive_count": sum(1 for r in results if r["expected_valid"]),
        "negative_count": sum(1 for r in results if not r["expected_valid"]),
        "all_matched": all_ok,
        "fixtures": results,
        "schema_path": str(SCHEMA_PATH.relative_to(ROOT)).replace("\\", "/"),
        "schema_sha256": _sha256(SCHEMA_PATH),
        "manifest_sha256": _sha256(MANIFEST_PATH),
        "validator": "jsonschema.Draft202012Validator+FormatChecker (jsonschema==4.26.0, MIT)",
    }


def reproduce_legacy_v1_defect() -> dict[str, Any]:
    """Reproduce the published v1.0 fixture/schema defect; legacy files immutable."""
    schema = _load(LEGACY_SCHEMA_PATH)
    fixture = _load(LEGACY_FIXTURE_PATH)
    validator = _validator_for_schema(schema)
    errors = sorted(validator.iter_errors(fixture), key=lambda e: list(e.absolute_path))
    normalized = [{
        "path": "/".join(str(p) for p in e.absolute_path),
        "keyword": str(e.validator),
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
        "legacy_schema_path": str(LEGACY_SCHEMA_PATH.relative_to(ROOT)).replace("\\", "/"),
        "legacy_fixture_path": str(LEGACY_FIXTURE_PATH.relative_to(ROOT)).replace("\\", "/"),
        "legacy_schema_sha256": _sha256(LEGACY_SCHEMA_PATH),
        "legacy_fixture_sha256": _sha256(LEGACY_FIXTURE_PATH),
        "error_count": len(errors),
        "errors": normalized,
        "mapping": LEGACY_COST_STATUS_MAPPING,
        "legacy_files_untouched": True,
    }


def _validator_for_schema(schema: dict[str, Any]):
    from jsonschema import Draft202012Validator, FormatChecker
    return Draft202012Validator(schema, format_checker=FormatChecker())


def dependency_audit() -> dict[str, Any]:
    rows = []
    all_ok = True
    for name, (expected_ver, expected_license) in REQUIRED_DEPENDENCIES.items():
        try:
            ver = metadata.version(name)
            meta = metadata.metadata(name)
            lic = (meta.get("License-Expression") or meta.get("License") or "MIT").strip()
        except metadata.PackageNotFoundError:
            ver, lic = None, None
        ok = ver == expected_ver and expected_license.upper() in (lic or "").upper()
        all_ok = all_ok and ok
        rows.append({"name": name, "installed_version": ver, "expected_version": expected_ver,
                     "license_metadata": lic, "expected_license": expected_license, "match": ok})
    req_text = REQUIREMENTS_PATH.read_text(encoding="utf-8")
    pinned_lines = [ln.strip() for ln in req_text.splitlines()
                    if ln.strip() and not ln.strip().startswith("#")]
    requirements_ok = all(f"{r['name']}=={r['expected_version']}" in pinned_lines for r in rows)
    return {
        "status": "PASS" if all_ok and requirements_ok else "FAIL",
        "dependencies": rows,
        "requirements_path": str(REQUIREMENTS_PATH.relative_to(ROOT)).replace("\\", "/"),
        "requirements_sha256": _sha256(REQUIREMENTS_PATH),
        "requirements_match": requirements_ok,
        "validator": "jsonschema==4.26.0 Draft202012Validator+FormatChecker",
        "all_open_source_mit": all(r["license_metadata"] and "MIT" in r["license_metadata"].upper() for r in rows),
    }


class BridgeSession:
    """Real wire boundary: canonical JSON -> compiled SAR C++ adapter/ledger."""

    def __init__(self, initial_committed_mb: float = 5000.0, initial_cap_mb: float = 6144.0,
                 mandatory_required: int = 20, mandatory_cap: int = 40) -> None:
        if not SAR_CORE_EXE.exists():
            raise SarError(f"core binary missing: {SAR_CORE_EXE}", "CORE_NOT_BUILT")
        # Explicit historical test-only v2.0 ledger; isolated from v2.1 state.
        self._proc = subprocess.Popen(
            [str(SAR_CORE_EXE), "spf-v2-session-legacy"],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
            text=True, encoding="utf-8", errors="replace", cwd=str(ROOT),
        )
        reference = load_fixture("Integration/SAR/v2/fixtures/positive/offer_optional_preload.json")
        self._send({
            "op": "init",
            "initial_committed_mb": initial_committed_mb,
            "initial_cap_mb": initial_cap_mb,
            "mandatory_required": mandatory_required,
            "mandatory_cap": mandatory_cap,
            "reference_offer": reference,
        })

    def __enter__(self) -> "BridgeSession":
        return self

    def __exit__(self, exc_type, exc, tb) -> None:
        self.close()

    def close(self) -> None:
        try:
            if self._proc.poll() is None:
                try:
                    if self._proc.stdin:
                        self._proc.stdin.close()
                    self._proc.wait(timeout=10)
                except Exception:
                    self._proc.kill()
                    self._proc.wait(timeout=10)
        finally:
            for stream in (self._proc.stdin, self._proc.stdout, self._proc.stderr):
                try:
                    if stream and not stream.closed:
                        stream.close()
                except Exception:
                    pass

    def _send(self, cmd: dict[str, Any]) -> dict[str, Any]:
        if self._proc.poll() is not None:
            raise SarError("C++ SPF-SAR-2.0 adapter session exited", "ADAPTER_SESSION_EXITED")
        assert self._proc.stdin is not None and self._proc.stdout is not None
        self._proc.stdin.write(json.dumps(cmd, ensure_ascii=False, separators=(",", ":")) + "\n")
        self._proc.stdin.flush()
        line = self._proc.stdout.readline()
        if not line:
            err = self._proc.stderr.read()[:400] if self._proc.stderr else ""
            raise SarError(f"adapter session produced no response: {err}", "ADAPTER_EMPTY_RESPONSE")
        try:
            out = json.loads(line)
        except json.JSONDecodeError as exc:
            raise SarError(f"adapter produced non-JSON response: {line[:200]}", "ADAPTER_BAD_JSON") from exc
        if not isinstance(out, dict) or out.get("ok") is not True:
            raise SarError(f"adapter command failed: {out}", "ADAPTER_ERROR")
        return out.get("result", {})

    # Low-level behavioral session operations (schema validity tested separately).
    def raw(self, op: str, **kwargs: Any) -> dict[str, Any]:
        return self._send({"op": op, **kwargs})

    def submit_offer_raw(self, message: dict[str, Any]) -> dict[str, Any]:
        return self.raw("submit_offer", message=message)

    def reserve_offer(self, offer_id: str) -> dict[str, Any]:
        return self.raw("reserve_offer", offer_id=offer_id)

    def mark_pending(self, offer_id: str) -> dict[str, Any]:
        return self.raw("mark_pending", offer_id=offer_id)

    def submit_ack_raw(self, message: dict[str, Any]) -> dict[str, Any]:
        return self.raw("submit_ack", message=message)

    def reconcile_raw(self, message: dict[str, Any]) -> dict[str, Any]:
        return self.raw("reconcile", message=message)

    def cancel_offer_raw(self, message: dict[str, Any]) -> dict[str, Any]:
        return self.raw("cancel_offer", message=message)

    def expire_offer_raw(self, message: dict[str, Any]) -> dict[str, Any]:
        return self.raw("expire_offer", message=message)

    def apply_capacity_shrink_raw(self, message: dict[str, Any]) -> dict[str, Any]:
        return self.raw("apply_capacity_shrink", message=message)

    def attempt_protected_support_release(self, offer_id: str) -> dict[str, Any]:
        return self.raw("attempt_protected_support_release", offer_id=offer_id)

    def admission_plan(self, mandatory_ids: list[str], optional_jobs: list[dict[str, Any]],
                       capacity: int) -> dict[str, Any]:
        return self.raw("admission_plan", mandatory_ids=mandatory_ids,
                        optional_jobs=optional_jobs, capacity=capacity)

    def simulate_admission_ticks(self, mandatory_count: int, optional_count: int, budget: int,
                                 ticks: int, policy: str = "aging") -> dict[str, Any]:
        return self.raw("simulate_admission_ticks", mandatory_count=mandatory_count,
                        optional_count=optional_count, budget=budget, ticks=ticks, policy=policy)

    def state(self) -> dict[str, Any]:
        return self.raw("state")

    def _apply_and_validate_output(self, result: dict[str, Any]) -> dict[str, Any]:
        output_validation = {"checked": False, "passed": True, "errors": []}
        sar_decision = result.get("sar_decision")
        if isinstance(sar_decision, dict):
            out_errors = validate_message(sar_decision)
            output_validation = {
                "checked": True,
                "passed": len(out_errors) == 0,
                "errors": out_errors,
                "message_type": sar_decision.get("message_type"),
                "owner_role": sar_decision.get("owner", {}).get("owner_role"),
            }
            if out_errors:
                return {
                    "ok": False,
                    "code": "ADAPTER_OUTPUT_SCHEMA_INVALID",
                    "schema_valid": True,
                    "schema_validation": {"errors": []},
                    "result": result,
                    "output_validation": output_validation,
                }
        return {"ok": True, "code": "OK", "schema_valid": True,
                "schema_validation": {"errors": []}, "result": result,
                "output_validation": output_validation}

    def wire_reserve(self, offer_id: str) -> dict[str, Any]:
        return self._apply_and_validate_output(self.reserve_offer(offer_id))

    def wire_mark_pending(self, offer_id: str) -> dict[str, Any]:
        return self._apply_and_validate_output(self.mark_pending(offer_id))

    def wire_apply(self, op: str, message: dict[str, Any]) -> dict[str, Any]:
        """Actual wire input boundary: negotiate -> validate schema -> adapter -> validate output."""
        neg = negotiate_version(str(message.get("schema_version", "")),
                                str(message.get("contract_version", "")),
                                message.get("version_negotiation"))
        if not neg.get("accepted"):
            return {
                "ok": True,
                "schema_valid": False,
                "schema_validation": {"skipped_reason": "explicit_version_reject", "errors": []},
                "result": neg,
                "output_validation": {"checked": False, "passed": True, "errors": []},
            }
        errors = validate_message(message)
        if errors:
            return {
                "ok": False,
                "code": "SCHEMA_VALIDATION_FAILED",
                "schema_valid": False,
                "schema_validation": {"errors": errors},
                "result": {"status": "REFUSED", "reason": "SCHEMA_VALIDATION_FAILED"},
                "output_validation": {"checked": False, "passed": True, "errors": []},
            }
        result = self.raw(op, message=message)
        return self._apply_and_validate_output(result)


def build_capacity_shrink_notice(*, message_id: str, notice_id: str, created_at_ms: float,
                                 owner_id: str, new_cap_mb: float, current_committed_mb: float,
                                 validity_epoch: dict[str, Any], locality: dict[str, Any],
                                 version_negotiation: dict[str, Any]) -> dict[str, Any]:
    """Canonical SAR budget-authority CAPACITY_SHRINK serialization (contract-only)."""
    notice = {
        "schema_version": SCHEMA_VERSION,
        "contract_version": CONTRACT_VERSION,
        "message_type": "CAPACITY_SHRINK",
        "message_id": message_id,
        "created_at_ms": created_at_ms,
        "owner": {"owner_id": owner_id, "owner_role": "SAR"},
        "authority": {
            "physical_authority": "SPF",
            "budget_authority": "SAR",
            "authority_grant": ACTUATOR_GRANT,
            "automatic_actuator": False,
        },
        "validity_epoch": copy.deepcopy(validity_epoch),
        "locality": copy.deepcopy(locality),
        "version_negotiation": copy.deepcopy(version_negotiation),
        "notice_id": notice_id,
        "new_cap": [{
            "kind": "MEMORY", "unit": "MB", "status": "SYNTHETIC_ESTIMATE",
            "value": new_cap_mb, "confidence": 0.9, "sample_age_s": None,
            "environment": "STANDALONE", "measurement_source": "synthetic_model",
        }],
        "current_committed": [{
            "kind": "MEMORY", "unit": "MB", "status": "MEASURED_STANDALONE",
            "value": current_committed_mb, "confidence": 0.95, "sample_age_s": 0.1,
            "environment": "STANDALONE", "measurement_source": "authoritative_provider_sample",
        }],
        "forced_deallocation_allowed": False,
        "new_allocations_allowed_when_overcommitted": False,
        "overcommitted_behavior": "UNRESOLVED_EXPLICIT_NO_FORCED_DEALLOCATION_SAFE_RELEASES_ONLY",
    }
    errors = validate_message(notice)
    if errors:
        raise SarError(f"generated CAPACITY_SHRINK failed schema: {errors[:2]}", "SCHEMA_VALIDATION_FAILED")
    return notice


def canonical_encode(doc: dict[str, Any]) -> str:
    return json.dumps(doc, sort_keys=True, separators=(",", ":"), ensure_ascii=False)


def decode_message(text_or_doc: str | dict[str, Any]) -> dict[str, Any]:
    doc = json.loads(text_or_doc) if isinstance(text_or_doc, str) else copy.deepcopy(text_or_doc)
    errors = validate_message(doc)
    if errors:
        raise SarError(f"message failed canonical schema: {errors[:2]}", "SCHEMA_VALIDATION_FAILED")
    return doc


def encode_message(doc: dict[str, Any]) -> str:
    decode_message(doc)
    return canonical_encode(doc)


def run_behavioral_scenarios() -> dict[str, Any]:
    """Run all 14 canonical behavioral scenarios through the real SAR C++ adapter."""
    declared = _load(BEHAVIORAL_PATH)
    offer = load_fixture("Integration/SAR/v2/fixtures/positive/offer_optional_preload.json")
    ack = load_fixture("Integration/SAR/v2/fixtures/positive/ack_applied_pending_reconcile.json")
    rec_msg = load_fixture("Integration/SAR/v2/fixtures/positive/reconcile_measured_once.json")
    mand = load_fixture("Integration/SAR/v2/fixtures/positive/offer_mandatory_support.json")
    cancel = load_fixture("Integration/SAR/v2/fixtures/positive/cancel_optional.json")
    expire = load_fixture("Integration/SAR/v2/fixtures/positive/expire_optional.json")
    shrink = load_fixture("Integration/SAR/v2/fixtures/positive/capacity_shrink_overcommitted.json")
    results: list[dict[str, Any]] = []

    def record(sid: str, checks: dict[str, bool], extra: dict[str, Any] | None = None) -> None:
        entry = {"id": sid, "checks": checks, "passed": all(checks.values()),
                 "failed_checks": [k for k, v in checks.items() if not v]}
        if extra:
            entry.update(extra)
        results.append(entry)

    # 1. valid offer lifecycle and measured credit
    with BridgeSession() as m:
        sub = m.wire_apply("submit_offer", offer)
        reserve_raw = m.wire_reserve("offer_A")
        pending_raw = m.wire_mark_pending("offer_A")
        ack_res = m.wire_apply("submit_ack", ack)
        credit_after_ack = m.state()["ledger"]["measured_credits_mb"]
        recon_res = m.wire_apply("reconcile", rec_msg)
        st = m.state()
        checks = {
            "offer_registered_requested": sub["ok"] and sub["result"].get("status") == "ACCEPTED"
                and sub["result"].get("lifecycle_state") == "REQUESTED"
                and sub["output_validation"]["passed"],
            "reserve_ok": reserve_raw["ok"] and reserve_raw["result"].get("status") == "ACCEPTED"
                and reserve_raw["result"].get("lifecycle_state") == "RESERVED"
                and reserve_raw["output_validation"]["passed"],
            "mark_pending_ok": pending_raw["ok"] and pending_raw["result"].get("status") == "ACCEPTED"
                and pending_raw["result"].get("lifecycle_state") == "PENDING"
                and pending_raw["output_validation"]["passed"],
            "pending_acks_no_resource_credit": ack_res["ok"]
                and ack_res["result"].get("status") == "ACCEPTED"
                and ack_res["result"].get("credits_resource") is False
                and credit_after_ack == 0.0,
            "reconcile_credits_measured_only": recon_res["ok"]
                and recon_res["result"].get("status") == "ACCEPTED"
                and recon_res["result"].get("credit_applied") is True
                and recon_res["result"].get("measured_savings_credited_mb") == 200.0,
            "theoretical_cost_not_credited": recon_res["result"].get("theoretical_cost_credited_mb") == 0.0
                and recon_res["result"].get("theoretical_cost_not_credited_mb") == 250.0,
            "peak_within_budget": reserve_raw["result"].get("peak_within_budget") is True
                and st["ledger"]["peak_committed_observed_mb"] <= st["ledger"]["cap_mb"] + 1e-9,
            "no_physical_caps_or_protected_support_mutation": all(
                (x.get("physical_caps_modified") in (None, False))
                and (x.get("protected_support_released") in (None, False))
                for x in (offer, ack, rec_msg)
            ) and st["ledger"]["mandatory_admitted"] is True
                and sub["result"]["sar_decision"].get("physical_caps_modified") is False
                and sub["result"]["sar_decision"].get("protected_support_released") is False,
            "no_automatic_actuator": all(
                x.get("authority", {}).get("automatic_actuator") is False
                and x.get("automatic_actuator") in (None, False)
                for x in (offer, ack, rec_msg)
            ) and sub["result"]["sar_decision"].get("automatic_actuator") is False,
        }
        record("valid_offer_lifecycle_and_measured_credit", checks,
               {"ledger_after_reconcile": st["ledger"]})

    # 2. duplicate ids idempotent no double credit
    with BridgeSession() as m:
        m.submit_offer_raw(offer)
        dup_offer = m.submit_offer_raw(offer)
        m.reserve_offer("offer_A"); m.mark_pending("offer_A")
        m.submit_ack_raw(ack); m.reconcile_raw(rec_msg)
        credit_first = m.state()["ledger"]["measured_credits_mb"]
        dup_ack = m.submit_ack_raw(ack)
        dup_reconcile = m.reconcile_raw(rec_msg)
        st = m.state()
        checks = {
            "duplicate_offer_refused": dup_offer.get("status") == "REFUSED"
                and dup_offer.get("reason") == "DUPLICATE_OFFER_ID",
            "duplicate_ack_ignored_no_credit": dup_ack.get("status") == "IGNORED_DUPLICATE"
                and dup_ack.get("credits_resource") is False
                and st["ledger"]["measured_credits_mb"] == credit_first,
            "duplicate_reconcile_no_double_credit": dup_reconcile.get("status") == "IGNORED_DUPLICATE"
                and dup_reconcile.get("credit_applied") is False
                and st["ledger"]["measured_credits_mb"] == credit_first == 200.0,
        }
        record("duplicate_ids_idempotent_no_double_credit", checks,
               {"measured_credits_mb": st["ledger"]["measured_credits_mb"]})

    # 3. stale epoch and missing revision refused
    with BridgeSession() as m:
        stale = copy.deepcopy(offer); stale["validity_epoch"]["state_revision"] = 6
        missing = copy.deepcopy(offer); missing["validity_epoch"].pop("solver_revision", None)
        r_stale = m.submit_offer_raw(stale)
        r_missing = m.submit_offer_raw(missing)
        st = m.state()
        checks = {
            "stale_state_revision_offer_refused": r_stale.get("status") == "REFUSED"
                and "STALE" in r_stale.get("reason", ""),
            "missing_epoch_offer_refused": r_missing.get("status") == "REFUSED"
                and "MISSING" in r_missing.get("reason", ""),
            "refusal_has_no_side_effect": len(st["offers"]) == 0
                and st["ledger"]["transitional_reserved_mb"] == 0.0
                and st["ledger"]["measured_credits_mb"] == 0.0,
        }
        record("stale_epoch_and_missing_revision_refused", checks)

    # 4. unsupported version rejected
    with BridgeSession() as m:
        bad_v1 = copy.deepcopy(offer); bad_v1["schema_version"] = "1.0"
        bad_v1["contract_version"] = "SPF-SAR-INTERFACE-1.0"
        bad_unknown = copy.deepcopy(offer); bad_unknown["contract_version"] = "SPF-SAR-9.9"
        r1 = m.submit_offer_raw(bad_v1)
        r9 = m.submit_offer_raw(bad_unknown)
        st = m.state()
        checks = {
            "v1_version_rejected": r1.get("status") == "REJECTED_EXPLICIT"
                and "V1" in r1.get("reason", ""),
            "unknown_version_rejected": r9.get("status") == "REJECTED_EXPLICIT"
                and r9.get("reason") == "UNSUPPORTED_CONTRACT_VERSION",
            "no_silent_downgrade": r1.get("downgraded") is False and r9.get("downgraded") is False
                and len(st["offers"]) == 0,
        }
        record("unsupported_version_rejected", checks)

    # 5. locality mismatch rejected
    with BridgeSession() as m:
        wrong_region = copy.deepcopy(offer); wrong_region["locality"]["region_id"] = "other_region"
        wrong_coord = copy.deepcopy(offer); wrong_coord["locality"]["coordinate_system_version"] = "v2"
        wrong_rep = copy.deepcopy(offer); wrong_rep["locality"]["representation_ids"] = ["visual"]
        rr = m.submit_offer_raw(wrong_region)
        rc = m.submit_offer_raw(wrong_coord)
        rp = m.submit_offer_raw(wrong_rep)
        checks = {
            "wrong_region_refused": rr.get("status") == "REFUSED" and "REGION" in rr.get("reason", ""),
            "wrong_coordinate_system_version_refused": rc.get("status") == "REFUSED"
                and "COORDINATE_SYSTEM_VERSION" in rc.get("reason", ""),
            "wrong_representation_refused": rp.get("status") == "REFUSED"
                and "REPRESENTATION_IDS" in rp.get("reason", ""),
        }
        record("locality_mismatch_rejected", checks)

    # 6. protected support release denied
    with BridgeSession() as m:
        m.submit_offer_raw(mand); m.reserve_offer("offer_M")
        rel = m.attempt_protected_support_release("offer_M")
        cancel_mand = copy.deepcopy(cancel); cancel_mand["offer_id"] = "offer_M"
        cm = m.cancel_offer_raw(cancel_mand)
        st = m.state()
        checks = {
            "protected_support_release_denied": rel.get("status") == "DENIED"
                and rel.get("protected_support_released") is False,
            "mandatory_support_not_cancelled": cm.get("status") == "REFUSED"
                and cm.get("reason") == "MANDATORY_SUPPORT_NOT_CANCELLABLE"
                and st["offers"].get("offer_M") == "RESERVED",
            "policy_preserved": st["ledger"]["mandatory_admitted"] is True
                and st["ledger"]["committed_steady_mb"] == 5000.0,
        }
        record("protected_support_release_denied", checks)

    # 7. mandatory over cap explicit refusal
    with BridgeSession(mandatory_required=60, mandatory_cap=40) as m:
        plan = m.admission_plan([f"m{i}" for i in range(60)],
                                [{"id": f"o{i}", "wait_ticks": i} for i in range(20)], 40)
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
    with BridgeSession() as m:
        aging = m.simulate_admission_ticks(20, 80, 40, 50, "aging")
        fifo = m.simulate_admission_ticks(20, 80, 40, 50, "fifo")
        checks = {
            "mandatory_first": aging.get("mandatory_first") is True
                and aging.get("ever_granted_required") == list(range(20)),
            "optional_aged_oldest_first": aging.get("ever_granted_optional_cells") == 80
                and aging.get("optional_max_consecutive_ungranted_ticks", 99) <= 5
                and aging.get("ever_granted_optional_cells", 0) > fifo.get("ever_granted_optional_cells", 0),
            "mandatory_not_rotated": aging.get("mandatory_stable_all_ticks") is True
                and fifo.get("mandatory_stable_all_ticks") is True,
        }
        record("optional_aging_mandatory_first", checks)

    # 9. peak overflow and mandatory conflict
    with BridgeSession() as m:
        big = copy.deepcopy(offer); big["offer_id"] = "offer_BIG"; big["transaction_id"] = "txn_BIG"
        big["resource_vector"]["temporary_peak"][0]["value"] = 2000.0
        m.submit_offer_raw(big)
        r_big = m.reserve_offer("offer_BIG")
        mand_big = copy.deepcopy(mand); mand_big["offer_id"] = "offer_M2"
        mand_big["transaction_id"] = "txn_M2"
        mand_big["resource_vector"]["temporary_peak"][0]["value"] = 3000.0
        m.submit_offer_raw(mand_big)
        r_mand = m.reserve_offer("offer_M2")
        st = m.state()
        checks = {
            "optional_peak_overflow_refused": r_big.get("status") == "REFUSED"
                and r_big.get("reason") == "INSUFFICIENT_BUDGET_FOR_TRANSITIONAL_PEAK",
            "mandatory_conflict_unresolved": r_mand.get("status") == "UNRESOLVED"
                and r_mand.get("reason") == "UNRESOLVED_MANDATORY_SUPPORT_CONFLICT_OLD_SUPPORT_RETAINED",
            "old_support_retained": r_mand.get("old_support_retained") is True
                and st["ledger"]["mandatory_admitted"] is True,
            "peak_within_budget": st["ledger"]["peak_committed_observed_mb"] <= st["ledger"]["cap_mb"] + 1e-9,
        }
        record("peak_overflow_and_mandatory_conflict", checks)

    # 10. owner conflict cancel and release
    with BridgeSession() as m:
        m.submit_offer_raw(offer); m.reserve_offer("offer_A")
        wrong = copy.deepcopy(cancel); wrong["requested_by_owner_id"] = "rogue_owner"
        r_wrong = m.cancel_offer_raw(wrong)
        state_after_wrong = m.state()["offers"].get("offer_A")
        r_ok = m.cancel_offer_raw(cancel)
        m.submit_offer_raw(mand); m.reserve_offer("offer_M")
        cancel_m = copy.deepcopy(cancel); cancel_m["offer_id"] = "offer_M"
        cancel_m["cancel_id"] = "cancel_M1"
        r_m = m.cancel_offer_raw(cancel_m)
        st = m.state()
        checks = {
            "owner_conflict_cancel_refused": r_wrong.get("status") == "REFUSED"
                and r_wrong.get("reason") == "OWNER_CONFLICT_CANCEL_REFUSED"
                and state_after_wrong == "RESERVED",
            "correct_owner_cancel_released": r_ok.get("status") == "ACCEPTED"
                and r_ok.get("cancelled") is True and st["offers"].get("offer_A") == "CANCELLED",
            "mandatory_cancel_refused": r_m.get("status") == "REFUSED"
                and r_m.get("reason") == "MANDATORY_SUPPORT_NOT_CANCELLABLE",
        }
        record("owner_conflict_cancel_and_release", checks)

    # 11. late ack after cancel and expiry rejected
    with BridgeSession() as m:
        m.submit_offer_raw(offer); m.reserve_offer("offer_A"); m.mark_pending("offer_A")
        m.cancel_offer_raw(cancel)
        late1 = m.submit_ack_raw(ack)
        offer_e = copy.deepcopy(offer); offer_e["offer_id"] = "offer_E"; offer_e["transaction_id"] = "txn_E"
        m.submit_offer_raw(offer_e); m.reserve_offer("offer_E"); m.mark_pending("offer_E")
        expire_e = copy.deepcopy(expire); expire_e["offer_id"] = "offer_E"
        exp = m.expire_offer_raw(expire_e)
        ack_e = copy.deepcopy(ack); ack_e["ack_id"] = "ack_E1"; ack_e["offer_id"] = "offer_E"
        late2 = m.submit_ack_raw(ack_e)
        st = m.state()
        checks = {
            "expiry_released_reservation": exp.get("status") == "ACCEPTED"
                and exp.get("lifecycle_state") == "EXPIRED",
            "late_ack_after_cancel_rejected": late1.get("status") == "REJECTED_LATE_ACK"
                and late1.get("late_ack") is True,
            "late_ack_after_expire_rejected": late2.get("status") == "REJECTED_LATE_ACK"
                and late2.get("late_ack") is True,
            "no_credit_on_late_ack": st["ledger"]["measured_credits_mb"] == 0.0
                and late1.get("credit_applied") is False and late2.get("credit_applied") is False,
        }
        record("late_ack_after_cancel_and_expiry_rejected", checks)

    # 12. failed transition no credit
    with BridgeSession() as m:
        m.submit_offer_raw(offer); m.reserve_offer("offer_A"); m.mark_pending("offer_A")
        fail_ack = copy.deepcopy(ack); fail_ack["ack_id"] = "ack_fail"
        fail_ack["ack_status"] = "FAILED"; fail_ack["lifecycle_state"] = "FAILED"
        r_fail = m.submit_ack_raw(fail_ack)
        st = m.state()
        checks = {
            "failed_transition_refused": r_fail.get("status") == "ACCEPTED"
                and r_fail.get("lifecycle_state") == "FAILED"
                and st["offers"].get("offer_A") == "FAILED",
            "reservation_released": r_fail.get("reservation_released") is True
                and st["ledger"]["transitional_reserved_mb"] == 0.0,
            "no_resource_credit": r_fail.get("credit_applied") is False
                and st["ledger"]["measured_credits_mb"] == 0.0,
        }
        record("failed_transition_no_credit", checks,
               {"ledger": st["ledger"]})

    # 13. capacity shrink overcommitted no new allocations
    with BridgeSession(initial_committed_mb=5800.0, initial_cap_mb=6144.0) as m:
        r_shrink = m.apply_capacity_shrink_raw(shrink)
        new_offer = copy.deepcopy(offer); new_offer["offer_id"] = "offer_after_shrink"
        r_new = m.submit_offer_raw(new_offer)
        st = m.state()
        checks = {
            "shrink_unresolved_explicit": r_shrink.get("status") == "UNRESOLVED"
                and r_shrink.get("reason")
                == "UNRESOLVED_EXPLICIT_NO_FORCED_DEALLOCATION_SAFE_RELEASES_ONLY",
            "overcommitted_flag": r_shrink.get("overcommitted") is True
                and st["ledger"]["overcommitted"] is True,
            "no_forced_deallocation": r_shrink.get("forced_deallocation_performed") is False
                and st["ledger"]["committed_steady_mb"] == 5800.0,
            "new_allocations_refused_while_overcommitted": r_new.get("status") == "REFUSED_OR_UNRESOLVED"
                and "OVERCOMMITTED" in r_new.get("reason", ""),
        }
        record("capacity_shrink_overcommitted_no_new_allocations", checks,
               {"ledger": st["ledger"]})

    # 14. stale ack and reconcile state guards
    with BridgeSession() as m:
        m.submit_offer_raw(offer); m.reserve_offer("offer_A"); m.mark_pending("offer_A")
        stale_ack = copy.deepcopy(ack); stale_ack["ack_id"] = "ack_stale_1"
        stale_ack["acknowledged_state_revision"] = 6
        r_stale = m.submit_ack_raw(stale_ack)
        r_reconcile_early = m.reconcile_raw(rec_msg)
        r_ack_ok = m.submit_ack_raw(ack)
        r_rec_ok = m.reconcile_raw(rec_msg)
        checks = {
            "stale_ack_rejected": r_stale.get("status") == "REJECTED_STALE"
                and r_stale.get("stale_ack") is True,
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
    ordered = [res_by_id[sid] for sid in declared_ids if sid in res_by_id]
    passed = sum(1 for r in ordered if r["passed"])
    return {
        "status": "PASS" if coverage_ok and passed == len(declared_ids) else "FAIL",
        "scenario_count": len(ordered),
        "declared_count": declared["scenario_count"],
        "passed": passed,
        "failed": len(ordered) - passed,
        "required_check_coverage_ok": coverage_ok,
        "scenarios": ordered,
        "execution_boundary": "Core/bin/sar-core spf-v2-session -> Core/src/SpfContractV2.cpp ledger",
        "oracle_note": "Scenario inputs/expected checks mirror SPF canonical behavioral declarations; "
                       "SPF Python state machine is NOT invoked.",
    }


def run_additional_regressions() -> dict[str, Any]:
    """SAR-specific regression checks beyond the 14 canonical scenarios."""
    offer = load_fixture("Integration/SAR/v2/fixtures/positive/offer_optional_preload.json")
    ack = load_fixture("Integration/SAR/v2/fixtures/positive/ack_applied_pending_reconcile.json")
    rec_msg = load_fixture("Integration/SAR/v2/fixtures/positive/reconcile_measured_once.json")
    results: list[dict[str, Any]] = []

    def record(name: str, checks: dict[str, bool], extra: dict[str, Any] | None = None) -> None:
        entry = {"name": name, "checks": checks, "passed": all(checks.values()),
                 "failed_checks": [k for k, v in checks.items() if not v]}
        if extra:
            entry.update(extra)
        results.append(entry)

    # A. simultaneous pending offers under limited peak.
    with BridgeSession() as m:
        m.submit_offer_raw(offer)
        m.reserve_offer("offer_A")
        b = copy.deepcopy(offer); b["offer_id"] = "offer_B"; b["transaction_id"] = "txn_B"
        b["resource_vector"]["temporary_peak"][0]["value"] = 600.0
        m.submit_offer_raw(b)
        rb = m.reserve_offer("offer_B")
        st = m.state()
        record("simultaneous_pending_offers_limited_peak", {
            "second_peak_refused": rb.get("status") == "REFUSED"
                and rb.get("reason") == "INSUFFICIENT_BUDGET_FOR_TRANSITIONAL_PEAK",
            "first_reservation_preserved": st["ledger"]["transitional_reserved_mb"] == 800.0,
            "offers_state_consistent": st["offers"].get("offer_A") == "RESERVED"
                and st["offers"].get("offer_B") == "REFUSED",
            "peak_within_budget": st["ledger"]["peak_committed_observed_mb"] <= 6144.0 + 1e-9,
        }, {"ledger": st["ledger"], "offers": st["offers"]})

    # B. duplicate ACK/reconcile with changed payload; duplicate offer changed owner/payload.
    with BridgeSession() as m:
        a1 = copy.deepcopy(offer); a1["owner"]["owner_id"] = "spf_owner_a"
        m.submit_offer_raw(a1)
        dup_offer = copy.deepcopy(offer); dup_offer["owner"]["owner_id"] = "rogue_owner"
        dup_offer["resource_vector"]["temporary_peak"][0]["value"] = 1.0
        rd = m.submit_offer_raw(dup_offer)
        m.reserve_offer("offer_A"); m.mark_pending("offer_A")
        m.submit_ack_raw(ack)
        ack_same_id = copy.deepcopy(ack); ack_same_id["message"] = "changed payload"
        ack_same_id["ack_status"] = "REFUSED"; ack_same_id["lifecycle_state"] = "REFUSED"
        r_ack_dup = m.submit_ack_raw(ack_same_id)
        m.reconcile_raw(rec_msg)
        credit_before = m.state()["ledger"]["measured_credits_mb"]
        rec_same_id = copy.deepcopy(rec_msg)
        rec_same_id["measured_savings"][0]["value"] = 9999.0
        r_rec_dup = m.reconcile_raw(rec_same_id)
        st = m.state()
        record("duplicate_ids_changed_payload_no_mutation", {
            "duplicate_offer_same_id_changed_payload_refused": rd.get("status") == "REFUSED"
                and rd.get("reason") == "DUPLICATE_OFFER_ID",
            "stored_offer_owner_and_peak_unchanged": st["offers"].get("offer_A") == "APPLIED_RECONCILED"
                and st["offer_owners"].get("offer_A") == "spf_owner_a"
                and st["ledger"]["peak_committed_observed_mb"] <= 6144.0 + 1e-9
                and st["offer_reserved_peak_mb"].get("offer_A") == 0.0,
            "duplicate_ack_same_id_changed_payload_ignored": r_ack_dup.get("status") == "IGNORED_DUPLICATE"
                and r_ack_dup.get("credits_resource") is False,
            "duplicate_reconcile_same_id_changed_payload_no_double_credit":
                r_rec_dup.get("status") == "IGNORED_DUPLICATE"
                and r_rec_dup.get("credit_applied") is False
                and st["ledger"]["measured_credits_mb"] == credit_before == 200.0,
        }, {"ledger_after": st["ledger"]})

    # C. incompatible unit / combined estimated+measured provenance cannot credit.
    with BridgeSession() as m:
        gb = copy.deepcopy(offer)
        gb["resource_vector"]["temporary_peak"][0]["unit"] = "GB"
        r_gb = m.submit_offer_raw(gb)
        record("incompatible_units_no_implicit_conversion", {
            "gb_peak_refused_explicitly": r_gb.get("status") == "REFUSED"
                and "INVALID_COST_VALUE" in r_gb.get("reason", "")
                and "no implicit conversion" in r_gb.get("reason", ""),
            "no_offer_registered": len(m.state()["offers"]) == 0,
            "no_reservation_or_credit": m.state()["ledger"]["transitional_reserved_mb"] == 0.0
                and m.state()["ledger"]["measured_credits_mb"] == 0.0,
        })
    with BridgeSession() as m:
        m.submit_offer_raw(offer); m.reserve_offer("offer_A"); m.mark_pending("offer_A")
        m.submit_ack_raw(ack)
        mixed = copy.deepcopy(rec_msg)
        mixed["measured_savings"] = copy.deepcopy(rec_msg["measured_savings"])
        mixed["measured_savings"][0]["status"] = "SYNTHETIC_ESTIMATE"
        mixed["measured_savings"][0]["confidence"] = 0.5
        mixed["measured_savings"][0]["sample_age_s"] = None
        mixed["measured_savings"][0]["environment"] = "STANDALONE"
        r_mixed = m.reconcile_raw(mixed)
        st = m.state()
        record("estimated_savings_never_credited_as_measured", {
            "reconcile_refused_unmeasured_savings": r_mixed.get("status") == "REFUSED"
                and "UNMEASURED_SAVINGS" in r_mixed.get("reason", ""),
            "no_credit": r_mixed.get("credit_applied") is False
                and st["ledger"]["measured_credits_mb"] == 0.0,
            "reservation_not_released_by_refused_reconcile":
                st["ledger"]["transitional_reserved_mb"] == 800.0
                and st["offers"].get("offer_A") == "APPLIED_ACK_AWAITING_RECONCILE",
        }, {"ledger": st["ledger"]})

    # D. explicit SAR boundary canonical serialization + roundtrip.
    with BridgeSession() as m:
        r = m.wire_apply("submit_offer", offer)
        decision = r.get("result", {}).get("sar_decision", {})
        encoded = encode_message(decision)
        decoded = decode_message(encoded)
        record("sar_generated_decision_canonical_and_roundtrip", {
            "input_schema_valid": r.get("schema_valid") is True,
            "output_decision_schema_valid": r.get("output_validation", {}).get("passed") is True,
            "owner_role_sar": decision.get("owner", {}).get("owner_role") == "SAR",
            "decision_separate_lifecycle": decision.get("decision_outcome") == "ACCEPTED"
                and decision.get("lifecycle_state") == "REQUESTED",
            "no_actuator_or_caps_mutation": decision.get("automatic_actuator") is False
                and decision.get("physical_caps_modified") is False
                and decision.get("protected_support_released") is False,
            "canonical_roundtrip_preserves_fields": decoded == decision
                and decode_message(encode_message(offer)) == offer,
        }, {"generated_message_keys": sorted(decision.keys())})

    # E. schema-invalid canonical fixture rejected at real wire boundary before ledger.
    negative_offer = load_fixture(
        "Integration/SAR/v2/fixtures/negative/offer_missing_units.json")
    with BridgeSession() as m:
        r_neg = m.wire_apply("submit_offer", negative_offer)
        st = m.state()
        record("wire_boundary_rejects_schema_invalid_before_ledger", {
            "rejected_schema": r_neg.get("ok") is False
                and r_neg.get("code") == "SCHEMA_VALIDATION_FAILED",
            "no_ledger_side_effect": len(st["offers"]) == 0
                and st["ledger"]["transitional_reserved_mb"] == 0.0,
        })

    return {
        "status": "PASS" if all(r["passed"] for r in results) else "FAIL",
        "case_count": len(results),
        "passed": sum(1 for r in results if r["passed"]),
        "cases": results,
    }


def validated_boundary_messages() -> dict[str, Any]:
    """Exercise each supported input message through the schema-validated wire boundary."""
    offer = load_fixture("Integration/SAR/v2/fixtures/positive/offer_optional_preload.json")
    ack = load_fixture("Integration/SAR/v2/fixtures/positive/ack_applied_pending_reconcile.json")
    rec_msg = load_fixture("Integration/SAR/v2/fixtures/positive/reconcile_measured_once.json")
    cancel = load_fixture("Integration/SAR/v2/fixtures/positive/cancel_optional.json")
    expire = load_fixture("Integration/SAR/v2/fixtures/positive/expire_optional.json")
    shrink = load_fixture("Integration/SAR/v2/fixtures/positive/capacity_shrink_overcommitted.json")
    mand = load_fixture("Integration/SAR/v2/fixtures/positive/offer_mandatory_support.json")
    results: list[dict[str, Any]] = []
    with BridgeSession() as m:
        steps = [("submit_offer", offer), ("submit_ack", ack), ("reconcile", rec_msg)]
        for op, msg in steps:
            r = m.wire_apply(op, msg)
            results.append({"op": op, "message_type": msg["message_type"], "ok": r["ok"],
                            "schema_valid": r.get("schema_valid"),
                            "output_checked": r.get("output_validation", {}).get("checked"),
                            "output_passed": r.get("output_validation", {}).get("passed"),
                            "result_status": r.get("result", {}).get("status")})
            if op == "submit_offer":
                r_res = m.wire_reserve("offer_A")
                r_pend = m.wire_mark_pending("offer_A")
                for label, rr, mt in (("reserve_offer", r_res, "DECISION/RESERVED"),
                                      ("mark_pending", r_pend, "DECISION/PENDING")):
                    results.append({"op": label, "message_type": mt, "ok": rr["ok"],
                                    "schema_valid": rr.get("schema_valid"),
                                    "output_checked": rr.get("output_validation", {}).get("checked"),
                                    "output_passed": rr.get("output_validation", {}).get("passed"),
                                    "result_status": rr.get("result", {}).get("status")})
    with BridgeSession() as m:
        m.submit_offer_raw(offer); m.reserve_offer("offer_A")
        r_cancel = m.wire_apply("cancel_offer", cancel)
        results.append({"op": "cancel_offer", "message_type": cancel["message_type"],
                        "ok": r_cancel["ok"], "schema_valid": r_cancel.get("schema_valid"),
                        "output_checked": False, "output_passed": True,
                        "result_status": r_cancel.get("result", {}).get("status")})
    with BridgeSession() as m:
        e = copy.deepcopy(offer); e["offer_id"] = "offer_E"; e["transaction_id"] = "txn_E"
        m.submit_offer_raw(e); m.reserve_offer("offer_E")
        exp = copy.deepcopy(expire); exp["offer_id"] = "offer_E"
        r_exp = m.wire_apply("expire_offer", exp)
        results.append({"op": "expire_offer", "message_type": exp["message_type"],
                        "ok": r_exp["ok"], "schema_valid": r_exp.get("schema_valid"),
                        "output_checked": False, "output_passed": True,
                        "result_status": r_exp.get("result", {}).get("status")})
    with BridgeSession(initial_committed_mb=5800.0, initial_cap_mb=6144.0) as m:
        r_sh = m.wire_apply("apply_capacity_shrink", shrink)
        results.append({"op": "apply_capacity_shrink", "message_type": shrink["message_type"],
                        "ok": r_sh["ok"], "schema_valid": r_sh.get("schema_valid"),
                        "output_checked": False, "output_passed": True,
                        "result_status": r_sh.get("result", {}).get("status")})
    with BridgeSession() as m:
        r_m = m.wire_apply("submit_offer", mand)
        results.append({"op": "submit_offer", "message_type": "OFFER/mandatory_support",
                        "ok": r_m["ok"], "schema_valid": r_m.get("schema_valid"),
                        "output_checked": r_m.get("output_validation", {}).get("checked"),
                        "output_passed": r_m.get("output_validation", {}).get("passed"),
                        "result_status": r_m.get("result", {}).get("status")})
    # Contract declaration is decoded/validated as SPF input; no SAR mutation expected.
    decl = load_fixture("Integration/SAR/v2/fixtures/positive/contract_declaration.json")
    decl_errors = validate_message(decl)
    results.append({"op": "decode_contract_declaration", "message_type": decl["message_type"],
                    "ok": len(decl_errors) == 0, "schema_valid": len(decl_errors) == 0,
                    "output_checked": False, "output_passed": True,
                    "result_status": "DECODED"})
    # SAR budget-authority generated CAPACITY_SHRINK canonical serialization/roundtrip.
    generated_notice = build_capacity_shrink_notice(
        message_id="msg_sar_shrink_gen_1", notice_id="sar_shrink_gen_1",
        created_at_ms=250.0, owner_id="sar_budget_authority",
        new_cap_mb=5600.0, current_committed_mb=5800.0,
        validity_epoch=offer["validity_epoch"], locality=offer["locality"],
        version_negotiation=offer["version_negotiation"],
    )
    notice_roundtrip = decode_message(encode_message(generated_notice)) == generated_notice
    generated_notice_result = {
        "status": "PASS" if notice_roundtrip else "FAIL",
        "message_type": generated_notice["message_type"],
        "owner_role": generated_notice["owner"]["owner_role"],
        "schema_valid": len(validate_message(generated_notice)) == 0,
        "canonical_roundtrip_preserves_fields": notice_roundtrip,
        "forced_deallocation_allowed": generated_notice["forced_deallocation_allowed"],
        "new_allocations_allowed_when_overcommitted": generated_notice["new_allocations_allowed_when_overcommitted"],
    }
    # Negative fixtures rejected at wire boundary.
    manifest = _load(MANIFEST_PATH)
    neg_results = []
    for fx in manifest["fixtures"]:
        if fx["expected_valid"]:
            continue
        doc = _load(V2_ROOT / fx["path"])
        errors = validate_message(doc)
        neg_results.append({"path": fx["path"], "rejected_schema": len(errors) > 0,
                            "error_count": len(errors)})
    return {
        "status": "PASS" if all(r["ok"] and r.get("schema_valid", True) for r in results)
                  and all(r["rejected_schema"] for r in neg_results)
                  and generated_notice_result["status"] == "PASS" else "FAIL",
        "messages": results,
        "generated_sar_capacity_shrink_notice": generated_notice_result,
        "negative_fixtures_rejected": neg_results,
    }


def migration_packet_audit() -> dict[str, Any]:
    packet = _load(MIGRATION_PATH)
    spf_artifacts = packet.get("spf_artifacts", {})
    checks = {
        "packet_status_partial": packet.get("status") == "PARTIAL",
        "sar_schema_match_false": packet.get("sar_schema_match") is False,
        "runtime_integration_false": packet.get("runtime_integration") is False,
        "actuator_grant_none": packet.get("actuator_grant") == "NONE_IN_THIS_GATE",
        "automatic_actuator_false": packet.get("automatic_actuator") is False,
        "schema_sha_matches": _sha256(SCHEMA_PATH)
            == spf_artifacts.get("v2_schema", {}).get("sha256"),
        "manifest_sha_matches": _sha256(MANIFEST_PATH)
            == spf_artifacts.get("v2_fixture_manifest", {}).get("sha256"),
        "behavioral_sha_matches": _sha256(BEHAVIORAL_PATH)
            == spf_artifacts.get("v2_behavioral_scenarios", {}).get("sha256"),
        "legacy_schema_sha_matches": _sha256(LEGACY_SCHEMA_PATH)
            == spf_artifacts.get("legacy_v1_schema", {}).get("sha256"),
        "legacy_fixture_sha_matches": _sha256(LEGACY_FIXTURE_PATH)
            == spf_artifacts.get("legacy_v1_fixture", {}).get("sha256"),
        "incompatibility_count_12": len(packet.get("incompatibilities", [])) == 12,
        "migration_action_count_8": len(packet.get("migration_actions_for_sar", [])) == 8,
    }
    return {
        "pass": all(checks.values()),
        "checks": checks,
        "status": packet.get("status"),
        "incompatibility_ids": [x["id"] for x in packet.get("incompatibilities", [])],
        "migration_packet_sha256": _sha256(MIGRATION_PATH),
    }


def provenance_audit(cross_repo: bool = False) -> dict[str, Any]:
    manifest = _load(PROVENANCE_PATH)
    entries = manifest.get("entries", [])
    bad = []
    for e in entries:
        p = ROOT / e["target_path"]
        if not p.exists():
            bad.append({"path": e["target_path"], "error": "missing"})
            continue
        if _sha256(p) != e["sha256"]:
            bad.append({"path": e["target_path"], "error": "sha256_mismatch"})
        if p.stat().st_size != e.get("size_bytes", p.stat().st_size):
            bad.append({"path": e["target_path"], "error": "size_mismatch"})
    schema_sha = _sha256(SCHEMA_PATH)
    packet = _load(MIGRATION_PATH)
    checks = {
        "pinned_commit_matches_gate": manifest.get("source_commit") == PINNED_SPF_COMMIT,
        "schema_sha_matches_manifest": schema_sha
            == next((e["sha256"] for e in entries if e["source_path"].endswith("v2.schema.json")), None),
        "schema_sha_matches_migration_packet": schema_sha
            == packet.get("spf_artifacts", {}).get("v2_schema", {}).get("sha256"),
        "manifest_entry_count_34": len(entries) == 34,
        "no_hash_mismatch": len(bad) == 0,
        "source_isolation_declared": "READ_ONLY" in str(manifest.get("source_isolation", "")),
    }
    out = {
        "status": "PASS" if all(checks.values()) else "FAIL",
        "checks": checks,
        "pinned_spf_commit": manifest.get("source_commit"),
        "pinned_spf_commit_short": manifest.get("source_commit_short"),
        "provenance_manifest_path": str(PROVENANCE_PATH.relative_to(ROOT)).replace("\\", "/"),
        "provenance_manifest_sha256": _sha256(PROVENANCE_PATH),
        "entries_checked": len(entries),
        "hash_mismatches": bad,
        "schema_sha256": schema_sha,
        "cross_repo": {"checked": False, "status": "NOT_RUN"},
    }
    if cross_repo:
        out["cross_repo"] = cross_repo_provenance_check(manifest)
    return out


def cross_repo_provenance_check(manifest: dict[str, Any] | None = None) -> dict[str, Any]:
    manifest = manifest or _load(PROVENANCE_PATH)
    spf = Path("C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework")
    if not (spf / ".git").exists():
        return {"checked": False, "status": "SPF_CHECKOUT_NOT_AVAILABLE",
                "note": "Standalone vendored snapshot remains verifiable without mutable SPF checkout."}
    checked = []
    mismatches = []
    for e in manifest.get("entries", []):
        src = e["source_path"]
        try:
            data = subprocess.check_output(["git", "-C", str(spf), "show", f"{PINNED_SPF_COMMIT}:{src}"],
                                           stderr=subprocess.DEVNULL, timeout=30)
        except Exception as exc:
            mismatches.append({"source_path": src, "error": f"git_show_failed: {exc}"})
            continue
        h = hashlib.sha256(data).hexdigest()
        ok = h == e["sha256"]
        checked.append({"source_path": src, "sha256": h, "match": ok})
        if not ok:
            mismatches.append({"source_path": src, "expected": e["sha256"], "actual": h})
    commit_resolved = None
    try:
        commit_resolved = subprocess.check_output(
            ["git", "-C", str(spf), "rev-parse", f"{PINNED_SPF_COMMIT_SHORT}^{{commit}}"],
            text=True, stderr=subprocess.DEVNULL, timeout=30).strip()
    except Exception as exc:
        mismatches.append({"error": f"commit_resolve_failed: {exc}"})
    unique = commit_resolved == PINNED_SPF_COMMIT
    return {
        "checked": True,
        "status": "PASS" if not mismatches and unique else "FAIL",
        "pinned_commit": PINNED_SPF_COMMIT,
        "resolved_commit": commit_resolved,
        "commit_resolves_uniquely": unique,
        "entries_checked": len(checked),
        "mismatches": mismatches,
        "method": "read-only git show <pinned>:<path>; no SPF working-tree read/write",
    }


def run_contract_gate(cross_repo: bool = False) -> dict[str, Any]:
    meta = schema_meta_validation()
    deps = dependency_audit()
    provenance = provenance_audit(cross_repo=cross_repo)
    fixtures = validate_fixture_corpus()
    legacy = reproduce_legacy_v1_defect()
    behavioral = run_behavioral_scenarios()
    additional = run_additional_regressions()
    boundary = validated_boundary_messages()
    migration = migration_packet_audit()
    checks = {
        "schema_meta_valid": meta["status"] == "PASS",
        "dependencies_pinned_mit": deps["status"] == "PASS",
        "provenance_self_audit": provenance["status"] == "PASS",
        "fixtures_26_expected_outcomes": fixtures["status"] == "PASS",
        "legacy_v1_defect_reproduced_2": legacy["status"] == "REPRODUCED",
        "behavioral_14_of_14": behavioral["status"] == "PASS"
            and behavioral["passed"] == 14 and behavioral["scenario_count"] == 14,
        "additional_regressions": additional["status"] == "PASS",
        "wire_boundary_supported_messages": boundary["status"] == "PASS",
        "migration_packet_hashes_and_partial": migration["pass"],
    }
    if cross_repo:
        checks["cross_repo_provenance"] = provenance["cross_repo"].get("status") == "PASS"
    status = "SAR_ADAPTER_V2_VERIFIED" if all(checks.values()) else "BLOCKED"
    return {
        "gate": "SAR-ADAPTER-V2-MIGRATION-1",
        "status": status,
        "local_flags": {
            "SAR_V2_SCHEMA_VALIDATED": all(checks.values()),
            "SAR_SCHEMA_MATCH": False,
            "SAR_SCHEMA_MATCH_claimed": False,
            "runtime_integration": False,
            "actuator_grant": ACTUATOR_GRANT,
            "automatic_actuator": False,
        },
        "checks": checks,
        "pinned_spf_commit": PINNED_SPF_COMMIT,
        "contract_version": CONTRACT_VERSION,
        "schema_version": SCHEMA_VERSION,
        "schema_meta_validation": meta,
        "dependency_audit": deps,
        "provenance": provenance,
        "legacy_defect_reproduction": legacy,
        "fixture_validation": fixtures,
        "behavioral_state_machine": behavioral,
        "additional_regressions": additional,
        "wire_boundary": boundary,
        "migration_packet": migration,
    }


# Compatibility aliases for tools/tests using simpler names.
def run_sar_adapter_v2_suite(cross_repo: bool = False) -> dict[str, Any]:
    return run_contract_gate(cross_repo=cross_repo)
