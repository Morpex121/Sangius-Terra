"""After-remediation regression checks for D-01..D-14 and deterministic sequences.

These tests exercise the public SPF-SAR-2.1 boundary/engine and strict parser;
they do not import or call SPF reference code. Each check records ledger state
before/after and positive counterparts where applicable.
"""
from __future__ import annotations

import copy
import json
import random
import subprocess
from pathlib import Path
from typing import Any

from . import spf_contract_v21 as v21
from .paths import ROOT, SAR_CORE_EXE

OFFER_REL = "positive/offer_optional_preload.json"
MANDATORY_REL = "positive/offer_mandatory_support.json"
ACK_REL = "positive/ack_applied_pending_reconcile.json"
REC_REL = "positive/reconcile_measured_once.json"
CANCEL_REL = "positive/cancel_optional.json"
EXPIRE_REL = "positive/expire_optional.json"
SHRINK_REL = "positive/capacity_shrink_overcommitted.json"
UE_REC_REL = "positive/reconcile_measured_ue_provider.json"
DECL_REL = "positive/contract_declaration.json"


def fixture(rel: str) -> dict[str, Any]:
    return json.loads((v21.FIXTURES_ROOT / rel).read_text(encoding="utf-8"))


def fixture_raw(rel: str) -> bytes:
    return (v21.FIXTURES_ROOT / rel).read_bytes()


def default_context(offer: dict[str, Any] | None = None, **overrides: Any) -> dict[str, Any]:
    offer = offer or fixture(OFFER_REL)
    ctx = {
        "expected_epoch": copy.deepcopy(offer["validity_epoch"]),
        "expected_locality": copy.deepcopy(offer["locality"]),
        "expected_domain_locality": copy.deepcopy(offer["locality"]),
        "mandatory_required_count": 20,
        "mandatory_required_ids": None,
        "mandatory_cap": 40,
        "initial_committed_mb": 5000,
        "initial_cap_mb": 6144,
        "supported_accounting_kinds": ["MEMORY"],
        "supported_accounting_units": ["MB"],
    }
    ctx.update(overrides)
    return ctx


def patched(rel: str, patch: list[dict[str, Any]]) -> dict[str, Any]:
    base = fixture(rel)
    return v21.validate_python_object(v21._patch_apply(base, patch))


def sender(role: str = "SPF", owner_id: str | None = None) -> dict[str, Any]:
    defaults = {
        "SPF_OWNER": ("spf_owner", "SPF"),
        "SPF_AUTHORITY": ("spf_authority", "SPF"),
        "SPF_APPLIER": ("spf_applier", "SPF"),
        "SPF_CONTRACT": ("spf_contract_authority", "SPF"),
        "UE_CHAOS": ("ue_chaos_authority", "UE_CHAOS"),
        "SAR": ("sar_budget_authority", "SAR"),
    }
    oid, orole = defaults[role]
    return {"owner_id": owner_id or oid, "owner_role": orole, "trusted": True}


def rejected_no_mutation(session: v21.V21Session, operation: str, raw: Any,
                         snd: dict[str, Any]) -> tuple[dict[str, Any], bool]:
    before = session.ledger_state()
    res = session.apply_wire(operation, raw, snd)
    after = session.ledger_state()
    return res, (before == after)


