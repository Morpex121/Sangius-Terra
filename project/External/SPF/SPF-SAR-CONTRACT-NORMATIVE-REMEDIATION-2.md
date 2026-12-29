# SPF-SAR-CONTRACT-NORMATIVE-REMEDIATION-2

**Verdict: `BLOCKED_OWNER_DECISION`** — normative publication stopped before publication/tag per predeclared rule.
No new SPF compatibility pin or tag was created. `NEW_SPF_PIN=null`, `NEW_SPF_TAG=null`, canonical v2.1 remains immutable.
Preserved: `SAR_SCHEMA_MATCH=false`, `SAR_migration=PARTIAL`, `runtime_integration=false`, `actuator_grant=NONE_IN_THIS_GATE`, `automatic_actuator=false`.

## 1. Preflight and authoritative audit provenance

- SPF baseline/HEAD at gate start: `1ab0891f5d283de2558ee5433e92333a82b0bde7` on `master`, clean tree; ancestor `6cdaaf00b3ebff4ad679827f9bc5189fed02880d` verified.
- Historical contract pin: `433341086bc3736dafd903958c085bda9c60a774` / tag `spf-sar-contract-v2.1`; unchanged. v2 pin `68edae4ad49508b4877595a1544a983bade03a01`; reference/core specs hashes `de0cb1f7...` / `951b8282...` unchanged.
- Predeclared spec: `Data/Reference/sar_contract_normative_remediation_spec.json`, SHA-256 `26e5a2e3a831e9550a9b6f912ee7250d94765dc44b48b0580ec6c52eb958e98d`, `created_before_implementation=true`, `change_log=[]`.
- Authoritative re-audit inputs at `C:/Users/Hasee/AppData/Local/Temp/opencode/reaudit-v21-1/`:
  - `manifest.sha256` SHA-256 `dc949b1f65fd2cdaf89b13ae8ac41caf893b30a5513efd5298ddfc446075a53d`; **all manifest entries verified OK**.
  - `SAR-SPF-INDEPENDENT-REAUDIT-1.md` `b1628172...`; `evidence/audit-findings.json` `e6bdfed5...`; `evidence/minimal-cases.json` `9b4308bc...`.
  - Audited SAR target `20b3162ca1ce0ee64bca16523cc376f42d8fab24`, baseline `e08ef546598be8f220457fa54bff06a95493d32f` (read from audit artifacts, not live SAR HEAD; SAR was not modified).
- SPF v2.1 immutable artifacts (schema `880c6fa2...`, result `f5ea5b90...`, semantic spec `4421c676...`, fixture manifest `90615430...`, scenarios `a99df553...`, trace matrix `0981ca4e...`, migration packet `7861b528...`) and `Core/python/spf/sar_contract_v21.py` (`ecefae53...`) current bytes equal pinned `4333410` git blobs. SPF `.gitattributes` is `* -text` (byte-preserving). No v2.2 schema/spec/fixture/reference was published.

## 2. Reproduction summary (SPF-side only; SAR-only attributed to audit)

SPF reference behavior was reproduced directly on current `sar_contract_v21.py` (blob identical to pinned `4333410`), using pinned fixtures/trusted context; historical legacy v1 fixture defect reproduced with real `jsonschema` (2 errors). SAR executable behavior is not claimed as SPF reproduction.

