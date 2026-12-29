# SPF-SAR-AUDIT-REMEDIATION-1 — отчёт SAR implementation subgate

Статус локальной проверки исполнителя: **`SAR_REMEDIATION_VERIFIED_LOCAL`** (contract-only; НЕ независимая приёмка).
Флаги: **`SAR_SCHEMA_MATCH=false` — не заявляется**, `runtime_integration=false`, `actuator_grant=NONE_IN_THIS_GATE`, `automatic_actuator=false`.

## 1. Pins, preflight, baseline

- SAR repo root фактически `C:/Users/Hasee/Desktop/projekt/SangiusAdaptiveRuntime` (git root подтверждён).
- Audited target `e08ef546598be8f220457fa54bff06a95493d32f`; preflight ancestor `f822eda663edc728846c8dfdcb0d162921fb3ad4`; original baseline `bbed321a4012885e7138f7a50497f9ff4a917856`; ancestry verified read-only; no reset/checkout/stash/rebase.
- SPF pin **`433341086bc3736dafd903958c085bda9c60a774`**, tag `spf-sar-contract-v2.1` independently resolved via `git rev-parse refs/tags/spf-sar-contract-v2.1^{commit}` == exact pin; `cat-file -t` == commit. Old SPF pin `68edae4...` used only read-only for retained v1.0/v2.0 bytes.
- Vendoring only via `git show <pin>:<path>` and binary writes; SPF/Game read-only untouched.
- Isolated baseline BEFORE: byte-copy of clean audited target to temp, Core/build+bin removed and rebuilt from scratch; C++ **23/23 PASS**, Python **39/39 OK**; original audit reproducers copied with provenance into isolated env and run against baseline. BEFORE evidence: `Evidence/spf-adapter-v21-baseline.json`, `Evidence/spf-adapter-v21-baseline-probes.json`. Original audit inputs: `C:/Users/Hasee/AppData/Local/Temp/opencode/sar-spf-independent-audit-1/` (hashes recorded in baseline evidence).

## 2. Canonical vendor and byte policy

- Vendored `Data/SPFContract/v2.1/` — 61 entries (schema `880c6fa2593dc821d268d53f4972679853057fe798872ec0e534dbca6462242c`, result schema `f5ea5b90...`, semantic spec `4421c676...` 30 clauses, 50 fixtures, 24 scenarios, trace matrix `0981ca4e...`, migration packet `7861b528...`, interface/hardening docs), provenance manifest records exact source pin/paths/hashes/sizes.
- Old snapshots `Data/SPFContract/v2/**` and `Data/SPFContract/legacy-v1/**` retained immutable; parent manifest untouched; historical SAR git-blob defect at audited target `c458366b...` vs canonical SPF blob `3de6de13...` recorded in provenance and baseline evidence (not hidden).
- `.gitattributes`: scoped byte-preserving policy `Data/SPFContract/** -text, Reference/** -text and HistoricalResearch/** -text`; canonical/legacy/v2.1 bytes stored/written binary-safe; post-commit clean checkout + archive verification performed externally after final commit (no self-referential commit SHA in tracked evidence).

## 3. Boundary architecture decision (D-01)

Chosen option: **authoritative Python public boundary + disabled raw C++ public wire command** (explicitly allowed alternative to native C++ JSON-Schema dependency):
- Current public wire mutation entrypoint: `Core/python/sar/spf_contract_v21.py::V21Session.apply_wire(operation, raw, sender)` and CLI `python CLI/sar.py spf-v21-session` — single path: strict JSON parser (bytes/text) -> strict Python-object domain validation -> v2.1 schema validation (real `jsonschema==4.26.0` Draft 2020-12, MIT deps pinned) -> operation/message_type route -> trusted sender/owner/authority/provider checks -> semantic checks -> mutation; every operation result validated against separate result schema; every generated DECISION validated against main v2.1 schema.
- No unvalidated raw mutation methods are exposed on `V21Session` (`submit_offer_raw`, `raw`, etc. absent); tests directly assert this.
- **C++ public raw bypass removed:** `sar-core spf-v2-session` prints `LEGACY_V2_SESSION_DISABLED` and exits 2 *before reading stdin or constructing adapter/ledger*. Direct executable cannot accept unvalidated messages or access current v2.1 state.
- Historical v2.0 ledger retained only as explicitly historical test-only `sar-core spf-v2-session-legacy` and historical `sar.spf_contract_v2` module (isolated process/ledger, no shared state with v2.1; no automatic fallback). C++17 `SpfContractV2` remains internal typed API exercised by historical tests, not a current public wire command. Core remains C++17 stdlib only; no new native dependency/license/portability risk.
- UE legacy shadow adapter (`SpfContract/SpfScenario`) unchanged and disconnected; no runtime bridge/actuator.