def run_remediation_checks() -> dict[str, Any]:
    results: list[dict[str, Any]] = []

    def record(finding: str, clauses: list[str], checks: dict[str, bool], *,
               before: Any = None, after: Any = None, residual: str = "",
               positive: Any = None, original_repro: str = "") -> None:
        results.append({
            "finding": finding, "clauses": clauses, "checks": checks,
            "passed": all(checks.values()),
            "failed_checks": [k for k, v in checks.items() if not v],
            "before_ledger": copy.deepcopy(before),
            "after_ledger": copy.deepcopy(after),
            "positive_counterpart": positive,
            "original_repro": original_repro,
            "residual": residual or "none",
            "after_status": "PASS" if all(checks.values()) else "FAIL",
        })

    # D-01: single unbypassable boundary; direct C++ session disabled; no raw Python mutation methods.
    offer = fixture(OFFER_REL)
    bad_offer = copy.deepcopy(offer)
    for k in ("deadline_ms", "physical_predicates", "transition_preconditions",
              "allowed_option_id", "message_id", "transaction_id"):
        bad_offer.pop(k, None)
    bad_offer["unexpected_extra_field"] = "x"
    bad_offer["authority"]["physical_authority"] = "SAR"
    bad_offer["offer_id"] = "offer_cli_bypass"
    bad_offer_raw = json.dumps(bad_offer, separators=(",", ":")).encode("utf-8")
    m = v21.V21Session(default_context())
    before = m.ledger_state()
    r_bad = m.apply_wire("submit_offer", bad_offer_raw, sender("SPF_OWNER"))
    after = m.ledger_state()
    p = subprocess.run([str(SAR_CORE_EXE), "spf-v2-session"], input=bad_offer_raw + b"\n",
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=20)
    cli_out = p.stdout.decode("utf-8", "replace").strip()
    raw_methods_absent = all(not hasattr(m, name) for name in (
        "submit_offer_raw", "submit_ack_raw", "reconcile_raw", "cancel_offer_raw",
        "expire_offer_raw", "apply_capacity_shrink_raw", "raw"))
    r_good = m.apply_wire("submit_offer", fixture_raw(OFFER_REL), sender("SPF_OWNER"))
    record("D-01", ["A-01", "A-02", "A-03"], {
        "schema_invalid_offer_refused_before_ledger": r_bad["status"] == "REFUSED"
            and "SCHEMA_VALIDATION_FAILED" in r_bad["reason"] and before == after
            and r_bad["side_effects"] is False,
        "direct_cpp_raw_session_disabled": p.returncode == 2
            and "LEGACY_V2_SESSION_DISABLED" in cli_out and "ACCEPTED" not in cli_out,
        "no_unvalidated_raw_python_methods": raw_methods_absent,
        "positive_valid_offer_accepted_with_valid_wire_output": r_good["status"] == "ACCEPTED"
            and r_good["side_effects"] is True and r_good["wire_output"] is not None
            and not v21.validate_wire_output(r_good["wire_output"]),
    }, before=before, after=after, positive={"status": r_good["status"],
                                             "lifecycle_state": r_good["lifecycle_state"]},
        original_repro="audit adversarial_probe.py: cli_schema_invalid_offer")

    # D-02: operation -> message_type exact route; rogue cancel cannot be routed as expire.
    m = v21.V21Session(default_context())
    m.apply_wire("submit_offer", fixture(OFFER_REL), sender("SPF_OWNER"))
    m.apply_local("reserve_offer", {"offer_id": "offer_A"}, sender("SPF_AUTHORITY"))
    rogue_cancel = copy.deepcopy(fixture(CANCEL_REL))
    rogue_cancel["requested_by_owner_id"] = "rogue_owner"
    before = m.ledger_state()
    r_mismatch = m.apply_wire("expire_offer", rogue_cancel, sender("SPF_AUTHORITY"))
    after = m.ledger_state()
    r_cancel_rogue = m.apply_wire("cancel_offer", rogue_cancel, sender("SPF_OWNER"))
    after2 = m.ledger_state()
    r_ok = m.apply_wire("cancel_offer", fixture(CANCEL_REL), sender("SPF_OWNER"))
    record("D-02", ["A-02", "B-01", "B-05", "E-01"], {
        "cancel_as_expire_rejected_op_message_type": r_mismatch["reason"] == "OP_MESSAGE_TYPE_MISMATCH"
            and r_mismatch["status"] == "REFUSED" and before == after,
        "rogue_owner_cancel_refused_no_mutation": r_cancel_rogue["status"] == "REFUSED"
            and after == after2,
        "valid_owner_cancel_positive": r_ok["status"] == "ACCEPTED"
            and r_ok["lifecycle_state"] == "CANCELLED",
    }, before=before, after=after2, positive={"cancel_status": r_ok["status"]},
        original_repro="audit adversarial_probe.py: op_message_type_mismatch")

    # D-03: full epoch/locality on CANCEL/EXPIRE/CAPACITY_SHRINK; refresh/reissue recovery.
    m = v21.V21Session(default_context())
    m.apply_wire("submit_offer", fixture(OFFER_REL), sender("SPF_OWNER"))
    m.apply_local("reserve_offer", {"offer_id": "offer_A"}, sender("SPF_AUTHORITY"))
    stale_cancel = copy.deepcopy(fixture(CANCEL_REL))
    stale_cancel["validity_epoch"]["state_revision"] = 6
    stale_expire = copy.deepcopy(fixture(EXPIRE_REL))
    stale_expire["locality"]["world_id"] = "other_world"
    stale_shrink = copy.deepcopy(fixture(SHRINK_REL))
    stale_shrink["locality"]["region_id"] = "other_region"
    before = m.ledger_state()
    r1 = m.apply_wire("cancel_offer", stale_cancel, sender("SPF_OWNER"))
    r2 = m.apply_wire("expire_offer", stale_expire, sender("SPF_AUTHORITY"))
    r3 = m.apply_wire("apply_capacity_shrink", stale_shrink, sender("SAR"))
    after = m.ledger_state()
    new_epoch = copy.deepcopy(offer["validity_epoch"])
    new_epoch["generation"] = 4
    new_epoch["state_revision"] = 8
    r_ref = m.apply_local("refresh_epoch", {"new_epoch": new_epoch}, sender("SPF_AUTHORITY"))
    reissued = copy.deepcopy(fixture(CANCEL_REL))
    reissued["validity_epoch"]["generation"] = 4
    reissued["validity_epoch"]["state_revision"] = 8
    r_reissue = m.apply_wire("cancel_offer", reissued, sender("SPF_OWNER"))
    record("D-03", ["C-01", "C-03", "C-04", "C-05"], {
        "stale_cancel_rejected_no_mutation": r1["reason"].startswith("STALE_VALIDITY_EPOCH")
            and before == after,
        "wrong_locality_expire_rejected": r2["reason"] == "LOCALITY_MISMATCH_WORLD",
        "wrong_domain_shrink_rejected": r3["reason"] == "LOCALITY_MISMATCH_REGION",
        "epoch_refresh_preserves_obligations_and_reissue_positive": r_ref["status"] == "ACCEPTED"
            and r_ref["details"].get("obligations_preserved") is True
            and r_reissue["status"] == "ACCEPTED" and r_reissue["lifecycle_state"] == "CANCELLED",
    }, before=before, after=after, positive={"refresh": r_ref["status"], "reissue": r_reissue["status"]},
        original_repro="audit adversarial_probe.py: stale_cancel/stale_expire/stale_shrink")

    # D-04 locality content: scope/count/ids mismatch refused; exact positive accepted.
    m = v21.V21Session(default_context())
    cases = [
        ("scope", "LOCALITY_MISMATCH_SCOPE", [{"op": "set", "path": "locality.scope", "value": "CELL"}]),
        ("count", "LOCALITY_MISMATCH_COUNT", [{"op": "set", "path": "locality.count", "value": 999}]),
        ("ids", "LOCALITY_MISMATCH_IDS", [{"op": "set", "path": "locality.ids", "value": ["other_cell"]}]),
    ]
    checks = {}
    before = m.ledger_state()
    for name, reason, patch in cases:
        d = patched(OFFER_REL, patch)
        d["offer_id"] = f"offer_loc_{name}"
        d["transaction_id"] = f"txn_{name}"
        r, unchanged = rejected_no_mutation(m, "submit_offer",
                                            json.dumps(d, separators=(",", ":")).encode(),
                                            sender("SPF_OWNER"))
        checks[f"{name}_mismatch_refused_no_mutation"] = (r["reason"] == reason and unchanged)
    after = m.ledger_state()
    r_pos = m.apply_wire("submit_offer", fixture_raw(OFFER_REL), sender("SPF_OWNER"))
    checks["positive_exact_locality_accepted"] = r_pos["status"] == "ACCEPTED"
    record("D-04", ["C-01", "C-02"], checks, before=before, after=after,
           positive={"offer_status": r_pos["status"]},
           original_repro="audit probe3.py: locality_scope_ids_count")

    # D-05 transaction binding; ACK/RECONCILE wrong txn refused; matching txn positive.
    m = v21.V21Session(default_context())
    m.apply_wire("submit_offer", fixture(OFFER_REL), sender("SPF_OWNER"))
    m.apply_local("reserve_offer", {"offer_id": "offer_A"}, sender("SPF_AUTHORITY"))
    m.apply_local("mark_pending", {"offer_id": "offer_A"}, sender("SPF_AUTHORITY"))
    bad_ack = copy.deepcopy(fixture(ACK_REL))
    bad_ack["transaction_id"] = "txn_OTHER"
    before_ack = m.ledger_state()
    r_ack_bad = m.apply_wire("submit_ack", bad_ack, sender("SPF_APPLIER"))
    after_ack = m.ledger_state()
    r_ack_ok = m.apply_wire("submit_ack", fixture(ACK_REL), sender("SPF_APPLIER"))
    bad_rec = copy.deepcopy(fixture(REC_REL))
    bad_rec["transaction_id"] = "txn_OTHER"
    bad_rec["reconcile_id"] = "rec_bad"
    before_rec = m.ledger_state()
    r_rec_bad = m.apply_wire("reconcile", bad_rec, sender("SPF_AUTHORITY"))
    after_rec = m.ledger_state()
    r_rec_ok = m.apply_wire("reconcile", fixture(REC_REL), sender("SPF_AUTHORITY"))
    record("D-05", ["D-01", "B-03"], {
        "wrong_txn_ack_refused_no_mutation": r_ack_bad["reason"] == "TRANSACTION_ID_MISMATCH"
            and before_ack == after_ack,
        "wrong_txn_reconcile_refused_no_credit": r_rec_bad["reason"] == "TRANSACTION_ID_MISMATCH"
            and before_rec == after_rec,
        "matching_txn_reconcile_positive": r_ack_ok["status"] == "ACCEPTED"
            and r_rec_ok["status"] == "ACCEPTED" and r_rec_ok["credit_applied"] is True
            and r_rec_ok["measured_savings_credited_mb"] == 200,
    }, before=before_rec, after=after_rec,
        positive={"credit": r_rec_ok["measured_savings_credited_mb"]},
        original_repro="audit adversarial_probe.py: transaction_mismatch")

    # D-06 terminal immutability and exact replay noop.
    m = v21.V21Session(default_context())
    m.apply_wire("submit_offer", fixture(OFFER_REL), sender("SPF_OWNER"))
    m.apply_local("reserve_offer", {"offer_id": "offer_A"}, sender("SPF_AUTHORITY"))
    m.apply_local("mark_pending", {"offer_id": "offer_A"}, sender("SPF_AUTHORITY"))
    m.apply_wire("submit_ack", fixture(ACK_REL), sender("SPF_APPLIER"))
    r_rec = m.apply_wire("reconcile", fixture(REC_REL), sender("SPF_AUTHORITY"))
    before = m.ledger_state()
    cancel_after = copy.deepcopy(fixture(CANCEL_REL))
    cancel_after["cancel_id"] = "cancel_after_rec"
    r_cancel = m.apply_wire("cancel_offer", cancel_after, sender("SPF_OWNER"))
    expire_after = copy.deepcopy(fixture(EXPIRE_REL))
    expire_after["expiry_id"] = "expire_after_rec"
    r_expire = m.apply_wire("expire_offer", expire_after, sender("SPF_AUTHORITY"))
    after = m.ledger_state()
    r_dup = m.apply_wire("reconcile", fixture(REC_REL), sender("SPF_AUTHORITY"))
    after_dup = m.ledger_state()
    # Double expire after cancel on separate optional offer.
    m2 = v21.V21Session(default_context())
    m2.apply_wire("submit_offer", fixture(OFFER_REL), sender("SPF_OWNER"))
    m2.apply_local("reserve_offer", {"offer_id": "offer_A"}, sender("SPF_AUTHORITY"))
    m2.apply_wire("expire_offer", fixture(EXPIRE_REL), sender("SPF_AUTHORITY"))
    b2 = m2.ledger_state()
    e2 = copy.deepcopy(fixture(EXPIRE_REL)); e2["expiry_id"] = "expire_A2"
    r_exp2 = m2.apply_wire("expire_offer", e2, sender("SPF_AUTHORITY"))
    a2 = m2.ledger_state()
    record("D-06", ["E-01", "E-02", "D-02"], {
        "cancel_after_reconciled_refused_no_mutation": r_cancel["reason"] == "ALREADY_TERMINAL"
            and before == after,
        "expire_after_reconciled_refused_no_mutation": r_expire["reason"] == "ALREADY_TERMINAL",
        "double_expire_refused_no_mutation": r_exp2["reason"] == "ALREADY_TERMINAL" and b2 == a2,
        "exact_replay_duplicate_noop": r_dup["status"] == "DUPLICATE_NOOP"
            and r_dup["duplicate"] is True and after == after_dup,
    }, before=before, after=after, positive={"first_reconcile": r_rec["status"]},
        original_repro="audit adversarial_probe.py: terminal_after_reconcile; probe3.py double_expire")

    # D-07 derived overcommit clears after safe release; positive new allocation.
    m = v21.V21Session(default_context())
    m.apply_wire("submit_offer", fixture(OFFER_REL), sender("SPF_OWNER"))
    m.apply_local("reserve_offer", {"offer_id": "offer_A"}, sender("SPF_AUTHORITY"))
    shrink5700 = copy.deepcopy(fixture(SHRINK_REL))
    shrink5700["new_cap"][0]["value"] = 5700.0
    shrink5700["current_committed"][0]["value"] = 5800.0
    r_sh = m.apply_wire("apply_capacity_shrink", shrink5700, sender("SAR"))
    before_cancel = m.ledger_state()
    r_cancel = m.apply_wire("cancel_offer", fixture(CANCEL_REL), sender("SPF_OWNER"))
    after_cancel = m.ledger_state()
    new_offer = copy.deepcopy(fixture(OFFER_REL))
    new_offer["offer_id"] = "offer_after_safe_release"
    new_offer["transaction_id"] = "txn_after_release"
    new_offer["message_id"] = "msg_offer_after_release"
    r_new = m.apply_wire("submit_offer", new_offer, sender("SPF_OWNER"))
    record("D-07", ["F-03", "G-01"], {
        "shrink_sets_overcommitted": r_sh["status"] == "UNRESOLVED"
            and r_sh["overcommitted"] is True,
        "safe_release_recomputes_and_clears_overcommit": r_cancel["status"] == "ACCEPTED"
            and after_cancel["overcommitted"] is False
            and after_cancel["pending_reserved_total_mb"] == 0
            and after_cancel["committed_steady_mb"] == 5000
            and after_cancel["cap_mb"] == 5700,
        "positive_new_offer_allowed_within_cap": r_new["status"] == "ACCEPTED",
    }, before=before_cancel, after=after_cancel,
        positive={"new_offer_status": r_new["status"]},
        original_repro="audit adversarial_probe.py: overcommitted_after_safe_release")

    # D-08 truthful overcommit on authoritative actual > cap; invalid/non-authoritative refused.
    m = v21.V21Session(default_context())
    m.apply_wire("submit_offer", fixture(OFFER_REL), sender("SPF_OWNER"))
    m.apply_local("reserve_offer", {"offer_id": "offer_A"}, sender("SPF_AUTHORITY"))
    m.apply_local("mark_pending", {"offer_id": "offer_A"}, sender("SPF_AUTHORITY"))
    m.apply_wire("submit_ack", fixture(ACK_REL), sender("SPF_APPLIER"))
    schema_bad = copy.deepcopy(fixture(REC_REL))
    schema_bad["measured_new"][0]["status"] = "SYNTHETIC_ESTIMATE"
    schema_bad["measured_new"][0]["confidence"] = 0.8
    schema_bad["measured_new"][0]["sample_age_s"] = None
    schema_bad["measured_new"][0]["measurement_source"] = "synthetic_model"
    b0 = m.ledger_state()
    r_schema_bad = m.apply_wire("reconcile", schema_bad, sender("SPF_AUTHORITY"))
    a0 = m.ledger_state()
    provider_bad = copy.deepcopy(fixture(REC_REL))
    provider_bad["measured_new"] = copy.deepcopy(fixture(UE_REC_REL)["measured_new"])
    r_provider_bad = m.apply_wire("reconcile", provider_bad, sender("SPF_AUTHORITY"))
    a1 = m.ledger_state()
    over = copy.deepcopy(fixture(REC_REL))
    over["measured_release"][0]["value"] = 0.0
    over["measured_new"][0]["value"] = 2000.0
    over["measured_savings"][0]["value"] = 0.0
    b1 = m.ledger_state()
    r_over = m.apply_wire("reconcile", over, sender("SPF_AUTHORITY"))
    a2 = m.ledger_state()
    new_offer = copy.deepcopy(fixture(OFFER_REL))
    new_offer["offer_id"] = "offer_over"; new_offer["transaction_id"] = "txn_over"
    new_offer["message_id"] = "msg_over"
    r_after_over = m.apply_wire("submit_offer", new_offer, sender("SPF_OWNER"))
    record("D-08", ["B-04", "F-03", "G-02"], {
        "schema_invalid_measured_new_refused_no_mutation": r_schema_bad["status"] == "REFUSED"
            and r_schema_bad["reason"] == "SCHEMA_VALIDATION_FAILED" and b0 == a0,
        "provider_environment_mismatch_refused_no_mutation": r_provider_bad["status"] == "REFUSED"
            and r_provider_bad["reason"] == "PROVIDER_ENVIRONMENT_MISMATCH" and a0 == a1,
        "authoritative_overcap_accepted_truthfully": r_over["status"] == "ACCEPTED_OVERCOMMITTED_TRUTHFUL"
            and r_over["reason"] == "AUTHORITATIVE_ACTUAL_OVER_CAP"
            and r_over["overcommitted"] is True and a2["committed_steady_mb"] == 7000
            and a2["cap_mb"] == 6144 and a2["overcommitted"] is True
            and a2["overcommit_reason"] == "AUTHORITATIVE_ACTUAL_OVER_CAP"
            and a2["peak_committed_observed_mb"] == 7000
            and (r_over.get("wire_output") or {}).get("decision_outcome") == "UNRESOLVED",
        "new_allocation_blocked_after_truthful_overcommit": r_after_over["status"] == "REFUSED"
            and r_after_over["reason"] == "OVERCOMMITTED_NO_NEW_ALLOCATIONS",
    }, before=b1, after=a2, positive={"overcommit_truthful_status": r_over["status"]},
        original_repro="audit adversarial_probe.py: reconcile_over_cap")

    # D-09 mandatory over-cap wire refusal and under-cap positive admission.
    m = v21.V21Session(default_context(mandatory_required_count=60, mandatory_cap=40))
    before = m.ledger_state()
    r_mand = m.apply_wire("submit_offer", fixture(MANDATORY_REL), sender("SPF_OWNER"))
    after = m.ledger_state()
    r_opt = m.apply_wire("submit_offer", fixture(OFFER_REL), sender("SPF_OWNER"))
    m_pos = v21.V21Session(default_context())
    r_pos_offer = m_pos.apply_wire("submit_offer", fixture(MANDATORY_REL), sender("SPF_OWNER"))
    r_pos_reserve = m_pos.apply_local("reserve_offer", {"offer_id": "offer_M"}, sender("SPF_AUTHORITY"))
    record("D-09", ["H-01", "H-02"], {
        "mandatory_over_cap_wire_refused": r_mand["status"] == "REFUSED"
            and r_mand["reason"] == "MANDATORY_REQUIRED_OVER_HARD_CAP"
            and before == after and r_mand["side_effects"] is False,
        "all_required_unsatisfied_zero_optional": r_mand["details"].get("optional_admitted") == 0
            and len(r_mand["details"].get("unsatisfied_required", [])) == 60
            and r_mand["details"].get("no_reserve_created") is True
            and (r_mand.get("wire_output") or {}).get("decision_outcome") == "REFUSED",
        "optional_refused_when_mandatory_not_admitted": r_opt["status"] == "REFUSED"
            and r_opt["reason"] == "OPTIONAL_REQUIRES_MANDATORY_SUPPORT_ADMITTED",
        "positive_under_cap_mandatory_admitted": r_pos_offer["status"] == "ACCEPTED"
            and r_pos_reserve["status"] == "ACCEPTED",
    }, before=before, after=after,
        positive={"under_cap_reserve": r_pos_reserve["status"]},
        original_repro="audit adversarial_probe.py: mandatory_over_cap_wire")

    # D-10 authority/owner/provider/environment.
    m = v21.V21Session(default_context())
    m.apply_wire("submit_offer", fixture(OFFER_REL), sender("SPF_OWNER"))
    m.apply_local("reserve_offer", {"offer_id": "offer_A"}, sender("SPF_AUTHORITY"))
    before_ack = m.ledger_state()
    rogue_ack = copy.deepcopy(fixture(ACK_REL))
    rogue_ack["owner"]["owner_id"] = "rogue_owner"
    r_ack = m.apply_wire("submit_ack", rogue_ack, sender("SPF_APPLIER"))
    after_ack = m.ledger_state()
    m.apply_wire("submit_ack", fixture(ACK_REL), sender("SPF_APPLIER"))
    owner_rec = copy.deepcopy(fixture(REC_REL))
    owner_rec["owner"] = {"owner_id": "ue_chaos_authority", "owner_role": "UE_CHAOS"}
    before_rec = m.ledger_state()
    r_rec_owner = m.apply_wire("reconcile", owner_rec, sender("UE_CHAOS"))
    after_rec = m.ledger_state()
    rogue_shrink = copy.deepcopy(fixture(SHRINK_REL))
    rogue_shrink["owner"] = {"owner_id": "spf_owner", "owner_role": "SPF"}
    b_sh = m.ledger_state()
    r_sh_rogue = m.apply_wire("apply_capacity_shrink", rogue_shrink, sender("SPF_OWNER"))
    a_sh = m.ledger_state()
    ue_bad = copy.deepcopy(fixture(UE_REC_REL))
    ue_bad["measured_new"][0]["status"] = "MEASURED_STANDALONE"
    ue_bad["measured_new"][0]["environment"] = "STANDALONE"
    b_ue = m.ledger_state()
    r_ue_bad = m.apply_wire("reconcile", ue_bad, sender("UE_CHAOS"))
    a_ue = m.ledger_state()
    r_ue_ok = m.apply_wire("reconcile", fixture(UE_REC_REL), sender("UE_CHAOS"))
    record("D-10", ["B-01", "B-02", "B-03", "B-04", "B-05"], {
        "rogue_owner_ack_refused_no_mutation": r_ack["reason"] == "OWNER_TRUSTED_CONTEXT_MISMATCH"
            and before_ack == after_ack,
        "reconcile_provider_owner_role_mismatch_refused": r_rec_owner["reason"]
            == "RECONCILE_PROVIDER_OWNER_ROLE_MISMATCH" and before_rec == after_rec,
        "spf_owner_cannot_claim_sar_shrink": r_sh_rogue["reason"]
            == "OWNER_NOT_ALLOWED_FOR_MESSAGE_TYPE" and b_sh == a_sh,
        "ue_chaos_provider_with_spf_env_refused": r_ue_bad["reason"]
            == "PROVIDER_ENVIRONMENT_MISMATCH" and b_ue == a_ue,
        "positive_ue_provider_ue_runtime_accepted": r_ue_ok["status"] == "ACCEPTED"
            and r_ue_ok["credit_applied"] is True,
    }, before=before_rec, after=after_rec, positive={"ue_reconcile": r_ue_ok["status"]},
        original_repro="audit adversarial_probe.py: reconcile_rogue_owner, shrink_rogue_owner_role")

    # D-11 strict JSON/parser: raw fixtures, Python objects, canonical encode, disabled C++ raw session.
    manifest = v21.load_json(v21.MANIFEST_PATH)
    raw_ok = True
    raw_details = []
    for fx in manifest["fixtures"]:
        if fx["kind"] != "raw_text":
            continue
        data = fixture_raw(fx["path"].split("Integration/SAR/v2.1/fixtures/")[-1])
        try:
            parsed = v21.strict_parse_json(data)
            code = "NO_ERROR"
        except v21.StrictJsonError as exc:
            code = exc.code
            parsed = None
        if code != fx["expected_parse_error_code"]:
            raw_ok = False
        if fx.get("expected_valid") and (code != "NO_ERROR" or v21.schema_errors(parsed)):
            raw_ok = False
        raw_details.append({"path": fx["path"], "expected": fx["expected_parse_error_code"],
                            "actual": code})
    py_bad = [
        ("nan", float("nan")), ("inf", float("inf")), ("-inf", float("-inf")),
        ("surrogate", "bad\ud800"), ("big_int", 9007199254740993),
    ]
    py_ok = True
    for _name, val in py_bad:
        try:
            v21.strict_parse_json(json.dumps({"schema_version": "2.1", "x": val}))
            py_ok = False
        except (v21.StrictJsonError, ValueError, TypeError):
            pass
    # Direct Python validator must reject nonfinite dict objects before schema.
    d_nan = copy.deepcopy(fixture(OFFER_REL)); d_nan["created_at_ms"] = float("nan")
    d_inf = copy.deepcopy(fixture(OFFER_REL)); d_inf["resource_vector"]["temporary_peak"][0]["value"] = float("inf")
    encode_strict = True
    try:
        v21.canonical_json({"value": float("nan")})
        encode_strict = False
    except Exception:
        pass
    # Valid surrogate pair and legal UTF-8 accepted.
    pair_ok = v21.strict_parse_json(b'{"x":"\\ud83d\\ude00"}')["x"] == "\U0001F600"
    cpp_cases = [b'{"op":"init","initial_cap_mb":01}', b'{"created_at_ms":1e999}',
                 b'{"a":NaN}', b'{"owner":{"owner_id":"x\xff"}}',
                 b'{"owner":{"owner_id":"\\ud800"}}',
                 b'{"op":"state","op":"unknown"}']
    cpp_all_disabled = True
    for raw in cpp_cases:
        pp = subprocess.run([str(SAR_CORE_EXE), "spf-v2-session"], input=raw + b"\n",
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=20)
        if pp.returncode != 2 or b"LEGACY_V2_SESSION_DISABLED" not in pp.stdout:
            cpp_all_disabled = False
    record("D-11", ["I-01", "I-02", "I-03"], {
        "all_raw_fixture_parser_codes_match": raw_ok,
        "python_nonfinite_and_surrogate_objects_rejected": py_ok
            and v21.validate_message(d_nan)["valid"] is False
            and v21.validate_message(d_inf)["valid"] is False,
        "canonical_encode_rejects_nan": encode_strict,
        "valid_surrogate_pair_accepted": pair_ok,
        "cpp_public_raw_session_rejects_all_raw_bytes_without_ledger": cpp_all_disabled,
    }, before=None, after=None, positive={"raw_fixture_count": len(raw_details)},
        original_repro="audit parser_probe.py/parser_probe2.py")

    # D-12 exact safe integer/domain/roundtrip.
    m = v21.V21Session(default_context())
    before = m.ledger_state()
    r_bad_int = m.apply_wire("submit_offer", fixture_raw("negative/offer_integer_out_of_safe_range.json"),
                             sender("SPF_OWNER"))
    after = m.ledger_state()
    r_good_int = m.apply_wire("submit_offer", fixture_raw("positive/offer_safe_integer_boundary.json"),
                              sender("SPF_OWNER"))
    raw_out = json.dumps(r_good_int, ensure_ascii=False)
    wo = r_good_int.get("wire_output") or {}
    parsed_bounds = {}
    for tok, expect_ok in [("9007199254740991", True), ("9007199254740993", False),
                           ("-9007199254740991", True), ("-9007199254740992", False),
                           ("1e999", False)]:
        try:
            v21.strict_parse_json(('{"n":' + tok + '}').encode())
            actual_ok = True
        except v21.StrictJsonError:
            actual_ok = False
        parsed_bounds[tok] = (actual_ok == expect_ok)
    record("D-12", ["I-02", "A-03"], {
        "out_of_safe_range_rejected_no_mutation": r_bad_int["status"] == "REFUSED"
            and "INTEGER_OUT_OF_SAFE_RANGE" in r_bad_int["reason"] and before == after,
        "max_safe_integer_roundtrip_exact": wo.get("created_at_ms") == 9007199254740991
            and type(wo.get("created_at_ms")) is int
            and '"created_at_ms":9007199254740991' in raw_out.replace(" ", ""),
        "numeric_domain_boundaries": all(parsed_bounds.values()),
    }, before=before, after=after, positive={"created_at_ms": wo.get("created_at_ms")},
        original_repro="audit parser_probe.py: precision_2_53")

    # D-13 notice_id replay/conflict semantics.
    m = v21.V21Session(default_context())
    m.apply_wire("submit_offer", fixture(OFFER_REL), sender("SPF_OWNER"))
    m.apply_local("reserve_offer", {"offer_id": "offer_A"}, sender("SPF_AUTHORITY"))
    r1 = m.apply_wire("apply_capacity_shrink", fixture(SHRINK_REL), sender("SAR"))
    before = m.ledger_state()
    r_dup = m.apply_wire("apply_capacity_shrink", fixture(SHRINK_REL), sender("SAR"))
    after_dup = m.ledger_state()
    conflict = copy.deepcopy(fixture(SHRINK_REL))
    conflict["new_cap"][0]["value"] = 5700.0
    conflict["message_id"] = "msg_shrink_2"
    r_conf = m.apply_wire("apply_capacity_shrink", conflict, sender("SAR"))
    after_conf = m.ledger_state()
    record("D-13", ["D-02", "D-03", "G-01"], {
        "exact_notice_replay_noop": r_dup["status"] == "DUPLICATE_NOOP"
            and r_dup["duplicate"] is True and before == after_dup,
        "changed_notice_payload_conflict_no_cap_change": r_conf["status"] == "REFUSED"
            and r_conf["reason"] == "ID_CONFLICT_CHANGED_PAYLOAD"
            and after_conf["cap_mb"] == 5600 and after_dup == after_conf,
    }, before=before, after=after_dup, positive={"first_shrink": r1["status"]},
        original_repro="audit adversarial_probe.py: duplicate_notice_id_changed_payload")

    # D-14 byte/EOL conformance working-tree check; archive/checkout verified separately post-commit.
    d14 = v21.d14_conformance_checks()
    prov = v21.load_json(v21.PROVENANCE_PATH)
    record("D-14", ["A-03"], {
        "byte_preserving_gitattributes_present": d14["checks"]["gitattributes_star_not_text_present"],
        "all_canonical_hashes_exact": all(x["match"] for x in d14["core_hashes"].values()),
        "fixture_manifest_hashes_match_working_bytes": d14["checks"]["v2_1_manifest_hashes_match_working_bytes"],
        "old_and_legacy_snapshots_immutable": d14["checks"]["legacy_v1_blobs_immutable"]
            and d14["core_hashes"]["old_v2_schema"]["match"],
        "historical_sar_blob_defect_recorded": prov.get("historical_sar_blob_defect_from_audit", {}).get(
            "sar_git_blob_sha256") == "c458366b4ddd3ee118ef03b8103e8b9699be84efee4a884aa27c811cc4ace112",
    }, positive={"bytes_preserved": True},
        residual="Post-commit clean checkout/archive verification is recorded externally after final commit; no self-referential commit hash in tracked evidence.",
        original_repro="audit independent-provenance.json; SAR git blob c458... vs canonical 3de6...")

    return {
        "status": "PASS" if all(r["passed"] for r in results) else "FAIL",
        "finding_count": len(results),
        "passed": sum(1 for r in results if r["passed"]),
        "findings": results,
        "note": "After-remediation executable checks D-01..D-14 through actual SPF-SAR-2.1 public boundary; original audit reproducers executed separately on isolated baseline copy for BEFORE evidence.",
    }


