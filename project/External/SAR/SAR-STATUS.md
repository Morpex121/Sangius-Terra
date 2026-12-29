# SAR-STATUS — SAR-SPF-AUDIT-REMEDIATION-1 (2026-12-16)

Current gate: **SAR-SPF-AUDIT-REMEDIATION-1** (SAR implementation subgate of owner corrective effort after independent audit `SAR-SPF-INDEPENDENT-AUDIT-1` BLOCKED).
Local status: **`SAR_REMEDIATION_VERIFIED_LOCAL`** (self-executed; NOT independent acceptance).
Flags: **`SAR_SCHEMA_MATCH=false`** (not claimed), `runtime_integration=false`, `actuator_grant=NONE_IN_THIS_GATE`, `automatic_actuator=false`.
Scope: contract-only, deterministic sequential single-threaded in-process, **MEMORY/MB accounting only**; no UE run, no runtime bridge, no physics/actuator.

## Pins / preflight / isolation

- SPF canonical pin: **`433341086bc3736dafd903958c085bda9c60a774`**, tag `spf-sar-contract-v2.1` independently resolved to exact commit (`tag^{commit}` == pin); all vendored bytes read only via `git show <pin>:<path>`. Old SPF pin `68edae4ad49508b4877595a1544a983bade03a01` retained for immutable v2.0/legacy bytes.
- SAR audited target: `e08ef546598be8f220457fa54bff06a95493d32f`; preflight ancestor `f822eda663edc728846c8dfdcb0d162921fb3ad4`; original baseline `bbed321a4012885e7138f7a50497f9ff4a917856`; ancestry verified read-only.
- SPF and Game read-only/unmodified by SAR; no UE run. Cross-repo audit: `Evidence/spf-adapter-v21-cross-repo.json`.
- Baseline BEFORE from isolated byte-copy of clean audited target (rebuilt from scratch): C++ 23/23 PASS, Python 39/39 OK; original audit D-01..D-14 reproduced with full ledger (`Evidence/spf-adapter-v21-baseline.json`, `Evidence/spf-adapter-v21-baseline-probes.json`).

## What changed

- Canonical **SPF-SAR-2.1** snapshot vendored byte-for-byte under `Data/SPFContract/v2.1/` (61 entries, pinned provenance manifest; schema `880c6fa2...`, result schema `f5ea5b90...`, semantic spec 30 clauses, 50 fixtures, 24 scenarios, trace matrix, migration packet `7861b528...`, interface/hardening docs). Legacy v1.0 / v2.0 snapshots retained immutable; historical SAR git-blob defect `c458...` vs `3de6...` recorded and fixed by byte-preserving `.gitattributes` (`Data/SPFContract/** -text, Reference/** -text and HistoricalResearch/** -text`).
- **Audit remediation implemented independently in Python** (`Core/python/sar/spf_contract_v21.py`, `spf_contract_v21_checks.py`), consuming pinned SPF data without importing/calling SPF reference implementation; real `jsonschema==4.26.0` Draft 2020-12 validation (MIT deps pinned).
- **Single unbypassable current public wire boundary**: strict RFC-compatible UTF-8 JSON parser -> v2.1 schema -> operation/message_type route -> trusted sender/owner/authority/provider checks -> semantic validation before mutation; every operation result validated against separate result schema; every generated DECISION validated against main v2.1 schema; trusted local ops require SPF authority. No unvalidated raw Python mutation methods.
- **C++ public raw bypass removed**: `sar-core spf-v2-session` now refuses before parsing/mutation with `LEGACY_V2_SESSION_DISABLED` exit 2. Historical v2.0 C++ ledger available only as explicit test-only `spf-v2-session-legacy` and historical `sar.spf_contract_v2` module, isolated from v2.1 state. Legacy UE shadow adapter untouched/disconnected.
- Strict parser/numeric domain: rejects BOM/invalid UTF-8/lone surrogates/duplicate keys/NaN/Infinity/overflow/leading zero/trailing dot/trailing data/depth >64/>1 MiB/out-of-safe-range integers (`INTEGER_OUT_OF_SAFE_RANGE` before mutation); max safe `9007199254740991` exact roundtrip; canonical encode `allow_nan=false`.
- Full semantics: authority/owner/provider-env tables, full epoch/locality on all messages incl CANCEL/EXPIRE/CAPACITY_SHRINK, trusted epoch refresh/reissue recovery, transaction binding, exact replay noop / changed payload conflict all IDs incl notice_id, immutable terminal states, ACK in RESERVED allowed, mandatory failed ACK preserves support/records unsatisfied, derived overcommit recompute/clear on safe release, truthful authoritative over-cap reconcile, mandatory over-cap wire refusal all unsatisfied/zero optional, exact integer MEMORY/MB accounting, capacity_domain SAR_BUDGET/physical_caps_modified=false/current_committed includes pending reserve.

## Verified local acceptance (actual runs)

| Check | Result |
|---|---|
| Pinned tag/commit + vendored bytes | PASS: tag resolves exact `4333410...`; 61/61 entries byte-exact; 61/61 SPF cross-repo blobs match |
| Schema meta (main + result schema) | PASS `Draft202012Validator` (jsonschema 4.26.0 MIT + pinned transitive MIT deps) |
| Fixtures | **50/50** exact manifest outcomes: 14 positive / 36 negative; 36 parsed_json / 14 raw_text |
| Legacy v1.0 | REPRODUCED 2 `NOT_MEASURED_UE` errors; hashes immutable |
| Behavioral | **23/23 state-machine scenarios PASS** + **D-14 conformance 1/1 PASS** = 24/24 declared |
| Remediation D-01..D-14 | **14/14** AFTER checks PASS with positive counterparts and no-mutation ledger proof |
| Randomized seeded sequences | PASS (8 seeds × 24 steps; invariants and exact replay noop) |
| Full tests | C++ **23/23 PASS**; Python **54/54 OK** (39 historical + 15 new v2.1) |
| Cross-repo audit | PASS: old/new SPF pins, baseline hashes at `bbed321`, historical defect recorded, Game read-only |
| Migration coverage | 30/30 normative clauses, 10/10 SAR actions, INC-001..INC-013 traced in `Evidence/spf-adapter-v21.json` |

Evidence: `Evidence/spf-adapter-v21.json`, `Evidence/spf-adapter-v21-cross-repo.json`, `Evidence/spf-adapter-v21-baseline.json`, `Evidence/spf-adapter-v21-baseline-probes.json`, readable report `SPF-SAR-AUDIT-REMEDIATION-1-REPORT.md`.
D-14 post-commit clean checkout/archive verification is saved externally after the atomic commit without dirtying the source tree.

## Carried historical statuses

- Historical v2.0 adapter `Evidence/spf-adapter-v2.json` and old tests retained as explicit historical regression; current public endpoint accepts only SPF-SAR-2.1.
- UE shadow `SAR-UE-SHADOW-RHI-1` remains historical PARTIAL/BLOCKED_PROCESS_CONFLICT for real RHI; unchanged, disconnected, no runtime bridge/actuator. No performance claim.

## Next

STOP after local remediation. Handoff to a **fresh independent auditor** using exact final SAR commit and SPF pin `433341086bc3736dafd903958c085bda9c60a774`; replay original D-01..D-14, search new counterexamples, do not auto-set `SAR_SCHEMA_MATCH=true`. Global acceptance remains owner-controlled; runtime/UE bridge/actuator only separate owner-approved gate.