## 4. D-01..D-14 matrix (BEFORE reproduced -> AFTER verified)

| D | Normative clauses | Original defect (BEFORE) | Remediation source | AFTER evidence/tests | Residual |
|---|---|---|---|---|---|
| D-01 | A-01,A-02,A-03 | CLI/Python raw accepted schema-invalid offer -> reserve 800MB | `spf_contract_v21.py` apply_wire/_prepare; `main.cpp` disabled session; `CLI/sar.py` v21 session | `remediation:D-01` (schema-invalid refused before ledger; direct C++ exit 2; no raw methods; valid offer accepted with schema-valid wire output); `test_d01_d14_remediation_regressions_after`, `test_public_cpp_raw_session_disabled...`, `test_public_python_cli_v21_session...` | none local; offline trusted model only |
| D-02 | A-02,B-01,B-05,E-01 | CANCEL routed as expire_offer released 800MB | operation->message_type table in `_prepare`; strict cancel/expire owner guards | `remediation:D-02` (`OP_MESSAGE_TYPE_MISMATCH` no mutation; rogue owner refused; valid cancel positive) | none local |
| D-03 | C-01,C-03,C-04,C-05 | stale epoch/wrong locality CANCEL/EXPIRE/SHRINK accepted; cap changed | `_epoch_check`, `_locality_check`, full checks on all handlers, `_local_refresh_epoch` | `remediation:D-03` (stale/wrong locality refused no mutation; refresh preserves obligations; reissued cancel accepted); canonical scenario `D03`, `C05` | none local |
| D-04 | C-01,C-02 | CELL count999 ids mismatch accepted | `_locality_check` exact scope/world/region/coord/version/representation/count/ids | `remediation:D-04`; scenario `D04`; fixture `offer_locality_mismatch` | none local |
| D-05 | D-01,B-03 | wrong transaction ACK/RECONCILE credited 200MB | `_find_offer_binding` exact offer+transaction binding | `remediation:D-05`; scenario `D05`; replay scenario `D02b` | none local |
| D-06 | E-01,E-02,D-02 | RECONCILED->CANCELLED->EXPIRED; double expire accepted | terminal guard before transitions; replay store exact noop/conflict | `remediation:D-06`; scenario `D06`; double expire/cancel-after-rec checks | none local |
| D-07 | F-03,G-01 | overcommitted sticky after safe release | `_derive_overcommit`/`_recompute_overcommit` after each mutation | `remediation:D-07`; scenario `D07`; randomized invariants | none local |
| D-08 | B-04,F-03,G-02 | reconcile committed 7000>cap6144 with overcommitted=false, peak stale | `_op_reconcile`: authoritative provider/env check, truthful overcommit + peak update; invalid refused | `remediation:D-08`; scenario `D08`; fixture `decision_truthful_overcommit` | none local |
| D-09 | H-01,H-02 | mandatory over cap 60>40 accepted/reserved on wire path | `_op_submit_offer` trusted mandatory gate + wire decision REFUSED all unsatisfied/zero optional | `remediation:D-09`; scenarios `D09`, `D09b`, `E04`; fixture `offer_mandatory_support` | none local |
| D-10 | B-01,B-02,B-03,B-04,B-05 | rogue ACK/RECONCILE/SPF-owner shrink accepted; provider/env mismatch credited | OWNER_TABLE/RECONCILE_PROVIDER_IDENTITIES/PROVIDER_ENV in `_sender_check`, `_op_reconcile`, `_op_capacity_shrink` | `remediation:D-10`; scenarios `D10`, `D10b`; UE positive fixture | none local |
| D-11 | I-01,I-02,I-03 | permissive parsers/NaN/Inf/duplicates/UTF8/surrogates accepted; Python encode emits Infinity | strict RFC-compatible parser/object validation/canonical_json allow_nan=False; C++ raw command disabled | `remediation:D-11`; scenario `D11`; 14 raw fixtures 13 negative + 1 positive control; `test_strict_parser_byte_cases...` | no raw C++ parse path exists (disabled); no divergent interpretation |
| D-12 | I-02,A-03 | 2^53+2 rounded/lost in DECISION | safe integer token range parse + exact int serialization (no double cast) | `remediation:D-12`; scenario `D12`; fixture `offer_safe_integer_boundary`; max safe exact roundtrip | none local |
| D-13 | D-02,D-03,G-01 | same notice_id changed payload changed cap | notice_id fingerprint store exact noop/conflict before mutation | `remediation:D-13`; scenario `D13` | none local |
| D-14 | A-03 | SAR git blob normalization differed from canonical SPF bytes; archive lost bytes | `.gitattributes` scoped `-text`; binary vendoring; provenance; post-commit clean archive/checkout proof | `remediation:D-14`; `d14_conformance_checks`; `Tools/verify_spf_v21_clean.py`; external post-commit report | clean archive/checkout verified post-commit externally (no self-referential SHA in tracked evidence) |