def run_randomized_lifecycle_sequences(seed_count: int = 8, steps_per_seed: int = 24) -> dict[str, Any]:
    """Bounded deterministic randomized lifecycle/replay sequences with invariants."""
    runs = []
    all_ok = True
    base_offer = fixture(OFFER_REL)
    for seed in range(seed_count):
        rng = random.Random(1000 + seed)
        ctx = default_context()
        session = v21.V21Session(ctx)
        oid = "offer_A"
        results_statuses = []
        accepted_replays = []
        invariants_ok = True
        detail = []
        for step in range(steps_per_seed):
            before = session.ledger_state()
            choice = rng.randrange(10)
            res = None
            raw = None
            op = None
            snd = None
            if choice in (0, 1, 2):
                op = "submit_offer"
                snd = sender("SPF_OWNER")
                d = copy.deepcopy(base_offer)
                suffix = f"{seed}_{step}"
                d["offer_id"] = f"offer_{suffix}"
                d["transaction_id"] = f"txn_{suffix}"
                d["message_id"] = f"msg_offer_{suffix}"
                raw = json.dumps(d, separators=(",", ":")).encode()
                res = session.apply_wire(op, raw, snd)
                if res["status"] == "ACCEPTED":
                    accepted_replays.append(("submit_offer", raw, snd))
                    oid = d["offer_id"]
            elif choice in (3, 4):
                if session.offers:
                    oid = rng.choice(sorted(session.offers))
                op = "reserve_offer"
                snd = sender("SPF_AUTHORITY")
                raw = {"offer_id": oid}
                res = session.apply_local(op, raw, snd)
            elif choice == 5:
                if session.offers:
                    oid = rng.choice(sorted(session.offers))
                op = "mark_pending"
                snd = sender("SPF_AUTHORITY")
                raw = {"offer_id": oid}
                res = session.apply_local(op, raw, snd)
            elif choice == 6:
                if session.offers:
                    oid = rng.choice(sorted(session.offers))
                op = "submit_ack"
                snd = sender("SPF_APPLIER")
                rec = session.offers.get(oid)
                if rec is None:
                    res = session.apply_wire(op, fixture(ACK_REL), snd)
                else:
                    d = copy.deepcopy(fixture(ACK_REL))
                    d["ack_id"] = f"ack_{seed}_{step}"
                    d["message_id"] = f"msg_ack_{seed}_{step}"
                    d["offer_id"] = oid
                    d["transaction_id"] = rec["transaction_id"]
                    raw = json.dumps(d, separators=(",", ":")).encode()
                    res = session.apply_wire(op, raw, snd)
                    if res["status"] == "ACCEPTED":
                        accepted_replays.append(("submit_ack", raw, snd))
            elif choice == 7:
                if session.offers:
                    oid = rng.choice(sorted(session.offers))
                op = "reconcile"
                snd = sender("SPF_AUTHORITY")
                rec = session.offers.get(oid)
                d = copy.deepcopy(fixture(REC_REL))
                d["reconcile_id"] = f"rec_{seed}_{step}"
                d["message_id"] = f"msg_rec_{seed}_{step}"
                if rec is not None:
                    d["offer_id"] = oid
                    d["transaction_id"] = rec["transaction_id"]
                raw = json.dumps(d, separators=(",", ":")).encode()
                res = session.apply_wire(op, raw, snd)
                if res["status"] in ("ACCEPTED", "ACCEPTED_OVERCOMMITTED_TRUTHFUL"):
                    accepted_replays.append(("reconcile", raw, snd))
            elif choice == 8:
                if session.offers:
                    oid = rng.choice(sorted(session.offers))
                op = "cancel_offer"
                snd = sender("SPF_OWNER")
                rec = session.offers.get(oid)
                d = copy.deepcopy(fixture(CANCEL_REL))
                d["cancel_id"] = f"cancel_{seed}_{step}"
                d["message_id"] = f"msg_cancel_{seed}_{step}"
                if rec is not None:
                    d["offer_id"] = oid
                    d["transaction_id"] = rec["transaction_id"]
                    d["requested_by_owner_id"] = rec["owner_id"]
                raw = json.dumps(d, separators=(",", ":")).encode()
                res = session.apply_wire(op, raw, snd)
                if res["status"] == "ACCEPTED":
                    accepted_replays.append(("cancel_offer", raw, snd))
            else:
                if session.offers:
                    oid = rng.choice(sorted(session.offers))
                op = "expire_offer"
                snd = sender("SPF_AUTHORITY")
                rec = session.offers.get(oid)
                d = copy.deepcopy(fixture(EXPIRE_REL))
                d["expiry_id"] = f"expire_{seed}_{step}"
                d["message_id"] = f"msg_expire_{seed}_{step}"
                if rec is not None:
                    d["offer_id"] = oid
                    d["transaction_id"] = rec["transaction_id"]
                raw = json.dumps(d, separators=(",", ":")).encode()
                res = session.apply_wire(op, raw, snd)
                if res["status"] == "ACCEPTED":
                    accepted_replays.append(("expire_offer", raw, snd))
            after = session.ledger_state()
            results_statuses.append(res["status"])
            # Invariants: no refused/duplicate side effects; derived ledger invariant.
            if res["status"] in ("REFUSED", "REJECTED_EXPLICIT", "DUPLICATE_NOOP"):
                if res.get("side_effects") or before != after:
                    invariants_ok = False
                    detail.append(f"step {step}: refused/duplicate mutated ledger")
            if res.get("side_effects") is False and before != after:
                invariants_ok = False
                detail.append(f"step {step}: side_effects=false but ledger changed")
            pending = after["pending_reserved_total_mb"]
            committed = after["committed_steady_mb"]
            cap = after["cap_mb"]
            if committed < 0 or pending < 0 or cap < 0:
                invariants_ok = False
                detail.append(f"step {step}: negative ledger")
            if after["overcommitted"] != (committed + pending > cap):
                invariants_ok = False
                detail.append(f"step {step}: overcommitted derivation mismatch")
            if after["available_mb"] != max(0, cap - committed - pending):
                invariants_ok = False
                detail.append(f"step {step}: available mismatch")
            if after["measured_credits_mb"] < 0:
                invariants_ok = False
                detail.append(f"step {step}: negative credits")
            if after["peak_committed_observed_mb"] < committed + pending:
                invariants_ok = False
                detail.append(f"step {step}: peak stale")
            # Validate result and wire output schema on every step.
            if v21.validate_operation_result(res):
                invariants_ok = False
                detail.append(f"step {step}: result schema invalid")
            if res.get("wire_output") is not None and v21.validate_wire_output(res["wire_output"]):
                invariants_ok = False
                detail.append(f"step {step}: wire output schema invalid")
        # Replay a sample of accepted exact messages; must be DUPLICATE_NOOP and no mutation.
        replay_checked = 0
        for op, raw, snd in accepted_replays[:4]:
            before = session.ledger_state()
            res = session.apply_wire(op, raw, snd)
            after = session.ledger_state()
            replay_checked += 1
            if res["status"] != "DUPLICATE_NOOP" or before != after:
                invariants_ok = False
                detail.append(f"replay {op} failed: {res['status']}")
        all_ok = all_ok and invariants_ok
        runs.append({"seed": seed, "steps": steps_per_seed, "sequence_length": len(results_statuses),
                     "replay_checked": replay_checked, "invariants_ok": invariants_ok,
                     "detail": detail[:5], "final_ledger": session.ledger_state()})
    return {"status": "PASS" if all_ok else "FAIL", "seed_count": seed_count,
            "steps_per_seed": steps_per_seed, "runs": runs}
