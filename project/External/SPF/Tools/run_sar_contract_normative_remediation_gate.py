#!/usr/bin/env python3
"""SPF-SAR-CONTRACT-NORMATIVE-REMEDIATION-2 preflight, SPF-side reproduction and decision register.

This gate intentionally stops before normative publication when owner decisions are required.
It does not modify v2.1 artifacts, does not claim a new pin/tag and does not execute SAR code.
"""
from __future__ import annotations

import argparse
import copy
import hashlib
import json
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))
sys.path.insert(0, str(ROOT / "Tools"))

from spf import sar_contract_v21 as ref  # noqa: E402

SPEC_PATH = ROOT / "Data/Reference/sar_contract_normative_remediation_spec.json"
REGISTER_PATH = ROOT / "Integration/SAR/spf-sar-normative-decision-register-2.json"
EVIDENCE_PATH = ROOT / "Evidence/sar-contract-normative-remediation-2.json"
AUDIT_ROOT = Path("C:/Users/Hasee/AppData/Local/Temp/opencode/reaudit-v21-1")


def now_utc() -> str:
    return datetime.now(timezone.utc).isoformat()


def sha256_bytes(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def sha256_file(p: Path) -> str:
    return sha256_bytes(p.read_bytes())


def git_bytes(spec: str) -> bytes:
    return subprocess.check_output(["git", "-C", str(ROOT), "show", spec])


def build_decision_register(spec: dict) -> dict:
    f_rows = [
        {
            "id": "F-01", "short": "created_at_ms integral-float silent coercion",
            "observed_baseline": "SPF reference and SAR accept schema-valid OFFER created_at_ms=250.0 / 9007199254740991.0 and DECISION.created_at_ms becomes 100 instead of 250/9007199254740991.",
            "expected_per_clause": "I-02/I-03/D-12/A-03: safe integer domain, integral floats normalized to int, exact canonical output; no silent metadata substitution.",
            "gap_classification": "SPF reference defect + normative clarification (lexical/value domain and output canonicalization not explicit enough); SAR implementation defect reported by audit.",
            "proposed_resolution": "Parse raw JSON numbers exactly (decimal lexeme/Decimal, never float-first); accept only mathematically integral values within [0, MAX_SAFE_INT] for created_at_ms, normalize to integer, emit exact canonical integer; reject fractional/out-of-domain with typed refusal before mutation. Python object path accepts int and finite integral float exactly convertible within safe range; no default 100.",
            "alternatives": ["A (recommended): normalize integral safe values to int per existing I-02/I-03; reject non-integral/out-of-range.", "B: reject all non-int JSON tokens including 250.0 (semantic tightening; requires schema/lexical change)."],
            "recommended": "A",
            "owning_repo": "SPF reference/normative clarification; SAR implementation", "owner_decision_needed": False,
            "breaking": "Clarification consistent with v2.1 no semantic change; reference output defect fix.",
            "impacted_fields": ["created_at_ms", "canonical JSON output", "numeric parser"],
            "tests": ["parsed/raw 250.0, 9007199254740991.0, fractional 250.5, out-of-range 9007199254740993", "negative control wrong default 100", "byte/dict/CLI equivalence"],
        },
        {
            "id": "F-02", "short": "Accounting intermediate overflow beyond safe integer domain",
            "observed_baseline": "SPF reference/SAR accept valid RECONCILE measured_new=MAX_SAFE with committed 5000 -> committed/peak 9007199254745991 > MAX_SAFE; two reconciles -> credits 18,014,398,509,481,982; out-of-domain serialized state.",
            "expected_per_clause": "F-02/G-02/D-12/I-02 safe integer accounting and exact sums; truthful actual > cap must not be silently dropped; no out-of-domain state/output.",
            "gap_classification": "Normative gap/policy decision (unrepresentable authoritative actual and whether safety latch exists) + SPF/SAR arithmetic defect.",
            "proposed_resolution": "Prevalidate every intermediate and derived value (delta/committed/pending/available/peak/credits/events) on exact integers; if any result is outside signed/unsigned MAX_SAFE, refuse atomically before mutation with typed REFUSED ACCOUNTING_OVERFLOW (diagnostic includes operands/expression/limits, no ledger/state mutation, no credit/reservation). Truthful authoritative-over-cap acceptance applies only to representable results. No latch unless owner selects B.",
            "alternatives": ["A (recommended): fail-closed typed refusal before mutation; no new latch/state; caller must reduce/resolve externally.", "B: accept and create explicit durable ACCOUNTING_UNRESOLVED_OVERFLOW safety latch blocking allocations/credits/recovery until external resolution; adds state/fields/result schema and recovery semantics."],
            "recommended": "A",
            "owning_repo": "SPF normative + reference; SAR implementation", "owner_decision_needed": True,
            "breaking": "YES for B; even A adds explicit refusal/error code and tightens accepted transition at safe boundary.",
            "impacted_fields": ["committed_steady_mb", "peak_committed_observed_mb", "measured_credits_mb", "credit_events", "pending_reserved_total", "available/allocatable", "RECONCILE result/state"],
            "tests": ["MAX_SAFE bound exact pass", "MAX_SAFE+1 overflow refuse atomic full snapshot unchanged", "two-reconcile credit overflow", "truthful overcap representable still accepted", "negative control partial mutation"],
        },
        {
            "id": "F-03", "short": "Strict JSON/UTF-8/object ingress policy and byte/depth limit bypass",
            "observed_baseline": "SPF reference/SAR dict OFFER with >1 MiB expression accepted and mutates ledger while bytes/str path refused MAX_DOCUMENT_BYTES_EXCEEDED; depth/object/cycle/serialization equivalence gaps.",
            "expected_per_clause": "A-01/I-01: every external entrypoint strict parse/schema/semantic before mutation; UTF-8 no BOM, no duplicates/nonfinite/surrogates, max bytes 1048576, max depth 64, typed errors.",
            "gap_classification": "SPF reference defect + normative clarification for object ingress canonical measurement; SAR implementation defect.",
            "proposed_resolution": "Define all external wire ingress forms (bytes, str, dict/object) to share one canonical JSON encoding/size/depth check before schema/mutation: UTF-8 canonical RFC-compatible JSON with allow_nan=false, strict string/key checks, no cycles, top-level object required; measure encoded UTF-8 bytes and depth identically; reject cycle/non-string key/nonfinite/lone surrogate/non-JSON types with typed parser errors; 1048576/64 limits apply equally; no bypass through trusted/object APIs except documented internal non-wire helpers.",
            "alternatives": ["A (recommended): canonical UTF-8 JSON encoding of object for the same byte/depth/type gate; bytes/str/dict equivalent.", "B: restrict public wire API to bytes/str only and make dict path an internal/test-only helper (API narrowing)."],
            "recommended": "A",
            "owning_repo": "SPF normative + reference; SAR implementation", "owner_decision_needed": False,
            "breaking": "Clarification + defect fix; closes acceptance of oversized dict input.",
            "impacted_fields": ["all ingress parser limits", "JSON canonicalization", "diagnostics"],
            "tests": ["1 MiB +/-1 multibyte bytes/str/dict", "depth 64/65", "cycle/non-string key/nonfinite/surrogate", "raw vs parsed equivalence", "no mutation on refusal"],
        },
        {
            "id": "F-04", "short": "CONTRACT_DECLARATION authority/epoch/locality validation conflict",
            "observed_baseline": "SPF reference/SAR accept stale validity_epoch and wrong world/locality CONTRACT_DECLARATION (no mutation) as CONTRACT_DECLARATION_VALID; canonical positive declaration fixture declares scope WORLD while trusted expected locality is REGION.",
            "expected_per_clause": "B-01/C-04/C-01 declaration must be signed/authorized and validate epoch/locality on every message type; exact locality semantics for declaration not clearly stated and fixture conflicts with naive equality.",
            "gap_classification": "SPF reference defect + normative ambiguity/contradiction (declaration scope/locality authority vs trusted session locality); SAR implementation defect.",
            "proposed_resolution": "Validate declaration epoch exactly against trusted current epoch before acceptance. For locality, explicitly define declaration locality domain: recommended rule is declaration is contract-level; world_id/coordinate_system/coordinate_system_version/representation_ids must match trusted session domain locality, scope may be WORLD or REGION declared contract domain, and count/ids must satisfy schema/locality consistency; transaction/body locality must not be required. Or make declaration locality equal trusted expected_domain_locality and update positive fixture.",
            "alternatives": ["A (recommended): contract-domain declaration rule (strict epoch + world/CS/representation match; scope WORLD/REGION allowed with consistency rules).", "B: strict equality with trusted expected_domain_locality and update canonical fixtures/trusted context.", "C: declaration locality must equal trusted expected_locality (would invalidate current WORLD vs REGION positive fixture unless fixture changed)."],
            "recommended": "A",
            "owning_repo": "SPF normative decision + reference; SAR implementation", "owner_decision_needed": True,
            "breaking": "YES (definition of accepted declaration locality and positive fixture semantics).",
            "impacted_fields": ["CONTRACT_DECLARATION validity_epoch", "locality scope/world/region/representation_ids/count/ids", "CONTRACT_DECLARATION_VALID result"],
            "tests": ["stale epoch", "wrong world/region/CS/representation", "WORLD declaration over REGION session", "valid declaration positive control", "sender/authority table negative controls"],
        },
        {
            "id": "F-05", "short": "refresh_epoch schema/monotonic validation gap",
            "observed_baseline": "SPF reference/SAR trusted refresh_epoch accepts generation string/float, negative state_revision, invalid epoch pattern, extra fields and stores schema-invalid expected_epoch (no validityEpoch schema check).",
            "expected_per_clause": "C-05/I-02 schema validityEpoch and monotonic generation/revision increase; trusted SPF authority; obligations/protected support unchanged; invalid/stale refresh refused.",
            "gap_classification": "SPF reference defect + normative ambiguity on monotonic comparison/reissue rules; SAR implementation defect.",
            "proposed_resolution": "Validate new_epoch with the main schema validityEpoch definition (additionalProperties=false, integer safe ranges, epoch pattern, nonempty revisions). Define monotonicity explicitly: recommended strictly greater (generation, state_revision) lexicographic or both strictly greater; record choice. Refuse with typed INVALID_EPOCH_REFRESH before mutation; on acceptance only replace expected_epoch and never drop offers/reservations/protected support; stale messages remain refused; reissue required.",
            "alternatives": ["A (recommended): both generation and state_revision strictly increase (no reuse/decrease).", "B: lexicographic pair strictly greater (generation may increase while revision resets).", "C: non-decreasing both and at least one strict increase."],
            "recommended": "A",
            "owning_repo": "SPF normative decision + reference; SAR implementation", "owner_decision_needed": True,
            "breaking": "YES for monotonic rule clarification and invalid-epoch acceptance tightening.",
            "impacted_fields": ["expected_epoch", "validity_epoch generation/state_revision/strings", "refresh_epoch result", "stale-message behavior"],
            "tests": ["schema invalid extra/type/negative/pattern", "generation/revision decrease/equal variants", "valid monotonic refresh preserves offers/reservations", "stale old message refused"],
        },
        {
            "id": "F-06", "short": "Malformed operation/envelope raises exception instead of structured refusal",
            "observed_baseline": "SPF reference raises RuntimeError on apply_wire('', valid_offer) (result schema operation minLength) and TypeError for unhashable list/dict operation; SAR CLI returns INTERNAL_ERROR; no ledger mutation observed.",
            "expected_per_clause": "A-01/A-02/A-03 structured typed refusal before mutation; no unsafe arbitrary reflection; result schema valid if result object returned; diagnostic precedence defined.",
            "gap_classification": "SPF reference + SAR implementation defect; missing normative diagnostic envelope/precedence policy.",
            "proposed_resolution": "Validate operation type/name before handler dispatch; malformed operation returns a schema-valid structured refusal using a fixed non-reflected operation token allowed by result schema (or a separately versioned diagnostic object if schema cannot represent); never reflect arbitrary user type/string; define precedence: outer transport/JSON parse -> operation type/name -> envelope/route -> schema -> authority -> epoch/locality -> replay/terminal. No mutation.",
            "alternatives": ["A (recommended): fixed sanitized operation token + typed reason INVALID_OPERATION in schema-valid result; define precedence.", "B: add a dedicated diagnostic-result schema/envelope (more versioning change) for ingress errors."],
            "recommended": "A",
            "owning_repo": "SPF normative + reference; SAR implementation", "owner_decision_needed": True,
            "breaking": "YES for diagnostic shape/precedence; prevents exception leak.",
            "impacted_fields": ["operation", "result schema", "reason codes", "CLI/API error response"],
            "tests": ["'', None, int, list, dict, unknown string operations; bytes/object paths", "no exception/no mutation", "result schema valid", "diagnostic precedence matrix"],
        },
        {
            "id": "F-07", "short": "available_mb clamp vs signed available/allocatable formula",
            "observed_baseline": "SPF reference/SAR ledger_state reports available_mb=0 after truthful overcap committed=7000/cap=6144/pending=0 although F-03 formula gives -856; overcommitted=true preserved.",
            "expected_per_clause": "F-03/G-02 formula available=cap-committed_steady-pending_reserved_total; no hidden clamp; allocatability separately non-negative/derived.",
            "gap_classification": "SPF normative/schema ambiguity (signed diagnostic vs clamped field) + SPF/SAR reference defect.",
            "proposed_resolution": "Make ledger diagnostic formula exact signed available_mb = cap - committed_steady - pending_reserved_total (can be negative, e.g. -856); define allocatable_mb = max(0, available_mb) if an allocatable field is exposed, and enforce allocation only when not overcommitted and fit checks; recompute after every mutation; keep peak/release/overcommit equations unchanged.",
            "alternatives": ["A (recommended): signed available_mb exact formula; optional explicit allocatable_mb=max(0,available) separate field.", "B: keep available_mb clamped at 0 but add explicit overcap_overshoot_mb plus documented clamp (requires normative clarification)."],
            "recommended": "A",
            "owning_repo": "SPF normative/schema clarification + reference; SAR implementation", "owner_decision_needed": True,
            "breaking": "YES for field semantics/schema (negative available_mb or new allocatable field).",
            "impacted_fields": ["ledger_state.available_mb", "allocatable_mb", "overcommitted", "overcommit_reason", "peak/reserved/committed formulas"],
            "tests": ["7000/6144 -> available -856, allocatable 0", "pending reservations included", "release clears negative/overcommit", "reserve refused while overcommitted"],
        },
        {
            "id": "F-08", "short": "Evidence EOL / committed-blob reproducibility",
            "observed_baseline": "Audit: SAR repo committed LF blob hash vs recorded CRLF working hash mismatch; clean LF checkout/archive gate BLOCKED, autocrlf=true PASS; SPF repo uses `.gitattributes * -text` and SPF v2.1 pinned artifact blob hashes match current bytes.",
            "expected_per_clause": "A-03/D-14 exact committed bytes/canonical hashing policy covering every hashed evidence/reference/fixture/script/vendor path; clean LF+CRLF checkout and archive reproduce; historical pins immutable.",
            "gap_classification": "SAR implementation/EOL policy defect (audit evidence); SPF normative clarification required for universal hashing rule.",
            "proposed_resolution": "Normative rule: all recorded SHA-256 values are hashes of raw committed git blob/archive bytes, never working-tree normalized text; all hashed paths must be covered by a byte-preserving policy (`* -text` or explicit path rules), and evidence must record git blob/tree hash separately from working bytes; clean LF/CRLF checkouts and git archive must reproduce gates. SPF already uses `* -text`; SAR must fix/regenerate evidence from committed bytes; no historical SPF evidence rewrite.",
            "alternatives": ["A (recommended): raw committed bytes policy + path-wide byte preservation and explicit archive verification.", "B: canonical LF normalization for all textual hashed files (changes byte provenance and historical hashes; not recommended)."],
            "recommended": "A",
            "owning_repo": "SPF normative clarification; SAR implementation", "owner_decision_needed": False,
            "breaking": "Clarification consistent with A-03/D-14; SAR evidence regeneration required.",
            "impacted_fields": ["all hashed artifact/evidence manifests", ".gitattributes", "archive/checkout verification"],
            "tests": ["clean LF checkout", "clean CRLF checkout", "git archive without .git", "blob/hash vs working bytes comparison", "path coverage audit"],
        },
        {
            "id": "F-09", "short": "Replay vs epoch precedence after epoch refresh",
            "observed_baseline": "SPF reference/SAR accept offer+cancel, refresh epoch to generation 4/revision 8, then exact replay of old accepted CANCEL returns DUPLICATE_NOOP (zero mutation) while new stale cancel is REFUSED STALE_VALIDITY_EPOCH_OR_REVISION_GENERATION.",
            "expected_per_clause": "D-02 exact replay DUPLICATE_NOOP vs C-04/C-05 stale messages remain refused/reissue under new epoch; no explicit precedence table.",
            "gap_classification": "Contradictory normative clauses (valid replay vs stale epoch) requiring owner decision.",
            "proposed_resolution": "Explicit precedence table: ingress/schema/route/authority/transaction binding -> exact replay check (accepted ID with identical canonical semantic fingerprint including original epoch returns DUPLICATE_NOOP with zero mutation) -> current epoch/locality checks -> terminal/state -> new mutation. Exact replay after refresh remains no-op (idempotent); modified payload/ID under old epoch or new message under stale epoch refused. No duplicate credit/reservation.",
            "alternatives": ["A (recommended): exact accepted replay recognized before stale-epoch refusal; DUPLICATE_NOOP zero mutation.", "B: strict epoch check before replay; old accepted exact IDs refused stale after refresh (breaks idempotent retry after refresh)."],
            "recommended": "A",
            "owning_repo": "SPF normative decision; SAR implementation", "owner_decision_needed": True,
            "breaking": "YES explicit semantic precedence table.",
            "impacted_fields": ["replay registry", "validity_epoch comparison", "DUPLICATE_NOOP vs STALE_* precedence", "all message types"],
            "tests": ["exact replay old offer/cancel/ack/reconcile after refresh", "modified replay after refresh", "new stale message refused", "no mutation/duplicate credit", "precedence matrix"],
        },
        {
            "id": "F-10", "short": "Measured savings inconsistency and credit equation",
            "observed_baseline": "SPF reference/SAR accept authoritative RECONCILE measured_release=1000, measured_new=800, measured_savings=9999; committed updates to 4800 but measured_credits_mb becomes 9999; norm does not require savings == release-new or define signed delta.",
            "expected_per_clause": "B-04/G-02 only authoritative measured source credits, truthful accounting; F-02 exact accounting; consistency equation/delta undefined.",
            "gap_classification": "Normative ambiguity/policy decision requiring owner decision.",
            "proposed_resolution": "Define accounting delta/savings equation explicitly. Recommended: for MEMORY/MB authoritative measured vector require measured_savings == measured_release - measured_new (signed net delta; if schema requires nonnegative, require measured_release >= measured_new or represent negative separately); contradiction refused atomically MEASURED_SAVINGS_INCONSISTENT with no credit/mutation. Never credit theoretical/estimated. Credited savings = validated delta or exact contract equation; preserve truthful actual >cap behavior.",
            "alternatives": ["A (recommended): enforce savings == release - new (signed equation; reject contradiction).", "B: derive savings = release - new and ignore/validate payload savings equality; same refusal on mismatch.", "C: treat measured_savings as independent authoritative observed credit even when inconsistent (requires explicit justification and caps/credit risk assessment)."],
            "recommended": "A",
            "owning_repo": "SPF normative decision + reference; SAR implementation", "owner_decision_needed": True,
            "breaking": "YES behavior/schema clarification (negative/signed savings domain and refusal code).",
            "impacted_fields": ["measured_release", "measured_new", "measured_savings", "committed_steady_mb", "measured_credits_mb", "credit_events", "details"],
            "tests": ["consistent delta pass", "inconsistent 9999 refused no mutation/credit", "negative delta boundary", "zero/equal", "authoritative overcap representable still truthful"],
        },
        {
            "id": "F-11", "short": "message_id namespace/lifetime/binding ambiguity",
            "observed_baseline": "SPF reference/SAR accept two offers with same message_id='same_msg' but distinct offer_id/transaction_id; message_id replay store overwritten by second; both offers registered.",
            "expected_per_clause": "D-01 IDs bind listed IDs plus owner/locality/epoch; D-02 exact replay by accepted message ID; D-13 notice_id namespace; message_id binding/namespace not explicitly defined.",
            "gap_classification": "Normative ambiguity/missing namespace rule requiring owner decision.",
            "proposed_resolution": "Make message_id a session-wide idempotency/conflict namespace across all message types: first accepted message_id binds canonical semantic fingerprint (including message_type/owner/epoch/locality/payload); exact repeat returns DUPLICATE_NOOP zero mutation; any changed payload/type/owner/epoch or reuse across namespaces is ID_CONFLICT_CHANGED_PAYLOAD refused no mutation, never overwrite registry; rejected IDs not consumed. Keep offer_id/transaction_id/notice_id/etc namespaces distinct as currently defined and cross-checked via binding rules.",
            "alternatives": ["A (recommended): global session-wide message_id idempotency/conflict namespace with immutable first binding.", "B: message_id namespaced per message_type (same ID allowed across types).", "C: message_id descriptive only (no replay semantics; weaker duplicate protection)."],
            "recommended": "A",
            "owning_repo": "SPF normative decision + reference; SAR implementation", "owner_decision_needed": True,
            "breaking": "YES new rejection/conflict semantics for duplicate message_id across messages.",
            "impacted_fields": ["message_id", "replay registry", "id_store/message_id", "all message types"],
            "tests": ["same message_id different type/owner/epoch/payload conflict", "exact replay no-op", "rejected ID not consumed", "registry not overwritten", "cross-namespace conflict matrix"],
        },
        {
            "id": "F-12", "short": "theoretical_cost non-MB/fractional descriptive reporting",
            "observed_baseline": "Schema permits theoretical_cost with CPU_TIME/GPU_TIME/WORK_UNITS/etc or fractional MEMORY value; SPF reference/SAR reconcile accepts schema-valid descriptive theoretical_cost and reports theoretical_cost_not_credited_mb=0, silently collapsing non-MB/fractional components to 0.",
            "expected_per_clause": "F-01 descriptive estimated/theoretical may carry other kinds but never credited/supported accounting; F-02 non-accounting fractional finite binary64; reporting semantics unspecified.",
            "gap_classification": "Normative ambiguity/coverage gap requiring owner decision (and result diagnostic shape).",
            "proposed_resolution": "Define theoretical_cost validation and reporting: schema-valid descriptive components are never credited; do not collapse to 0. Either (A) preserve/report a full non-credited descriptive list (kind/unit/status/value/credited=false/reason) and separate credited-only MEMORY/MB integer sum diagnostic; or (B) restrict theoretical_cost to MEMORY/MB integer values and refuse unsupported/fractional with typed error. Validate every theoretical_cost vector/component consistently; no credit/ledger mutation due to descriptive costs.",
            "alternatives": ["A (recommended): retain descriptive domain, return explicit structured non-credit diagnostics without silent zero (result schema/version change).", "B: restrict theoretical_cost to supported MEMORY/MB integer-valued entries; reject CPU_TIME/GPU_TIME/WORK_UNITS/fractional with typed UNSUPPORTED_DESCRIPTIVE_COST/FRACTIONAL_THEORETICAL_COST."],
            "recommended": "A",
            "owning_repo": "SPF normative decision + reference; SAR implementation", "owner_decision_needed": True,
            "breaking": "YES result schema/diagnostic behavior and/or accepted theoretical_cost domain.",
            "impacted_fields": ["theoretical_cost", "theoretical_cost_not_credited_mb", "credit_events", "RECONCILE result details"],
            "tests": ["CPU_TIME/GPU_TIME/WORK_UNITS descriptive", "fractional MEMORY/MB", "mixed vectors", "never credit/mutate", "schema/diagnostic exact preservation"],
        },
        {
            "id": "F-13", "short": "Terminal/replay diagnostic precedence and reason codes",
            "observed_baseline": "SPF reference/SAR reconcile after CANCELLED/EXPIRED/FAILED with new reconcile_id returns REFUSED RECONCILE_REQUIRES_ACK_APPLIED; E-02 expects ALREADY_TERMINAL / late-ACK terminal rejection; terminal preserved/no mutation.",
            "expected_per_clause": "E-02 terminal states immutable, new transitions refused ALREADY_TERMINAL / late ACK; D-02 exact replay; C-04 epoch; diagnostic precedence not fully ordered.",
            "gap_classification": "Low-severity semantic/diagnostic discrepancy + precedence ambiguity requiring owner decision with F-09 table.",
            "proposed_resolution": "Adopt explicit diagnostic precedence table (shared with F-09/F-06): schema -> route/authority -> binding -> replay exact/conflict -> epoch/locality -> terminal state -> transition-specific state guard -> accounting. For terminal offer, any new non-replay CANCEL/EXPIRE/ACK/RECONCILE returns ALREADY_TERMINAL (or late ACK specific code if retained) before ACK-applied check; exact replay returns DUPLICATE_NOOP; no mutation. Define reason-code precedence list.",
            "alternatives": ["A (recommended): explicit precedence table; terminal check yields ALREADY_TERMINAL for all new transitions, keeping specialized late-ACK code only if normative table says so.", "B: keep RECONCILE_REQUIRES_ACK_APPLIED for post-terminal reconcile and document exception (less consistent with E-02)."],
            "recommended": "A",
            "owning_repo": "SPF normative decision + reference; SAR implementation", "owner_decision_needed": True,
            "breaking": "YES reason-code/output behavior (no state change).",
            "impacted_fields": ["reason codes", "result lifecycle", "terminal transitions", "replay/epoch precedence"],
            "tests": ["all terminal states x cancel/expire/ack/reconcile new ID", "exact/modified replay", "epoch conflict", "no mutation/snapshot unchanged"],
        },
    ]
    # Compact audited D-01..D-14 matrix; historical observations from authoritative audit evidence.
    d_rows = [
        {"id": "D-01", "audit_baseline": "Legacy wire bypass accepted schema-invalid offer/reserve (reproduced by audit baseline probe).", "audit_v21_status": "PASS base / PARTIAL (F-06 malformed op exception, F-03 object size bypass).", "spf_gap": "F-03,F-06", "owner_decision": "F-06 decision; F-03 clarification", "owning_repo": "SPF normative/reference + SAR implementation"},
        {"id": "D-02", "audit_baseline": "Route/owner checks missing in baseline (audit reproduced).", "audit_v21_status": "PASS route/authority; offline trusted context limitation.", "spf_gap": "none blocking; precedence F-09/F-13", "owner_decision": "None beyond precedence decisions", "owning_repo": "SPF normative + SAR"},
        {"id": "D-03", "audit_baseline": "Stale epoch/locality accepted in baseline (audit reproduced).", "audit_v21_status": "PARTIAL/FAIL (F-04 declaration; F-05 refresh; F-09 replay-after-epoch).", "spf_gap": "F-04,F-05,F-09", "owner_decision": "F-04,F-05,F-09 decisions", "owning_repo": "SPF normative/reference + SAR implementation"},
        {"id": "D-04", "audit_baseline": "Locality content checks missing (audit reproduced).", "audit_v21_status": "PASS.", "spf_gap": "none", "owner_decision": "None", "owning_repo": "SPF reference + SAR"},
        {"id": "D-05", "audit_baseline": "Wrong transaction ACK/reconcile accepted/credited (audit reproduced).", "audit_v21_status": "PASS.", "spf_gap": "none", "owner_decision": "None", "owning_repo": "SPF reference + SAR"},
        {"id": "D-06", "audit_baseline": "Terminal lifecycle corruption allowed (audit reproduced).", "audit_v21_status": "PASS core / F-13 low reason-code nuance (no mutation).", "spf_gap": "F-13", "owner_decision": "F-13 precedence decision", "owning_repo": "SPF normative/reference + SAR"},
        {"id": "D-07", "audit_baseline": "Sticky overcommit after shrink/cancel (audit reproduced).", "audit_v21_status": "PASS formula / F-07 diagnostic clamp mismatch.", "spf_gap": "F-07", "owner_decision": "F-07 signed available decision", "owning_repo": "SPF normative/reference + SAR"},
        {"id": "D-08", "audit_baseline": "Over-cap truthful actual not represented safely (audit reproduced).", "audit_v21_status": "PARTIAL/FAIL (F-02 arithmetic overflow; F-07 clamp; F-10 savings; F-12 descriptive).", "spf_gap": "F-02,F-07,F-10,F-12", "owner_decision": "F-02,F-07,F-10,F-12 decisions", "owning_repo": "SPF normative/reference + SAR implementation"},
        {"id": "D-09", "audit_baseline": "Mandatory over-cap offer accepted instead of refused (audit reproduced).", "audit_v21_status": "PASS.", "spf_gap": "none", "owner_decision": "None", "owning_repo": "SPF reference + SAR"},
        {"id": "D-10", "audit_baseline": "Authority bypass / self-assigned roles (audit reproduced).", "audit_v21_status": "PASS; offline trusted sender limitation (runtime auth not claimed).", "spf_gap": "F-04 declaration authority validation", "owner_decision": "F-04", "owning_repo": "SPF normative/reference + SAR"},
        {"id": "D-11", "audit_baseline": "Parser/unicode/nonfinite/duplicate/depth defects (audit reproduced).", "audit_v21_status": "PARTIAL/FAIL (F-03 object size bypass; F-01 raw integral-float handling; F-05 schema-invalid refresh).", "spf_gap": "F-01,F-03,F-05", "owner_decision": "F-05 decision; F-01/F-03 clarification", "owning_repo": "SPF normative/reference + SAR implementation"},
        {"id": "D-12", "audit_baseline": "Precision loss/coercion around safe integer bounds (audit reproduced).", "audit_v21_status": "FAIL (F-01 created_at default 100; F-02 intermediate/credit overflow).", "spf_gap": "F-01,F-02,F-05", "owner_decision": "F-02 decision; F-01/F-05 clarification", "owning_repo": "SPF normative/reference + SAR implementation"},
        {"id": "D-13", "audit_baseline": "Notice/ID replay/conflict weaknesses (audit reproduced).", "audit_v21_status": "PARTIAL (F-11 message_id namespace/overwrite; F-09 replay-after-epoch).", "spf_gap": "F-09,F-11", "owner_decision": "F-09,F-11 decisions", "owning_repo": "SPF normative/reference + SAR implementation"},
        {"id": "D-14", "audit_baseline": "EOL/provenance reproducibility defect (audit reproduced on SAR; SPF .gitattributes * -text / pinned bytes check).", "audit_v21_status": "FAIL on SAR clean LF/archive gate (F-08); SPF v2.1 pinned files immutable.", "spf_gap": "F-08", "owner_decision": "Clarification only (no owner policy choice required); SAR fix required", "owning_repo": "SPF normative clarification + SAR implementation"},
    ]
    if len(f_rows) != 13 or len(d_rows) != 14:
        raise RuntimeError("register row count mismatch")
    return {
        "schema_version": "1.0",
        "gate": spec["gate"],
        "status": "DRAFT_BLOCKED_OWNER_DECISIONS",
        "published_normative_version": None,
        "new_pin": None,
        "new_tag": None,
        "note": "Draft handoff only; v2.1 remains immutable canonical set; no new version/schema/tag published because owner decisions are required.",
        "created_at_utc": now_utc(),
        "owner_decisions_required": [r["id"] for r in f_rows if r["owner_decision_needed"]],
        "f_findings": f_rows,
        "d_findings": d_rows,
    }


def spf_reference_probes() -> dict:
    bs = json.loads((ROOT / "Integration/SAR/v2.1/behavioral-scenarios.json").read_text(encoding="utf-8"))
    ctx = bs["scenarios"][0]["trusted_context"]
    fxroot = ROOT / "Integration/SAR/v2.1/fixtures"
    def fx(rel): return json.loads((fxroot / rel).read_text(encoding="utf-8"))
    senders = {
        "SPF_OWNER": {"owner_id": "spf_owner", "owner_role": "SPF", "trusted": True},
        "SPF_AUTHORITY": {"owner_id": "spf_authority", "owner_role": "SPF", "trusted": True},
        "SPF_APPLIER": {"owner_id": "spf_applier", "owner_role": "SPF", "trusted": True},
        "SPF_CONTRACT": {"owner_id": "spf_contract_authority", "owner_role": "SPF", "trusted": True},
        "SAR": {"owner_id": "sar_budget_authority", "owner_role": "SAR", "trusted": True},
    }
    offer = fx("positive/offer_optional_preload.json")
    ack = fx("positive/ack_applied_pending_reconcile.json")
    recm = fx("positive/reconcile_measured_once.json")
    decl = fx("positive/contract_declaration.json")
    cancel = fx("positive/cancel_optional.json")
    res = {}

    # F-01 created_at integral float
    m = ref.ContractSession(ctx)
    d = copy.deepcopy(offer); d.update({"offer_id": "o_f01", "transaction_id": "t_f01", "message_id": "m_f01", "created_at_ms": 250.0})
    r = m.apply_wire("submit_offer", d, senders["SPF_OWNER"])
    res["F-01"] = {"status": r.get("status"), "reason": r.get("reason"), "created_at_ms_out": (r.get("wire_output") or {}).get("created_at_ms")}

    # F-02 overflow reconcile
    def prep():
        mm = ref.ContractSession(ctx)
        mm.apply_wire("submit_offer", copy.deepcopy(offer), senders["SPF_OWNER"])
        mm.apply_local("reserve_offer", {"offer_id": offer["offer_id"]}, senders["SPF_AUTHORITY"])
        mm.apply_wire("submit_ack", copy.deepcopy(ack), senders["SPF_APPLIER"])
        return mm
    m = prep()
    rr = copy.deepcopy(recm)
    rr["measured_release"][0]["value"] = 0.0
    rr["measured_new"][0]["value"] = 9007199254740991.0
    rr["measured_savings"][0]["value"] = 0.0
    r = m.apply_wire("reconcile", rr, senders["SPF_AUTHORITY"])
    ls = m.ledger_state()
    res["F-02"] = {"status": r.get("status"), "reason": r.get("reason"),
                   "committed_steady_mb": ls.get("committed_steady_mb"), "peak_committed_observed_mb": ls.get("peak_committed_observed_mb"),
                   "max_safe_int": ref.MAX_SAFE_INT, "exceeds_safe_int": (ls.get("committed_steady_mb") or 0) > ref.MAX_SAFE_INT}

    # F-03 object size bypass
    big = copy.deepcopy(offer)
    big.update({"offer_id": "o_big", "transaction_id": "t_big", "message_id": "m_big"})
    big["physical_predicates"][0]["expression"] = "x" * 1100000
    m = ref.ContractSession(ctx)
    r_dict = m.apply_wire("submit_offer", big, senders["SPF_OWNER"])
    m2 = ref.ContractSession(ctx)
    r_bytes = m2.apply_wire("submit_offer", json.dumps(big, separators=(",", ":")).encode("utf-8"), senders["SPF_OWNER"])
    r_str = ref.ContractSession(ctx).apply_wire("submit_offer", json.dumps(big, separators=(",", ":")), senders["SPF_OWNER"])
    res["F-03"] = {"dict_status": r_dict.get("status"), "dict_reason": r_dict.get("reason"),
                   "bytes_status": r_bytes.get("status"), "bytes_reason": r_bytes.get("reason"),
                   "str_status": r_str.get("status"), "str_reason": r_str.get("reason"),
                   "dict_mutated_offer_present": "o_big" in m.offers}

    # F-04 declaration stale epoch/wrong locality
    m = ref.ContractSession(ctx)
    dd = copy.deepcopy(decl); dd["validity_epoch"]["state_revision"] = 6; dd["locality"]["world_id"] = "other_world"
    r = m.apply_wire("declare_contract", dd, senders["SPF_CONTRACT"])
    res["F-04"] = {"status": r.get("status"), "reason": r.get("reason"),
                   "positive_fixture_decl_scope": decl["locality"]["scope"],
                   "trusted_expected_locality_scope": ctx["expected_locality"]["scope"]}

    # F-05 refresh invalid schema
    m = ref.ContractSession(ctx)
    ne = copy.deepcopy(offer["validity_epoch"]); ne.update({"generation": 4, "state_revision": 8}); ne["extra"] = "x"
    r = m.apply_local("refresh_epoch", {"new_epoch": ne}, senders["SPF_AUTHORITY"])
    res["F-05"] = {"status": r.get("status"), "reason": r.get("reason"),
                   "stored_has_extra": "extra" in m.ledger_state().get("expected_epoch", {}),
                   "stored_generation": m.ledger_state().get("expected_epoch", {}).get("generation")}

    # F-06 malformed operations
    m = ref.ContractSession(ctx)
    malformed = {}
    for label, op in (("empty", ""), ("none", None), ("list", []), ("dict", {})):
        try:
            rr0 = m.apply_wire(op, copy.deepcopy(offer), senders["SPF_OWNER"])
            malformed[label] = {"status": rr0.get("status"), "reason": rr0.get("reason")}
        except Exception as exc:
            malformed[label] = {"exception": f"{type(exc).__name__}: {exc}"}
    res["F-06"] = malformed

    # F-07 available clamp
    m = prep()
    rr = copy.deepcopy(recm); rr["measured_release"][0]["value"] = 0.0; rr["measured_new"][0]["value"] = 2000.0; rr["measured_savings"][0]["value"] = 0.0
    r = m.apply_wire("reconcile", rr, senders["SPF_AUTHORITY"])
    ls = m.ledger_state()
    expected_available = (ls.get("cap_mb") or 0) - (ls.get("committed_steady_mb") or 0) - (ls.get("pending_reserved_total_mb") or 0)
    res["F-07"] = {"status": r.get("status"), "reason": r.get("reason"),
                   "committed_steady_mb": ls.get("committed_steady_mb"), "cap_mb": ls.get("cap_mb"),
                   "pending_reserved_total_mb": ls.get("pending_reserved_total_mb"),
                   "available_mb_reported": ls.get("available_mb"), "formula_expected": expected_available,
                   "overcommitted": ls.get("overcommitted")}

    # F-09 replay after epoch refresh
    m = ref.ContractSession(ctx)
    m.apply_wire("submit_offer", copy.deepcopy(offer), senders["SPF_OWNER"])
    m.apply_wire("cancel_offer", copy.deepcopy(cancel), senders["SPF_OWNER"])
    ne = copy.deepcopy(offer["validity_epoch"]); ne["generation"] = 4; ne["state_revision"] = 8
    m.apply_local("refresh_epoch", {"new_epoch": ne}, senders["SPF_AUTHORITY"])
    r_replay = m.apply_wire("cancel_offer", copy.deepcopy(cancel), senders["SPF_OWNER"])
    c2 = copy.deepcopy(cancel); c2["cancel_id"] = "cancel_new"; c2["message_id"] = "msg_cancel_new"
    r_stale = m.apply_wire("cancel_offer", c2, senders["SPF_OWNER"])
    res["F-09"] = {"replay_old_cancel_status": r_replay.get("status"), "replay_reason": r_replay.get("reason"),
                   "new_stale_cancel_status": r_stale.get("status"), "new_stale_reason": r_stale.get("reason")}

    # F-10 savings inconsistency
    m = prep()
    rr = copy.deepcopy(recm); rr["measured_release"][0]["value"] = 1000.0; rr["measured_new"][0]["value"] = 800.0; rr["measured_savings"][0]["value"] = 9999.0
    r = m.apply_wire("reconcile", rr, senders["SPF_AUTHORITY"])
    ls = m.ledger_state()
    res["F-10"] = {"status": r.get("status"), "reason": r.get("reason"),
                   "measured_credits_mb": ls.get("measured_credits_mb"), "committed_steady_mb": ls.get("committed_steady_mb"),
                   "release_minus_new": 200.0}

    # F-11 duplicate message_id distinct offers
    m = ref.ContractSession(ctx)
    o1 = copy.deepcopy(offer); o1["message_id"] = "same_msg"
    r1 = m.apply_wire("submit_offer", o1, senders["SPF_OWNER"])
    o2 = copy.deepcopy(offer); o2.update({"offer_id": "offer_B", "transaction_id": "txn_B", "message_id": "same_msg"})
    r2 = m.apply_wire("submit_offer", o2, senders["SPF_OWNER"])
    res["F-11"] = {"first_status": r1.get("status"), "second_status": r2.get("status"),
                   "offers_registered": sorted(m.offers.keys()),
                   "message_id_store_keys": sorted(m.id_store.get("message_id", {}).keys())}

    # F-12 theoretical_cost non-MB/fractional descriptive
    m = prep()
    rr = copy.deepcopy(recm)
    rr["theoretical_cost"] = [{"kind": "CPU_TIME", "unit": "ms", "status": "SYNTHETIC_ESTIMATE", "value": 250.5,
                               "confidence": 0.4, "sample_age_s": None, "environment": "STANDALONE", "measurement_source": "synthetic_model"}]
    rr["measured_release"][0]["value"] = 0.0; rr["measured_new"][0]["value"] = 0.0; rr["measured_savings"][0]["value"] = 0.0
    r = m.apply_wire("reconcile", rr, senders["SPF_AUTHORITY"])
    ls = m.ledger_state()
    res["F-12"] = {"status": r.get("status"), "reason": r.get("reason"),
                   "theoretical_cost_not_credited_mb": (ls.get("credit_events") or [{}])[-1].get("theoretical_cost_not_credited_mb"),
                   "theoretical_cost_input": rr["theoretical_cost"]}

    # F-13 reconcile after canceled terminal
    m = ref.ContractSession(ctx)
    m.apply_wire("submit_offer", copy.deepcopy(offer), senders["SPF_OWNER"])
    m.apply_wire("cancel_offer", copy.deepcopy(cancel), senders["SPF_OWNER"])
    rr = copy.deepcopy(recm); rr["reconcile_id"] = "rec_new"; rr["message_id"] = "msg_rec_new"
    r = m.apply_wire("reconcile", rr, senders["SPF_AUTHORITY"])
    res["F-13"] = {"status": r.get("status"), "reason": r.get("reason"),
                   "offer_state": m.offers[offer["offer_id"]]["state"]}
    return res


def verify_legacy_v1_defect() -> dict:
    import jsonschema
    schema = json.loads((ROOT / "Integration/SAR/spf-sar-interface.schema.json").read_text(encoding="utf-8"))
    fixture = json.loads((ROOT / "Integration/SAR/spf-sar-interface.fixture.json").read_text(encoding="utf-8"))
    v = jsonschema.Draft202012Validator(schema)
    errs = sorted(v.iter_errors(fixture), key=lambda e: list(e.path))
    return {"jsonschema_version": jsonschema.__version__, "error_count": len(errs),
            "errors": [{"path": list(e.absolute_path), "message": e.message} for e in errs],
            "matches_historical_two_errors": len(errs) == 2}


def verify_audit_manifest() -> dict:
    manifest = AUDIT_ROOT / "manifest.sha256"
    if not manifest.is_file():
        return {"status": "BLOCKED_EVIDENCE", "reason": "audit manifest.sha256 missing"}
    entries = []
    ok = True
    for line in manifest.read_text(encoding="utf-8").splitlines():
        if not line.strip():
            continue
        expected, rel = line.split(None, 1)
        rel = rel.strip()
        p = AUDIT_ROOT / rel
        actual = sha256_file(p) if p.is_file() else None
        match = actual == expected
        ok = ok and match
        entries.append({"path": rel, "expected": expected, "actual": actual, "match": match})
    return {"status": "VERIFIED" if ok else "BLOCKED_EVIDENCE", "manifest_sha256": sha256_file(manifest),
            "entry_count": len(entries), "all_match": ok,
            "mismatches": [e for e in entries if not e["match"]][:10]}


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default=str(EVIDENCE_PATH))
    args = parser.parse_args()
    spec = json.loads(SPEC_PATH.read_text(encoding="utf-8"))
    head = subprocess.check_output(["git", "-C", str(ROOT), "rev-parse", "HEAD"], text=True).strip()
    branch = subprocess.check_output(["git", "-C", str(ROOT), "rev-parse", "--abbrev-ref", "HEAD"], text=True).strip()
    status = subprocess.check_output(["git", "-C", str(ROOT), "status", "--porcelain"], text=True).splitlines()
    tag_commit = subprocess.check_output(["git", "-C", str(ROOT), "rev-parse", "spf-sar-contract-v2.1^{commit}"], text=True).strip()
    anc = subprocess.run(["git", "-C", str(ROOT), "merge-base", "--is-ancestor", spec["baseline"]["required_ancestor"], "HEAD"], capture_output=True).returncode == 0
    baseline_ok = head == spec["baseline"]["expected_baseline_commit"]
    pinned_blobs = {}
    for rel, expected in spec["immutable_inputs"].items():
        current = sha256_file(ROOT / rel)
        pinned = sha256_bytes(git_bytes(f"{spec['baseline']['historical_contract_pin']}:{rel}"))
        pinned_blobs[rel] = {"current_sha256": current, "pinned_blob_sha256": pinned, "expected": expected,
                             "all_match": current == expected == pinned}
    spec_hash = sha256_file(SPEC_PATH)
    spec_self = json.loads(SPEC_PATH.read_text(encoding="utf-8"))
    audit_man = verify_audit_manifest()
    audit_findings_path = AUDIT_ROOT / "evidence/audit-findings.json"
    audit_findings = json.loads(audit_findings_path.read_text(encoding="utf-8")) if audit_findings_path.exists() else {}
    audit_cases_path = AUDIT_ROOT / "evidence/minimal-cases.json"
    audit_cases = json.loads(audit_cases_path.read_text(encoding="utf-8")) if audit_cases_path.exists() else {}
    audit_hashes = {
        "report": sha256_file(AUDIT_ROOT / "SAR-SPF-INDEPENDENT-REAUDIT-1.md") if (AUDIT_ROOT / "SAR-SPF-INDEPENDENT-REAUDIT-1.md").is_file() else None,
        "findings": sha256_file(audit_findings_path) if audit_findings_path.is_file() else None,
        "minimal_cases": sha256_file(audit_cases_path) if audit_cases_path.is_file() else None,
    }
    register = build_decision_register(spec)
    probes = spf_reference_probes()
    legacy_v1 = verify_legacy_v1_defect()
    checks = {
        "spec_predeclared_before_code": spec_self.get("created_before_implementation") is True and spec_self.get("change_log") == [],
        "baseline_commit_exact": baseline_ok,
        "required_ancestor": anc,
        "historical_pin_tag_unchanged": tag_commit == spec["baseline"]["historical_contract_pin"],
        "audit_manifest_all_match": audit_man.get("status") == "VERIFIED" and bool(audit_man.get("all_match")),
        "audit_report_findings_cases_hashes_match_spec": (
            audit_hashes["report"] == spec["baseline"]["audit_report_sha256"]
            and audit_hashes["findings"] == spec["baseline"]["audit_findings_sha256"]
            and audit_hashes["minimal_cases"] == spec["baseline"]["audit_minimal_cases_sha256"]
            and audit_man.get("manifest_sha256") == spec["baseline"]["audit_manifest_sha256"]),
        "immutable_v21_and_reference_blobs_match_pin": all(v["all_match"] for v in pinned_blobs.values()),
        "legacy_v1_two_errors_reproduced": legacy_v1["matches_historical_two_errors"],
        "spf_reference_reproduces_F01": probes["F-01"]["status"] == "ACCEPTED" and probes["F-01"]["created_at_ms_out"] == 100,
        "spf_reference_reproduces_F02": probes["F-02"]["status"] == "ACCEPTED_OVERCOMMITTED_TRUTHFUL" and probes["F-02"]["exceeds_safe_int"] is True,
        "spf_reference_reproduces_F03": probes["F-03"]["dict_status"] == "ACCEPTED" and probes["F-03"]["bytes_status"] == "REFUSED" and probes["F-03"]["dict_mutated_offer_present"] is True,
        "spf_reference_reproduces_F04": probes["F-04"]["status"] == "ACCEPTED",
        "spf_reference_reproduces_F05": probes["F-05"]["status"] == "ACCEPTED" and probes["F-05"]["stored_has_extra"] is True,
        "spf_reference_reproduces_F06": any("exception" in probes["F-06"][k] for k in ("empty", "none", "list", "dict")),
        "spf_reference_reproduces_F07": probes["F-07"]["available_mb_reported"] == 0 and probes["F-07"]["formula_expected"] < 0,
        "spf_reference_reproduces_F09": probes["F-09"]["replay_old_cancel_status"] == "DUPLICATE_NOOP" and probes["F-09"]["new_stale_cancel_status"] == "REFUSED",
        "spf_reference_reproduces_F10": probes["F-10"]["status"] == "ACCEPTED" and probes["F-10"]["measured_credits_mb"] == 9999,
        "spf_reference_reproduces_F11": probes["F-11"]["first_status"] == "ACCEPTED" and probes["F-11"]["second_status"] == "ACCEPTED",
        "spf_reference_reproduces_F12": probes["F-12"]["status"] == "ACCEPTED" and probes["F-12"]["theoretical_cost_not_credited_mb"] == 0,
        "spf_reference_reproduces_F13": probes["F-13"]["status"] == "REFUSED" and probes["F-13"]["reason"] == "RECONCILE_REQUIRES_ACK_APPLIED",
        "register_complete_counts": len(register["f_findings"]) == 13 and len(register["d_findings"]) == 14,
        "owner_decisions_required_nonempty": len(register["owner_decisions_required"]) > 0,
        "spf_gitattributes_byte_preserving": (ROOT / ".gitattributes").read_text(encoding="utf-8").strip() == "* -text",
        "no_normative_v21_mutation": all(v["all_match"] for v in pinned_blobs.values()),
    }
    # ensure no new v2.2 / changed canonical files are created by this gate
    no_new_canon = not (ROOT / "Integration/SAR/spf-sar-contract.v2.2.schema.json").exists() and not (ROOT / "Integration/SAR/spf-sar-semantic-spec.v2.2.json").exists()
    checks["no_v22_published"] = no_new_canon
    status_value = "BLOCKED_OWNER_DECISION" if all(checks.values()) else "BLOCKED_VERIFICATION_FAILED"
    register["status"] = status_value
    register["owner_decisions_required"] = [r["id"] for r in register["f_findings"] if r["owner_decision_needed"]]
    register["predeclared_spec_sha256"] = spec_hash
    REGISTER_PATH.parent.mkdir(parents=True, exist_ok=True)
    REGISTER_PATH.write_text(json.dumps(register, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    evidence = {
        "gate": spec["gate"],
        "generated_at_utc": now_utc(),
        "status": status_value,
        "classification": spec["classification"],
        "baseline": {
            "head_actual": head, "branch": branch, "worktree_entries_before": status,
            "expected_baseline": spec["baseline"]["expected_baseline_commit"], "baseline_exact": baseline_ok,
            "required_ancestor": spec["baseline"]["required_ancestor"], "required_ancestor_is_ancestor": anc,
            "historical_pin_expected": spec["baseline"]["historical_contract_pin"],
            "historical_pin_tag_commit": tag_commit, "historical_pin_unchanged": tag_commit == spec["baseline"]["historical_contract_pin"],
        },
        "predeclared_spec": {"path": "Data/Reference/sar_contract_normative_remediation_spec.json", "sha256": spec_hash,
                             "created_before_implementation": spec_self.get("created_before_implementation"),
                             "change_log": spec_self.get("change_log")},
        "audit_inputs": {
            "root": str(AUDIT_ROOT).replace("\\", "/"),
            "manifest_verification": {k: v for k, v in audit_man.items() if k != "entries"},
            "artifact_hashes": audit_hashes,
            "findings_sha256_in_spec_match": audit_hashes["findings"] == spec["baseline"]["audit_findings_sha256"],
            "report_parsed_findings_ids": [f.get("id") for f in audit_findings.get("confirmed_findings", [])] + [a.get("id") for a in audit_findings.get("ambiguities_coverage_gaps", [])],
            "minimal_cases_count": len(audit_cases.get("cases", [])),
        },
        "immutable_artifacts": pinned_blobs,
        "historical_legacy_v1_reproduction": legacy_v1,
        "spf_reference_reproduction": {
            "reference_blob": "Core/python/spf/sar_contract_v21.py",
            "reference_sha256": sha256_file(ROOT / "Core/python/spf/sar_contract_v21.py"),
            "pinned_at_4333410": sha256_bytes(git_bytes("433341086bc3736dafd903958c085bda9c60a774:Core/python/spf/sar_contract_v21.py")),
            "source": "current SPF v2.1 reference (blob identical to pinned 4333410); not SAR execution",
            "observations": probes,
            "scope_note": "SPF reference reproduction only. F-08 is SAR evidence EOL defect confirmed from audit evidence; SPF byte-preserving .gitattributes and pinned blob hashes checked, not claimed as SPF defect.",
        },
        "decision_register": {
            "path": "Integration/SAR/spf-sar-normative-decision-register-2.json",
            "sha256": sha256_file(REGISTER_PATH),
            "status": status_value,
            "owner_decisions_required": register["owner_decisions_required"],
            "f_count": len(register["f_findings"]), "d_count": len(register["d_findings"]),
            "published_normative_version": None,
        },
        "owner_decision_handoff": {
            "status": "OWNER_DECISIONS_REQUIRED_BEFORE_NORMATIVE_PUBLICATION",
            "new_spf_pin": None,
            "new_spf_tag": None,
            "new_normative_version": None,
            "why_blocked": "Contradictory/missing/policy-changing semantics in F-02 (overflow latch/refusal), F-04 (declaration locality authority conflict with positive fixture), F-05 (monotonic refresh rule), F-06 (malformed diagnostic shape/precedence), F-07 (signed available vs clamp/allocatable), F-09 (replay vs epoch precedence), F-10 (savings equation/credit), F-11 (message_id namespace), F-12 (theoretical_cost reporting), F-13 (terminal/reason precedence). Per task rule, stop A before normative publication; no new pin/tag/version.",
            "minimal_alternatives_and_recommendations_in_register": True,
        },
        "preserved_statuses": {
            "SAR_SCHEMA_MATCH": False, "SAR_migration": "PARTIAL", "runtime_integration": False,
            "actuator_grant": "NONE_IN_THIS_GATE", "automatic_actuator": False,
            "PRODUCTION_INTEGRATION": "NOT_STARTED_OFF", "PRODUCTION_SPH_STEPPING": "OFF",
            "MIXED_RESOLUTION_SUPPORT": "MIXED_RESOLUTION_UNSUPPORTED", "PHYSICAL_CUTTING_LAW": "NOT_MODELED",
            "UE_SPEEDUP": "NOT_MEASURED", "GENERAL_MESH_BACKEND": "EXPERIMENTAL",
        },
        "checks": checks,
        "checks_failed": [k for k, v in checks.items() if not v],
        "commands_executed": [
            {"step": "audit_manifest_verify", "path": "manifest.sha256", "entries": audit_man.get("entry_count")},
            {"step": "spf_reference_reproduction", "module": "Core/python/spf/sar_contract_v21.py"},
            {"step": "historical_v1_jsonschema_reproduction", "errors": legacy_v1["error_count"]},
        ],
        "no_normative_publication": True,
        "new_spf_pin": None,
        "new_spf_tag": None,
        "note": "Gate A intentionally BLOCKED_OWNER_DECISION pending owner resolution of normative decisions; no v2.2 schema/spec/reference/fixtures published, no tag created. SAR implementation/independent re-audit remain separate gates.",
    }
    # save current register sha and spec in evidence after writing register; no cyc self hash
    Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    Path(args.out).write_text(json.dumps(evidence, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps({"status": status_value, "owner_decisions_required": register["owner_decisions_required"],
                      "checks_failed": evidence["checks_failed"], "audit_manifest": audit_man.get("status"),
                      "f_count": len(register["f_findings"]), "d_count": len(register["d_findings"])}, indent=2))
    return 0 if all(checks.values()) else 1


if __name__ == "__main__":
    raise SystemExit(main())