All 14 AFTER checks include full ledger state before/after where a state exists, verify refused/duplicate side_effects=false => snapshot unchanged, and positive counterpart. Original reproducers were available and executed for BEFORE; not merely reconstructed.

## 5. Canonical corpus and test results

- Fixtures: **50/50** exact manifest outcomes — 14 positive / 36 negative; **36 parsed_json / 14 raw_text** (13 negative raw + 1 positive raw control); raw hashes match manifest; negative path/keyword diagnostics matched.
- Behavioral: **23/23 state-machine scenarios PASS** (canonical v2.1 data-driven trusted_context/steps/final_expect; no SPF Python engine invoked) + **D-14 conformance 1/1 PASS** = **24/24** declared; all D-01..D-14 findings covered.
- Additional SAR-specific: D-01..D-14 executable checks 14/14; 8 deterministic seeded sequences × 24 steps invariants/replay PASS; output schema invalid regression; full public C++/Python boundary tests.
- Full tests: C++ **23/23 PASS**; Python **54/54 OK** (historical 39 + new v2.1 15). Commands and exact outputs in `Evidence/spf-adapter-v21.json`.
- Migration coverage: 30/30 normative clauses (A-01..I-03), 10/10 `sar_actions`, INC-001..INC-013 all traced in evidence; `SAR_SCHEMA_MATCH` still false; SPF migration packet PARTIAL/unmodified.

## 6. Scope, limitations, unresolved

- Contract-only; sequential single-threaded in-process; no thread-safety/crash-recovery/production atomicity claim.
- Accounting only **MEMORY/MB**; CPU/GPU/IO/WORK_UNITS accounting vectors fail closed; no multi-resource ledger claim.
- Trusted sender/owner model is offline fixture context only; runtime authentication/transport not implemented.
- No UE run, no runtime bridge, no automatic actuator; UE legacy shadow adapter disconnected and historical.
- Legacy v1.0 defect reproduced unchanged; historical v2.0 ledger/tests isolated; no silent fallback.
- No SPF/Game writes by SAR; no SPF commit created.
- Independent fresh audit pending; global `SAR_SCHEMA_MATCH` remains false; global acceptance owner-controlled.

## 7. Evidence and reproduction

- `Evidence/spf-adapter-v21.json` — gate checks/hashes/fixtures/scenarios/D matrix/clauses/actions/INC/scope.
- `Evidence/spf-adapter-v21-cross-repo.json` — read-only SPF/SAR/Game provenance.
- `Evidence/spf-adapter-v21-baseline.json`, `Evidence/spf-adapter-v21-baseline-probes.json` — BEFORE baseline reproduction from isolated clean target.
- External post-commit clean checkout/archive verification saved after final commit (path reported in final report).

Commands from repo root:

```powershell
powershell -ExecutionPolicy Bypass -File Tools\build_core.ps1
python -m unittest discover -s Tests -v
python Tools\audit_spf_v21_cross_repo.py --write
python Tools\run_spf_adapter_v21_gate.py
python Tools\verify_spf_v21_clean.py --root <clean-checkout-or-archive> --run-tests
```

Expected local: C++ 23/23; Python 54/54; fixtures 50/50; behavioral 23/23 + D-14 conformance; remediation 14/14; cross-repo PASS; gate `SAR_REMEDIATION_VERIFIED_LOCAL` with `SAR_SCHEMA_MATCH=false`, `runtime_integration=false`, `actuator_grant=NONE_IN_THIS_GATE`, `automatic_actuator=false`.

## 8. Next

STOP after local remediation. Handoff to fresh independent auditor with exact final committed SAR SHA and pinned SPF `433341086bc3736dafd903958c085bda9c60a774` (tag `spf-sar-contract-v2.1`); replay original D-01..D-14 and new counterexamples; do not auto-mark `SAR_SCHEMA_MATCH=true`. No runtime/UE/actuator follow-up in this gate.
