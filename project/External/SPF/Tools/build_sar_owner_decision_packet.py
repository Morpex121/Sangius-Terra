#!/usr/bin/env python3
"""Read-only owner decision packet from committed SAR normative decision register.

Does not modify the register or publish a new compatibility pin/version.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
REGISTER = ROOT / "Integration/SAR/spf-sar-normative-decision-register-2.json"
EVIDENCE = ROOT / "Evidence/sar-contract-normative-remediation-2.json"
AUDIT_ROOT = Path("C:/Users/Hasee/AppData/Local/Temp/opencode/reaudit-v21-1")
OUT_JSON = ROOT / "Evidence/spf-sar-owner-decision-packet.json"
OUT_MD = ROOT / "SPF-SAR-OWNER-DECISION-PACKET-1.md"

POLICY_IDS = ["F-02", "F-04", "F-05", "F-06", "F-07", "F-09", "F-10", "F-11", "F-12", "F-13"]
NON_POLICY_IDS = ["F-01", "F-03", "F-08"]

# Curated reasons/consequences/acceptance; all source facts loaded read-only from register/evidence/audit.
CURATED = {
    "F-02": {
        "reason": "Preserves the existing safe-integer output invariant and atomic refusal contract without inventing a new durable safety-latch state/recovery protocol; truthful authoritative over-cap acceptance remains for every representable result, while unrepresentable sums fail closed before mutation.",
        "consequences_spf": "Add explicit overflow refusal code/clause to SPF normative+reference; reference arithmetic prevalidates all derived values; schema/result remain in safe integer domain; no latch fields added under recommended A.",
        "consequences_sar": "SAR adapter must prevalidate all intermediate/derived accounting arithmetic and refuse atomically before mutation; cannot serialize >MAX_SAFE values; SAR tests need overflow negative controls and full-snapshot unchanged checks.",
        "compatibility": "Clarifies/tightens accepted transition at unrepresentable boundary; alternative B would add breaking state/result/latch fields and recovery semantics.",
        "acceptance_test": "RECONCILE measured_new=MAX_SAFE with committed 5000 -> typed REFUSED ACCOUNTING_OVERFLOW, full snapshot unchanged, no credit/peak/out-of-domain output; representable truthful overcap still ACCEPTED_OVERCOMMITTED_TRUTHFUL; two-reconcile credit overflow refused.",
    },
    "F-04": {
        "reason": "Positive canonical CONTRACT_DECLARATION fixture uses scope WORLD while trusted session locality is REGION; a contract-domain validation rule preserves explicit epoch/locality safety without breaking the existing contract-level concept, whereas naive equality requires changing the fixture/contract semantics.",
        "consequences_spf": "Add explicit declaration epoch exact-match and contract-domain locality rule to SPF semantic spec/reference/tests; clarify allowed scope/world/CS/representation/count/ids checks; update/add fixtures only under new version after owner decision.",
        "consequences_sar": "SAR declaration handler must validate epoch and declared contract-domain locality before ACCEPTED; stale/wrong-world/region/CS/representation declarations refused typed with no mutation; adapt tests for declaration fixture semantics.",
        "compatibility": "Semantic clarification/definition of accepted declaration locality; alternative C strict transaction-locality equality would invalidate current positive WORLD declaration and require fixture changes = breaking.",
        "acceptance_test": "Stale epoch declaration refused STALE_VALIDITY_EPOCH_OR_REVISION; wrong world/region/CS/representation refused LOCALITY_MISMATCH_*; valid WORLD-over-REGION declaration accepted under rule A; no mutation on refusal.",
    },
    "F-05": {
        "reason": "Explicit both-generation-and-state_revision strict increase is simplest deterministic monotonicity and avoids ambiguous pair comparisons/reset semantics; schema validityEpoch validation is mandatory regardless.",
        "consequences_spf": "SPF reference validates new_epoch against validityEpoch schema (additionalProperties false, integer safe range, pattern, non-empty strings) and chosen monotonic rule; refuses INVALID_EPOCH_REFRESH before mutation; preserves offers/reservations/protected support.",
        "consequences_sar": "SAR trusted refresh must use shared schema validation and chosen monotonic rule; reject malformed epoch, decreasing/equal generation or state_revision, no expected_epoch corruption; stale obligations/messages remain refused and require reissue.",
        "compatibility": "Tightens invalid-refresh acceptance and clarifies monotonic contract; breaking only for callers relying on malformed refresh acceptance or reset semantics.",
        "acceptance_test": "Invalid extra/string/float/negative/pattern epoch refused INVALID_EPOCH_REFRESH with snapshot unchanged; generation/revision decrease/equal refused; valid strict increase accepted preserving obligations/protected support; stale old message refused.",
    },
    "F-06": {
        "reason": "Fixed non-reflected operation token in a schema-valid refusal envelope avoids arbitrary user reflection and keeps result schema uniform; a new diagnostic envelope adds more versioning surface than needed.",
        "consequences_spf": "Define malformed-operation structured refusal shape and diagnostic precedence in SPF normative+reference; malformed operation returns schema-valid result, never raises, no ledger mutation.",
        "consequences_sar": "SAR public wire/CLI entrypoints must catch malformed operation/envelope before dispatch and return structured refusal without INTERNAL_ERROR/exception; implement same precedence table and output validation.",
        "compatibility": "Adds explicit diagnostic/precedence behavior; breaking where callers expected exceptions/INTERNAL_ERROR or reflected operation strings.",
        "acceptance_test": "apply_wire('', valid_offer), None, int, list, dict, unknown operation and malformed envelope return schema-valid typed refusal, no exception, exact full snapshot unchanged; precedence matrix tests for parse/route/schema/authority/epoch/replay/terminal.",
    },
    "F-07": {
        "reason": "Exact signed available formula matches existing F-03 normative equation and exposes overshoot instead of hiding it; a separate nonnegative allocatable field preserves clear allocation diagnostics without conflating the two meanings.",
        "consequences_spf": "Clarify available_mb signed exact formula and optional allocatable_mb=max(0,available) field semantics in SPF spec/result schema/reference; keep reserve/new allocation refusal while overcommitted and peak/reservation equations unchanged.",
        "consequences_sar": "SAR ledger diagnostics must stop clamping available to 0 or explicitly implement signed available + allocatable field per owner choice; tests verify 7000/6144 -> -856 and allocatable 0, pending included, release/recovery.",
        "compatibility": "Field semantics/schema change (negative available or added allocatable field); result consumers/tests must update.",
        "acceptance_test": "Truthful overcap committed=7000 cap=6144 pending=0 reports available_mb=-856 (recommended A) and allocatable=0, overcommitted true; pending reservations included; release/cancel clears overcommit per formula; no new allocations while overcommitted.",
    },
    "F-09": {
        "reason": "Idempotent retry after epoch refresh requires recognizing an already accepted exact ID as DUPLICATE_NOOP; otherwise transport retries after refresh fail spuriously. Zero mutation makes no-op safe and stale new messages remain refused.",
        "consequences_spf": "Add explicit precedence table to SPF semantic spec/reference: exact accepted replay with identical canonical fingerprint including original epoch returns DUPLICATE_NOOP before current-epoch refusal; modified/stale new messages refused; no duplicate credit/reservation.",
        "consequences_sar": "SAR replay registry must preserve accepted-ID semantic fingerprint/epoch and check exact replay before stale-epoch refusal; ensure no mutation; document in adapter tests and conformance.",
        "compatibility": "Explicit resolution of contradiction between D-02 replay and C-04/C-05 stale-epoch refusal; behavior change for old exact-ID retries after refresh only.",
        "acceptance_test": "Accept offer+cancel, refresh epoch, exact old CANCEL -> DUPLICATE_NOOP zero mutation; old modified payload -> conflict/stale refused; new stale message -> STALE_VALIDITY_EPOCH_OR_REVISION refused; no duplicate credit/reservation; all message types, replay/epoch/terminal precedence table.",
    },
    "F-10": {
        "reason": "Enforcing the arithmetic delta prevents contradictory measured_savings from creating excess credit while keeping committed_steady update based on release/new; refusing contradiction atomically is safer than silently trusting an inconsistent credit field.",
        "consequences_spf": "Spec must define signed delta/equation and negative-domain handling; reference validates savings consistency before mutation, refuses MEASURED_SAVINGS_INCONSISTENT, credits only validated delta; no theoretical/estimated credit.",
        "consequences_sar": "SAR reconcile handler must validate authoritative measured vector consistency (and sign/domain), refuse contradictions atomically with no credit/mutation, update committed via release-new, preserve overcap truthfulness.",
        "compatibility": "Breaking for payloads with inconsistent savings or negative delta if schema currently nonnegative; requires explicit schema/formula clarification.",
        "acceptance_test": "release=1000/new=800/savings=9999 refused, credits/committed unchanged; consistent 1000/800/200 accepted credit 200 committed 4800; zero/equal; negative delta policy tested; overcap representable still truthfully accepted.",
    },
    "F-11": {
        "reason": "One session-wide immutable message_id binding prevents duplicate side effects/overwritten registry and gives D-02 replay semantics a clear namespace; per-type/descriptive alternatives weaken duplicate protection and remain ambiguous cross-type.",
        "consequences_spf": "Define global message_id namespace/lifetime/binding/fingerprint/collision rules in SPF spec/reference; registry never overwrites; exact replay no-op, changed payload/type/owner/epoch conflict; rejected ID not consumed; preserve distinct offer/notice/etc namespaces and binding checks.",
        "consequences_sar": "SAR must implement message_id id-store with immutable binding/fingerprint across all message types and return conflict on reuse; preserve other ID namespaces and tests for cross-type/owner/epoch collisions.",
        "compatibility": "Breaking for messages reusing same message_id across types/payloads that were previously accepted/overwritten.",
        "acceptance_test": "Two offers same message_id distinct offer/transaction -> first accepted, second ID_CONFLICT_CHANGED_PAYLOAD refused, store not overwritten; exact replay DUPLICATE_NOOP; changed type/owner/epoch conflict; rejected ID reusable not consumed; cross-namespace matrix.",
    },
    "F-12": {
        "reason": "Descriptive theoretical costs are allowed by F-01 and may legitimately be CPU/GPU/WORK_UNITS/fractional; preserving them with explicit non-credit diagnostics avoids silent zeroing/collapse while never granting credit.",
        "consequences_spf": "Define theoretical_cost validation/reporting semantics in SPF spec/reference/result diagnostics; keep never-credited invariant; likely result schema/diagnostic extension (or choose restriction B without new diagnostic shape).",
        "consequences_sar": "SAR reconcile must validate all theoretical_cost components and report them without silent 0/credit; implement chosen diagnostics/restriction consistently and test CPU/GPU/fractional/mixed vectors.",
        "compatibility": "Result diagnostic/schema change for A; domain restriction/breaking refusal for B; either choice requires explicit version update.",
        "acceptance_test": "CPU_TIME/GPU_TIME/WORK_UNITS/fractional MEMORY theoretical_cost accepted for validation and reported explicitly non-credited under A (or typed refused under B), never credited/no ledger mutation; mixed vectors consistent; exact diagnostic fields.",
    },
    "F-13": {
        "reason": "A single deterministic precedence table removes reason-code ambiguity across terminal states/replay/epoch; ALREADY_TERMINAL for new transitions aligns with E-02 immutable terminal guarantee while exact replay remains DUPLICATE_NOOP.",
        "consequences_spf": "Add terminal/replay/epoch diagnostic precedence table and reason-code ordering to SPF semantic spec/reference; terminal check before transition-specific ACK-applied guard; exact replay still no-op.",
        "consequences_sar": "SAR must implement same precedence/reason selection across cancel/expire/ack/reconcile on all terminal states; preserve immutable terminal/no mutation/no credit; adapter tests cover all terminal x operation combos.",
        "compatibility": "Reason-code/result behavior change (no state change); minor breaking for tests/consumers expecting RECONCILE_REQUIRES_ACK_APPLIED post-terminal.",
        "acceptance_test": "All terminal states CANCELLED/EXPIRED/FAILED/REFUSED/APPLIED_RECONCILED/UNRESOLVED x new cancel/expire/ack/reconcile return ALREADY_TERMINAL per table (late ACK code if retained); exact/modified replay and epoch conflicts follow precedence; full snapshot unchanged.",
    },
}


def sha(p: Path) -> str | None:
    return hashlib.sha256(p.read_bytes()).hexdigest() if p.is_file() else None


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--json-out", default=str(OUT_JSON))
    ap.add_argument("--md-out", default=str(OUT_MD))
    args = ap.parse_args()
    if not REGISTER.is_file() or not EVIDENCE.is_file():
        print("BLOCKED_EVIDENCE: register or normative remediation evidence missing")
        return 2
    reg = json.loads(REGISTER.read_text(encoding="utf-8"))
    ev = json.loads(EVIDENCE.read_text(encoding="utf-8"))
    minimal = json.loads((AUDIT_ROOT / "evidence/minimal-cases.json").read_text(encoding="utf-8")) if (AUDIT_ROOT / "evidence/minimal-cases.json").is_file() else {}
    minimal_by = {c.get("id", "").split("-")[0] + "-" + c.get("id", "").split("-")[1] if c.get("id", "").count("-") >= 1 else c.get("id"): c for c in minimal.get("cases", [])}
    by_id = {r["id"]: r for r in reg["f_findings"]}
    obs = ev.get("spf_reference_reproduction", {}).get("observations", {})
    entries = []
    for fid in POLICY_IDS:
        r = by_id.get(fid)
        if not r:
            raise SystemExit(f"register missing {fid}")
        cur = CURATED[fid]
        m = minimal_by.get(fid, {})
        expected_observation = obs.get(fid)
        entries.append({
            "id": fid, "short": r["short"], "owner_decision_needed": True,
            "minimal_reproducer": {
                "summary": m.get("input_summary") or r["observed_baseline"],
                "observed_output": r["observed_baseline"],
                "spf_reference_observation": expected_observation,
                "command": "python -X utf8 Tools/run_sar_contract_normative_remediation_gate.py --out Evidence/sar-contract-normative-remediation-2.json",
                "audit_reproducer": f"{AUDIT_ROOT.as_posix()}/{m.get('file', 'reproducers/probe_v21.py')}",
                "audit_minimal_case_id": m.get("id"),
                "audit_artifacts_sha256": {k: sha(AUDIT_ROOT / p) for k, p in (("audit-findings", "evidence/audit-findings.json"), ("minimal-cases", "evidence/minimal-cases.json"))},
            },
            "exact_current_clause_and_fixture": {
                "expected_per_clause": r["expected_per_clause"],
                "current_clauses": m.get("clause") or [],
                "fixture_reference": m.get("id") or r.get("tests", []),
                "register_tests": r.get("tests", []),
                "impacted_fields": r.get("impacted_fields", []),
            },
            "all_alternatives": r.get("alternatives", []),
            "register_recommendation": r.get("recommended"),
            "recommendation_reason": cur["reason"],
            "owning_repo": r.get("owning_repo"),
            "consequences": {"spf": cur["consequences_spf"], "sar": cur["consequences_sar"]},
            "breaking_and_compatibility": {"register_breaking": r.get("breaking"), "note": cur["compatibility"]},
            "acceptance_test": {"register_tests": r.get("tests", []), "packet_acceptance": cur["acceptance_test"]},
            "proposed_resolution_in_register": r.get("proposed_resolution"),
        })
    non_policy = []
    for fid in NON_POLICY_IDS:
        r = by_id.get(fid)
        m = minimal_by.get(fid, {})
        non_policy.append({
            "id": fid, "short": r.get("short"), "owner_policy_decision_needed": False,
            "classification": r.get("gap_classification"),
            "observed_baseline": r.get("observed_baseline"),
            "expected_per_clause": r.get("expected_per_clause"),
            "proposed_resolution": r.get("proposed_resolution"),
            "owning_repo": r.get("owning_repo"),
            "impacted_fields": r.get("impacted_fields"),
            "tests": r.get("tests"),
            "note": "Defect/clarification item; separate from the 10 policy decisions; still requires normative version publication after policy decisions.",
        })
    packet = {
        "schema_version": "1.0",
        "gate": "SPF-SAR-OWNER-DECISION-PACKET-1",
        "generated_at_utc": datetime.now(timezone.utc).isoformat(),
        "status": "READ_ONLY_OWNER_DECISION_PREP_NOT_NORMATIVE_PUBLICATION",
        "source_register": {"path": "Integration/SAR/spf-sar-normative-decision-register-2.json", "sha256": sha(REGISTER),
                            "register_status": reg.get("status"), "register_new_pin": reg.get("new_pin"), "register_new_tag": reg.get("new_tag")},
        "source_evidence": {"path": "Evidence/sar-contract-normative-remediation-2.json", "sha256": sha(EVIDENCE),
                            "evidence_status": ev.get("status")},
        "no_register_modification": True,
        "no_new_normative_pin": True,
        "no_normative_publication": True,
        "current_canonical_pin": {"commit": "433341086bc3736dafd903958c085bda9c60a774", "tag": "spf-sar-contract-v2.1"},
        "preserved_flags": {"SAR_SCHEMA_MATCH": False, "SAR_migration": "PARTIAL", "runtime_integration": False,
                            "actuator_grant": "NONE_IN_THIS_GATE", "automatic_actuator": False},
        "policy_decisions_required": entries,
        "non_policy_defect_clarifications": non_policy,
    }
    Path(args.json_out).parent.mkdir(parents=True, exist_ok=True)
    Path(args.json_out).write_text(json.dumps(packet, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    # Compact markdown for owner.
    md = ["# SPF-SAR Owner Decision Packet (read-only preparation)",
          "",
          f"Source register: `Integration/SAR/spf-sar-normative-decision-register-2.json` (`{packet['source_register']['sha256']}`), status `{reg.get('status')}`; evidence `{packet['source_evidence']['sha256']}`.",
          "**No register modification, no new compatibility pin/tag, no v2.2 publication.** Current canonical pin remains `433341086bc3736dafd903958c085bda9c60a774` / `spf-sar-contract-v2.1`. `SAR_SCHEMA_MATCH=false`, `SAR_migration=PARTIAL`, `runtime_integration=false`, `actuator_grant=NONE_IN_THIS_GATE`, `automatic_actuator=false`.",
          "",
          "## Policy decisions required (10)"]
    for e in entries:
        md += [f"### {e['id']} — {e['short']}",
               f"- **Minimal reproducer:** {e['minimal_reproducer']['summary']} -> observed: {e['minimal_reproducer']['observed_output']}",
               f"- **SPF reference observation:** `{json.dumps(e['minimal_reproducer']['spf_reference_observation'], ensure_ascii=False)}`; audit reproducer `{e['minimal_reproducer']['audit_reproducer']}`.",
               f"- **Exact current clause/fixture:** {e['exact_current_clause_and_fixture']['expected_per_clause']} Clauses: {', '.join(e['exact_current_clause_and_fixture']['current_clauses']) or 'see register'}; fixture/case: `{e['exact_current_clause_and_fixture']['fixture_reference']}`.",
               f"- **All alternatives:**",
               *[f"  - {a}" for a in e["all_alternatives"]],
               f"- **Register recommendation:** **{e['register_recommendation']}** — {e['recommendation_reason']}",
               f"- **Consequences:** SPF: {e['consequences']['spf']} SAR: {e['consequences']['sar']}",
               f"- **Breaking/compatibility:** {e['breaking_and_compatibility']['register_breaking']} {e['breaking_and_compatibility']['note']}",
               f"- **Acceptance test:** {e['acceptance_test']['packet_acceptance']}",
               ""]
    md += ["## Separate non-policy defect/clarification items (no policy choice requested here)"]
    for e in non_policy:
        md += [f"- **{e['id']}** — {e['short']}: {e['classification']} Resolution: {e['proposed_resolution']} Owning repo: {e['owning_repo']}.",
               f"  - Observed: {e['observed_baseline']}"]
    md += ["", "Owner must choose each of the 10 decisions; then a separate authorized normative publication/implementation gate may publish the next additive version, fixtures, migration packet and tag. SAR implementation and independent re-audit remain separate."]
    Path(args.md_out).write_text("\n".join(md) + "\n", encoding="utf-8")
    print(json.dumps({"status": packet["status"], "json": args.json_out, "md": args.md_out,
                      "policy_decisions": len(entries), "non_policy": len(non_policy),
                      "register_unchanged_sha256": sha(REGISTER)}, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