| Finding | SPF-side observation | Classification |
|---|---|---|
| F-01 | `created_at_ms=250.0` OFFER ACCEPTED, DECISION output `created_at_ms=100` | SPF reference defect; consistent-fix clarification recommended (no owner semantic change if integral-safe normalized) |
| F-02 | reconcile with `measured_new=9007199254740991` -> committed/peak `9007199254745991 > MAX_SAFE_INT` ACCEPTED | SPF/SAR arithmetic defect + **owner policy decision** on unrepresentable authoritative actual/latch |
| F-03 | 1.1M-char dict OFFER ACCEPTED/mutated; bytes/str same content REFUSED `MAX_DOCUMENT_BYTES_EXCEEDED` | SPF reference defect + canonical object-ingress clarification |
| F-04 | stale epoch/wrong-world CONTRACT_DECLARATION ACCEPTED; positive fixture declares WORLD while trusted expected locality is REGION | SPF reference defect + **owner decision** on declaration locality authority/conflict |
| F-05 | refresh epoch with extra field/generation accepted and stored in `expected_epoch` | SPF reference defect + **owner decision** on monotonic refresh rule |
| F-06 | malformed operation `''` raises `RuntimeError` (result schema), list/dict raise `TypeError` | **owner decision** on schema-valid diagnostic envelope/precedence |
| F-07 | truthful overcap 7000/6144 reports `available_mb=0`, formula `-856` | **owner decision** signed available vs clamp/allocatable field semantics |
| F-08 | SAR evidence EOL mismatch confirmed from audit (clean LF/archive gate BLOCKED, CRLF PASS); SPF `.gitattributes * -text` and pinned bytes checked | SAR implementation defect; SPF byte-hash policy clarification (no owner policy choice required) |
| F-09 | after epoch refresh, exact old CANCEL replay `DUPLICATE_NOOP`; new stale cancel `REFUSED STALE_...` | Contradiction D-02 vs C-04/C-05 -> **owner decision** precedence |
| F-10 | release=1000, new=800, savings=9999 ACCEPTED; committed 4800, credits 9999 | **owner decision** savings equation/signed delta and contradiction policy |
| F-11 | two accepted offers with same `message_id` distinct offer/transaction; message_id store overwritten | **owner decision** message_id namespace/lifetime/binding |
| F-12 | schema-valid CPU_TIME/fractional theoretical_cost accepted, diagnostic collapses to `theoretical_cost_not_credited_mb=0` | **owner decision** descriptive theoretical_cost reporting/domain |
| F-13 | reconcile after CANCELLED returns `RECONCILE_REQUIRES_ACK_APPLIED` vs E-02 `ALREADY_TERMINAL` | **owner decision** diagnostic/terminal precedence (with F-09/F-06) |

## 3. Normative decision register (draft handoff, not published)

Full machine-readable register: `Integration/SAR/spf-sar-normative-decision-register-2.json` (SHA-256 in evidence), status `DRAFT_BLOCKED_OWNER_DECISIONS`, includes all 13 F rows with observed baseline, expected clause, gap classification, proposed resolution, minimal alternatives + recommended decision, owning repo, impacted fields, required tests/negative controls, breaking flag; and all 14 D rows (D-01..D-14) mapping audited baseline defects, v2.1 re-audit result, SPF gaps and ownership.

### Owner decisions required before any normative publication (10 items)

1. **F-02** — reject atomic overflow `REFUSED ACCOUNTING_OVERFLOW` before mutation (recommended, no latch) vs durable explicit `ACCOUNTING_UNRESOLVED_OVERFLOW` safety latch with allocation/credit/recovery effects. Must preserve truthful representable authoritative over-cap behavior; define unrepresentable actual diagnostic.
2. **F-04** — CONTRACT_DECLARATION locality authority: recommended contract-domain declaration rule (strict epoch + world/CS/representation match; scope WORLD/REGION with consistency; no body locality requirement) vs strict equality with trusted locality and fixture change. Canonical positive fixture currently WORLD vs trusted REGION makes naive equality contradictory.
3. **F-05** — refresh_epoch monotonic rule: both generation and state_revision strictly increase (recommended) vs lexicographic pair strictly greater (generation increase may reset revision) vs non-decreasing with at least one strict. Schema validation of validityEpoch and no obligation loss are non-negotiable.
4. **F-06** — malformed operation/envelope structured refusal shape: fixed sanitized operation token + schema-valid result (recommended) vs dedicated diagnostic envelope; define exact precedence (parse -> op -> envelope/route -> schema -> authority -> epoch/locality -> replay/terminal).
5. **F-07** — signed exact `available_mb = cap - committed - pending` (can be negative) + optional `allocatable_mb = max(0, available)` recommended vs clamped `available_mb` + explicit overshoot field. Define pending/peak/release/overcommit recomputation and prohibitions.
6. **F-09** — replay vs epoch precedence after refresh: exact accepted replay recognized before stale-epoch refusal -> `DUPLICATE_NOOP` zero mutation (recommended, preserves idempotency) vs epoch check first refusing old exact replay. Add explicit state/result precedence table.
7. **F-10** — measured savings equation: enforce `measured_savings == measured_release - measured_new` (signed delta; refuse contradiction `MEASURED_SAVINGS_INCONSISTENT` atomically) recommended vs derived savings with validation vs independent observed credit. Define negative-delta domain and credit behavior; theoretical/estimated never credited.
8. **F-11** — message_id namespace: session-wide idempotency/conflict namespace with immutable first binding and never-overwritten registry (recommended) vs per-message-type namespace vs descriptive-only. Define exact replay/modified conflict across type/owner/epoch and rejected-ID non-consumption.
9. **F-12** — theoretical_cost non-MB/fractional: retain descriptive domain with explicit structured non-credit reporting, never silently zero (recommended) vs restrict to MEMORY/MB integer-valued entries and typed refusal for CPU/GPU/IO/WORK_UNITS/fractional. No credit ever.
10. **F-13** — terminal/replay diagnostic precedence: explicit precedence table making new transitions on any terminal return `ALREADY_TERMINAL` (with specific late-ACK code only if table says) recommended vs retaining `RECONCILE_REQUIRES_ACK_APPLIED` exception; no mutation in all cases.

No-owner-decision items (clear defects/clarifications consistent with existing v2.1 clauses): **F-01** (normalize integral safe numbers to exact int, no silent 100 default; reject fractional/out-of-range), **F-03** (apply same canonical UTF-8 JSON byte/depth/type validation to object/dict ingress; no bypass), **F-08** (raw committed blob/archive byte hash policy; SAR must adopt byte-preserving path coverage and regenerate evidence; SPF already `* -text`). These fixes are NOT published yet because normative publication of a coherent next version must wait for all owner decisions.

## 4. Why A stops here

Per task rule, contradictory/missing/policy-changing semantics require minimal alternatives + recommendation, then **stop A before normative publication until owner resolves**. Ten decisions above affect wire semantics, state/result schemas, refusal codes, fixtures/scenarios, migration packet and potentially canonical positive fixtures. Implementing them unilaterally would let implementation choose normative semantics. Therefore:
- No v2.2 schema, semantic spec, reference state machine, fixtures, scenarios, migration packet or tag was published.
- No new compatibility pin exists. SAR must continue to treat `spf-sar-contract-v2.1` / `4333410` as current immutable pin, noting remediation-2 is blocked pending owner decisions.
- Historical v1/v2/v2.1 artifacts and tests remain immutable; legacy v1 two-error defect reproduced.

## 5. Handoff / next action

- Owner must resolve the 10 decisions (recommended options available in register). After resolution, a separate authorized normative publication gate should implement chosen semantics in an additive version (version number/tag not assumed here), validate real jsonschema schemas/fixtures, full F/D/clause trace, migration packet, clean LF/CRLF checkout/archive and independent re-audit. SAR implementation/adaptation remains SAR-owned.
- Evidence: `Evidence/sar-contract-normative-remediation-2.json`; spec: `Data/Reference/sar_contract_normative_remediation_spec.json`; register: `Integration/SAR/spf-sar-normative-decision-register-2.json`; runner: `Tools/run_sar_contract_normative_remediation_gate.py`.
- Gate B (`SPF-MATTER-SEPARATION-BACKEND-HOMOGENEOUS-ADOPTION-1`) proceeds separately under its own predeclared spec/commit, explicitly marking dependency A blocked; no v2.1 files or partial normative edits leak into B.
