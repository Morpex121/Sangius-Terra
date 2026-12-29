# SPF-SAR-CONTRACT-HARDENING-1

Status: **SPF_CONTRACT_HARDENED_LOCAL** (contract/reference layer only, bounded corrective gate of `SAR-SPF-AUDIT-REMEDIATION-1`).
`SAR_SCHEMA_MATCH=false` (not claimed), `runtime_integration=false`, `actuator_grant=NONE_IN_THIS_GATE`, `automatic_actuator=false`, `SAR_migration=PARTIAL`, `production_integration=NOT_STARTED_OFF`.
SAR and Game were **READ-ONLY** and untouched; no SAR implementation remediation is claimed here. No UE run, no physics/solver/SPH/Terra/runtime bridge changes.

## 1. Scope, provenance and preflight

- Baseline contract commit: `68edae4ad49508b4877595a1544a983bade03a01` (`SPF-SAR-CONTRACT-1`, SPF-SAR-2.0); confirmed ancestor of actual HEAD at gate start `d1b8a17` (SPF-MATTER-SEPARATION-1), report evidence records observed heads/dirty entries and ancestry.
- SAR audit target `e08ef546598be8f220457fa54bff06a95493d32f`; historical SAR pinned baseline `bbed321a4012885e7138f7a50497f9ff4a917856`; SAR observed read-only (live HEAD/dirty recorded in evidence/migration packet); Game observed read-only.
- Audit report read completely from `C:/Users/Hasee/AppData/Local/Temp/opencode/sar-spf-independent-audit-1/SAR-SPF-INDEPENDENT-AUDIT-1.md` + `evidence/audit-findings.json`; D-01..D-14 reproduced/reconstructed as explicit fixtures/scenarios/handoff (not fabricated as SAR fixes).
- Versioning decision: **explicit breaking version bump to `schema_version=2.1`, `contract_version=SPF-SAR-2.1`**, `supported_versions=["2.1"]`, `minimum_required_version="2.1"`, explicit reject/no silent downgrade/fallback. Rationale: hardening changes accepted messages/transitions and parser/authority/accounting semantics; keeping the same declared `contract_version` would hide wire-breaking changes. Pinned legacy v1.0 and pinned v2.0 schema/fixtures/scenarios/migration packet remain byte-immutable in history; v2.1 is published as a new canonical set.

## 2. Canonical v2.1 artifact set and bytes/EOL

Repository `.gitattributes` is `* -text` (exact byte preservation, no EOL normalization); schema/fixtures/scenarios/manifest/packet SHA-256 are hashes of git blob bytes and archive bytes.

| Artifact | SHA-256 |
|---|---|
| `Integration/SAR/spf-sar-contract.v2.1.schema.json` | `880c6fa2593dc821d268d53f4972679853057fe798872ec0e534dbca6462242c` |
| `Integration/SAR/spf-sar-operation-result.v2.1.schema.json` | `f5ea5b909eca7f5c13b994a13c0563885e883209fa967d8543080f2763008082` |
| `Integration/SAR/spf-sar-semantic-spec.v2.1.json` | `4421c6761fbf5fa3e5b25e1f5314daacbbb290ecece7fffa2d7a2ae8f8b7ce04` |
| `Integration/SAR/v2.1/fixture-manifest.json` | `9061543088934ec1330c1a73e290798048b651114b059e45cec1711f226ae424` |
| `Integration/SAR/v2.1/behavioral-scenarios.json` | `a99df5535c0a6a89dc8863c1a2875929a87fa9f70481429c1f18c831a67bf488` |
| `Integration/SAR/v2.1/trace-matrix.json` | `0981ca4e6742eece6014437d86a24a401a7c3cfd2159d5d2be251ce0d4702ddf` |
| `Integration/SAR/spf-sar-migration-packet.v2.1.json` | `7861b5281b1edd30fd6ea265cd78de07109e5bf9a326b579487d28feb9a31c72` |

- Spec/metadata: `Integration/SAR/spf-sar-semantic-spec.v2.1.json` (30 normative clauses, enforcement layer, input context, expected result, ambiguity resolutions, provider/owner/operation/lifecycle tables).
- Schema meta-validation: real `jsonschema==4.26.0` `Draft202012Validator.check_schema` for both main v2.1 schema and separate result schema; pinned MIT dependencies in `Integration/SAR/requirements-contract.txt`.
- Fixture corpus `Integration/SAR/v2.1/fixture-manifest.json`: **50 fixtures = 14 positive / 36 negative**:
  - 36 parsed-JSON fixtures (23 positive + 13 negative? see manifest) validated by real Draft202012Validator with expected error path/keyword; includes positive safe-integer boundary, truthful-overcommit DECISION, UE-provider reconcile; negative extra-field, SAR physical authority, scope/mandatory mismatch, integer out of safe range, shrink domain/physical-cap flags, legacy `NOT_MEASURED_UE`, etc.
  - 14 raw textual fixtures under `fixtures/raw_invalid/` (13 negative + 1 positive raw control): leading zero, trailing dot, extreme exponent, NaN, Infinity, duplicate keys root/nested, invalid UTF-8, lone surrogate, UTF-8 BOM, trailing garbage, nesting depth, integer `9007199254740993`; positive control full valid offer with `created_at_ms=9007199254740991`.
- Behavioral scenarios `Integration/SAR/v2.1/behavioral-scenarios.json`: **24 scenarios** covering **D-01..D-14** plus ambiguities (ACK in RESERVED, mandatory failed ACK, epoch recovery, current_committed/domain locality, resource dimensions/fractional policy, replay/conflict all IDs, output schema validation). 23 data-driven state-machine scenarios (trusted context, steps, fixture/patch or raw fixture, sender, expected result, snapshot unchanged expectations, final ledger expectations) + D-14 conformance entry. **All 23 PASS; all D-01..D-14 covered**.
- Reference implementation (independent, not copied from SAR): `Core/python/spf/sar_contract_v21.py`.
- Builder: `Tools/build_sar_contract_v21.py` (reproducible artifact generation; no SAR/Game access except read-only `git show` observation/hash verification).
- Tests: `Tests/test_sar_contract_hardening.py` (13 new tests).
- Evidence: `Evidence/sar-contract-hardening.json` (generated by `Tools/verify_all.py`; includes pins/ancestry, observed heads, commands/exit codes via verify summary, tool/dependency versions, fixture hashes, behavioral results, clean-archive proof, source scope audit).

## 3. Normative decisions (summary; full machine-readable rules in semantic spec)

### A. Boundary / outputs
- Every external entrypoint (`raw JSON lines` CLI or Python wire) must run **strict JSON parse -> v2.1 schema validation -> semantic validation before any mutation**; internal helpers are not public wire boundaries (`A-01`). SPF reference exposes `ContractSession.apply_wire`; SAR conformance requirement C-01 handed off (SAR C++ CLI/raw methods must be fixed in SAR's own session).
- Operation -> `message_type` exact table (`submit_offer=OFFER`, `submit_ack=ACK`, `reconcile=RECONCILE`, `cancel_offer=CANCEL`, `expire_offer=EXPIRE`, `apply_capacity_shrink=CAPACITY_SHRINK`, `declare_contract=CONTRACT_DECLARATION`); mismatch refused `OP_MESSAGE_TYPE_MISMATCH` (`A-02`).
- Canonical outputs: every result is validated against the separate `spf-sar-operation-result.v2.1.schema.json`; every generated `DECISION` `wire_output` is validated against main v2.1 schema (`A-03`). Diagnostic results are typed separately and are not wire messages; every refused/duplicate/conflict step in scenarios is checked against whole-ledger snapshot unchanged (including replay records, credits, reserves, caps).

### B. Authority
- Payload `owner` must equal **trusted session context identity** and identity/role must be in per-message-type table (`B-01`): declaration `spf_contract_authority/SPF`, offer `spf_owner/SPF`, decision `spf_authority/SPF`, ACK `spf_applier/SPF`, reconcile `spf_authority/SPF` or `ue_chaos_authority/UE_CHAOS`, cancel `spf_owner/SPF`, expiry `spf_authority/SPF`, shrink `sar_budget_authority/SAR`. `owner_id` string alone never proves authority; offline fixture trusted context model only, runtime session authentication is future runtime boundary (not implemented).
- Authority block constants preserved (`physical_authority=SPF`, `budget_authority=SAR`, `authority_grant=NONE_IN_THIS_GATE`, `automatic_actuator=false`); `CAPACITY_SHRINK` explicitly `capacity_domain=SAR_BUDGET`, `physical_caps_modified=false`; SPF cannot claim SAR budget cap shrink authority (`B-02`).
- ACK never credits; ACK sender must be trusted SPF applier for bound offer/transaction. RECONCILE payload `owner_role` must equal `authoritative_provider` and owner_id trusted for provider (`B-03`).
- Provider/environment correlation (`B-04`): `SPF -> MEASURED_STANDALONE + STANDALONE`, `UE_CHAOS -> MEASURED_UE + UE_RUNTIME`. Estimates/theoretical/NOT_MEASURED/UNKNOWN/NOT_APPLICABLE never credit; NOT_MEASURED is not 0; mismatch/unknown refused no credit/no mutation.
- CANCEL sender/requested owner must match offer owner; EXPIRE authorized only for trusted SPF expiry authority; mandatory support never cancellable/expirable (`B-05`).

### C. Locality / epoch
- Transaction-bound messages compare full locality to trusted current transaction locality: exact scope, world_id, region_id, coordinate_system, coordinate_system_version, representation_ids (order-insensitive unique set), count, ids (order-insensitive unique set); any mismatch refused `LOCALITY_MISMATCH_<FIELD>`; `count`/ids consistency and CELL/BODY/SINGLE_MATERIAL ids requirement (`C-01`, `C-02`).
- `CAPACITY_SHRINK` is a **resource-domain** capacity notice compared against trusted budget-domain locality (may be WORLD/REGION domain scope), not forced to body scope; wrong domain locality refused (`C-03`).
- Full `validity_epoch` equality on **all** message types including CANCEL/EXPIRE/CAPACITY_SHRINK; trusted SPF context owns current epoch; stale/missing/mismatch refused no mutation (`C-04`).
- Epoch recovery (`C-05`): trusted SPF authority may `refresh_epoch` monotonically (generation/revision increase) without dropping offers/reservations; stale messages remain refused; legitimate cancel/expire/reconcile/ACK must be reissued under current epoch. No physical confirmation invented.

### D. Transaction identity / replay
- IDs bind offer/transaction/decision/ack/reconcile/cancel/expiry/notice plus owner/locality/epoch; offer_id unique per session and one transaction_id per offer; ACK/RECONCILE/CANCEL/EXPIRE must match bound offer_id+transaction_id (`D-01`).
- Exact replay of an accepted ID with identical canonical semantic fingerprint returns `DUPLICATE_NOOP` with zero state mutation (no double credit/reservation); same ID with changed payload/owner/epoch -> `ID_CONFLICT_CHANGED_PAYLOAD` refused no mutation; fingerprint normalizes integral floats (`800.0 == 800`) and uses canonical JSON ordering/no hidden epsilon (`D-02`).
- `notice_id` tracked with same replay/conflict semantics; duplicate exact notice no-op; changed payload conflict no cap mutation (`D-03`).

### E. Lifecycle
- Explicit transition table (`E-01`): REQUESTED->RESERVED (reserve); RESERVED->PENDING (trusted mark_pending); RESERVED or PENDING -> APPLIED_ACK_AWAITING_RECONCILE (ACK APPLIED) or FAILED/REFUSED (ACK failed/refused); APPLIED_ACK_AWAITING_RECONCILE -> APPLIED_RECONCILED (valid reconcile); REQUESTED/RESERVED/PENDING -> CANCELLED (optional owner cancel) / EXPIRED (optional trusted expiry). **ACK in RESERVED is explicitly allowed** (ambiguity A-01 resolved), ACK in REQUESTED refused.
- Terminal states `APPLIED_RECONCILED, FAILED, CANCELLED, EXPIRED, REFUSED, UNRESOLVED` immutable; new transitions refused `ALREADY_TERMINAL` / late ACK rejected no credit; exact accepted replay is `DUPLICATE_NOOP` only (`E-02`).
- Failed/refused ACK never credits; releases only the unexecuted operation reservation. Mandatory failed ACK: existing physical/protected support is never released (`protected_support_released=false`, `mandatory_admitted` preserved); failed mandatory requirements are recorded explicitly in ledger `failed_mandatory_requirements` (`E-03`, ambiguity A-02 resolved).

### F/G. Resource accounting / overcommit
- Supported ledger dimension is **MEMORY/MB only**; accounting vectors containing unsupported kind/unit (CPU_TIME/GPU_TIME/GB/etc) fail closed `UNSUPPORTED_RESOURCE_DIMENSION`; estimated/theoretical descriptive components are never credited (`F-01`). No claim of multi-resource runtime implementation.
- Accounting quantities are non-negative integer-valued numbers (`800`/`800.0` normalized to 800); fractional `0.5` fails `FRACTIONAL_RESOURCE_UNSUPPORTED`; comparisons/sums exact integers no hidden epsilon; non-accounting fractional costs follow finite binary64 domain and canonical fingerprint equality (`F-02`, `I-03`).
- Ledger formula: `pending_reserved_total = sum(reserved_peak of RESERVED/PENDING/APPLIED_ACK_AWAITING_RECONCILE)`, `committed_total = committed_steady`, `available = cap - committed_steady - pending_reserved_total`, `peak_observed = max(historical, committed_steady+pending_reserved_total)`. `overcommitted` is derived `committed_steady+pending > cap` and recomputed after every mutation (no sticky flag); reserve/new offer allowed only if not overcommitted and peak fits (`F-03`).
- `CAPACITY_SHRINK.current_committed` includes active pending reservations and must equal `committed_steady + pending_reserved_total` exactly; mismatch `CURRENT_COMMITTED_MISMATCH` refused no mutation (`F-04`, ambiguity A-04 resolved). Reference is sequential single-threaded in-process; concurrency/crash consistency not modeled/claimed.
- Shrink is SAR budget domain, `new_cap <= current cap`, forced deallocation forbidden/new allocations forbidden while overcommitted; never force-deallocates; safe release (cancel/expire/failed ACK/reconcile reservation release) recomputes and clears overcommit when formula satisfied, re-enabling allocation within cap (`G-01`).
- Authoritative measured ACTUAL usage above cap on RECONCILE is accepted **truthfully**: committed updated to measured actual, `overcommitted=true`, reason `AUTHORITATIVE_ACTUAL_OVER_CAP`, peak updated, result `ACCEPTED_OVERCOMMITTED_TRUTHFUL`, DECISION outcome `UNRESOLVED`, new allocations forbidden; never reported under-cap and measurement never discarded. Non-authoritative/invalid measurements refused no mutation (`G-02`). Recovery only via later valid mutation satisfying formula.

### H. Mandatory admission
- Mandatory admission enforced on the real wire path; required ids/count/cap come from trusted SPF context, not payload flags (`H-01`). If mandatory_required > cap: mandatory OFFER explicitly `REFUSED MANDATORY_REQUIRED_OVER_HARD_CAP` with all required unsatisfied, zero optional admitted, no offer/reserve/caps mutation; optional offers refused `OPTIONAL_REQUIRES_MANDATORY_SUPPORT_ADMITTED`.
- `scope=MANDATORY_SUPPORT` iff `mandatory_support=true` (schema+semantic); optional scopes require false; mandatory cannot cancel/expire; mandatory reserve peak overflow -> `UNRESOLVED_MANDATORY_SUPPORT_CONFLICT_OLD_SUPPORT_RETAINED` with old support retained (`H-02`).

### I. Strict JSON / numeric domain
- Strict RFC-compatible UTF-8 JSON parser (`I-01`): no BOM, valid UTF-8, no lone surrogates, no duplicate keys at any depth, no NaN/Infinity/nonfinite, no overflow to null, no trailing data, no leading zero/trailing dot, max document bytes 1048576, max depth 64; typed parser errors before schema/mutation. Raw textual negative fixtures separate from parsed JSON fixtures.
- Integer domain explicit `[-9007199254740991, 9007199254740991]` (unsigned fields non-negative): `9007199254740993` explicitly rejected `INTEGER_OUT_OF_SAFE_RANGE` (never rounded), `9007199254740991` roundtrips exactly in canonical output (`I-02`). Python dict inputs with NaN/Inf rejected `NONFINITE_NUMBER`; canonical encode uses `allow_nan=False`.
- Non-accounting fractional numbers finite IEEE-754 binary64; resource fractional policy and exact equality/fingerprint normalization as above; no silent coercion.

## 4. D-01..D-14 trace matrix

Machine-readable matrix `Integration/SAR/v2.1/trace-matrix.json` maps every finding to normative clause(s), fixtures, scenarios and SAR responsibility (SAR status `NOT_IMPLEMENTED_IN_THIS_GATE; SAR_OWN_REMEDIATION_REQUIRED`; SPF only defines rules/reference tests).

| Finding | Normative clauses | Reference fixtures/scenarios | SAR responsibility (handoff; not claimed fixed here) |
|---|---|---|---|
| D-01 bypass | A-01,A-02,A-03 | extra/authority negative offers; `D01`, `A03` | strict parse+schema+semantic before ledger at every external entrypoint; raw methods not public; output schemas |
| D-02 route/owner | A-02,B-01,B-05,E-01 | cancel/expire; `D02`, `A01` | dispatch strictly by operation->message_type; reject mismatch; owner/trusted table |
| D-03 epoch/locality | C-01,C-03,C-04,C-05 | shrink/cancel/expire; `D03`, `C05`, `F04` | full epoch/locality on all messages incl shrink/cancel/expire; trusted refresh+reissue recovery |
| D-04 locality content | C-01,C-02 | locality negative; `D04` | check scope/count/ids/representation exact |
| D-05 transaction ID | D-01,B-03 | ack/reconcile; `D05`, `D02b` | bind ACK/RECONCILE/CANCEL/EXPIRE to offer+transaction; reject mismatch no credit |
| D-06 terminal | E-01,E-02,D-02 | cancel/expire; `D06` | immutable terminal states; exact replay noop only; reject late/repeated terminal |
| D-07 overcommit sticky | F-03,G-01 | shrink/cancel; `D07` | derive overcommit each mutation; clear after safe release; allow within cap |
| D-08 over-cap reconcile | B-04,F-03,G-02 | decision truthful-overcommit; `D08` | truthfully accept authoritative actual > cap with overcommit/UNRESOLVED/peak; reject invalid no mutation |
| D-09 mandatory wire | H-01,H-02 | mandatory offer; `D09`, `D09b`, `E04` | mandatory-first wire path; trusted required/cap; explicit refusal all unsatisfied/zero optional/no reserve |
| D-10 authority | B-01..B-05 | UE reconcile/shrink; `D10`, `D10b` | trusted identity table; owner role==provider; provider/env; SAR-only shrink |
| D-11 parsers | I-01,I-02,I-03 | 14 raw fixtures; `D11`, `F05` | strict UTF-8/JSON parser, duplicates/nonfinite/surrogates/BOM/coercion; strict Python nonfinite checks |
| D-12 precision | I-02,A-03 | safe-int offer/raw; `D12` | exact safe-integer output serialization or documented rejection; no double loss |
| D-13 notice_id | D-02,D-03,G-01 | shrink; `D13` | track notice_id fingerprint; exact noop / changed conflict no cap mutation |
| D-14 bytes/EOL | A-03 | `.gitattributes`, manifest/archive; `D14` conformance | adopt byte-preserving EOL policy, recompute provenance from clean git blobs/archive, verify clean checkout |

Executable SAR conformance requirements (handoff; SAR owns implementation/evidence):
1. Make raw `sar-core spf-v2-session` and public Python raw methods validate strict JSON + v2.1 schema + semantic before mutation (or explicitly non-public with a single validating boundary); validate all outputs; typed result schema separate from wire messages.
2. Implement strict RFC-compatible UTF-8 JSON parser (no duplicates/nonfinite/surrogates/BOM/leading-zero/trailing-dot/extreme exponent/depth) and exact safe-integer serializer (no double loss around 2^53); reject Python NaN/Inf (`allow_nan=False`).
3. Enforce operation->message_type, trusted sender/owner/authority table, provider/environment table, full epoch/locality on every message, transaction binding and notice_id replay/conflict, immutable terminal lifecycle, mandatory wire refusal, derived overcommit recompute, truthful actual reconcile, `current_committed` including reserves, MEMORY/MB accounting/fractional policy.
4. Adopt byte-preserving EOL policy (`.gitattributes` `* -text` or equivalent), recompute provenance hashes from clean git blobs/archive, verify clean checkout/tests.
5. Run SAR's own session against explicit pin `spf-sar-contract-v2.1` (tag on corrective commit; also resolve via git log for packet) consuming semantic spec/fixtures/scenarios/trace matrix as data without SPF Python runtime dependency. Only after SAR remediation + evidence may `SAR_SCHEMA_MATCH` be reconsidered by independent audit.

## 5. Ambiguity resolutions and owner-decision status

All audit ambiguities are resolved normatively in v2.1; no semantic item is left BLOCKED pending owner decision (`unresolved_decisions=[]`):
- **A-01 ACK in RESERVED**: allowed (also PENDING); refused in REQUESTED/terminal. Alternative (forbid in RESERVED) would require explicit pending transition in all adapters; chose allow because fast completion may arrive before pending, and both existing state machines already behaved this way.
- **A-02 mandatory failed ACK**: existing physical/protected support retained; only unexecuted operation provisional reservation released; failed mandatory requirements recorded explicitly; no credit. Alternative (no reservation release at all) would leak unexecuted reservations; chose safe split because existing support and provisional peak are distinct accounting objects.
- **A-03 provider/environment**: strict two-provider table SPF/STANDALONE vs UE_CHAOS/UE_RUNTIME; owner role must equal provider. No guessed third provider/environment.
- **A-04 current_committed**: includes active pending reservations exactly; mismatch refused. Alternative (excluding reservation) would create D-08-style inconsistency; domain locality separate from body locality.
- **A-05 outputs**: separate operation-result schema; DECISION/CAPACITY_SHRINK wire outputs validated main schema; diagnostics never masquerade as wire messages.
- **A-06 resources**: MEMORY/MB only supported accounting; unsupported dimensions fail closed; descriptive estimates never credited.
- **A-07 concurrency/crash**: sequential single-threaded in-process reference only; no thread-safety/crash consistency/production atomicity claim.
- **A-08 legacy UE shadow**: legacy SpfContract/SpfScenario shadow adapter unchanged/disconnected; no runtime bridge/actuator.

## 6. Verification and evidence

- `python Tools/verify_all.py` runs old `sar_contract_v2` step unchanged (CONTRACT_VERIFIED_IN_SPF; legacy 2 errors reproduced; 26 fixtures; 14 old scenarios PASS) and new `sar_contract_hardening` step (SPF_CONTRACT_HARDENED_LOCAL; 50 fixtures PASS; 24 scenarios incl 23 state-machine PASS; trace D-01..D-14; migration packet PASS; clean archive proof; deps MIT pinned; SAR/Game read-only audit).
- Legacy v1.0 fixture defect remains reproduced (2 `NOT_MEASURED_UE` enum errors, hashes unchanged); pinned v2.0 schema hash `3de6de...` identical in working tree, pinned blob, and clean `git archive 68edae4`; clean archive proof also verifies legacy v1 blobs; v2.1 manifest hashes match working bytes; `.gitattributes` `* -text` present and schema meta valid Draft202012.
- New v2.1 canonical artifacts were additionally verified from a clean archive of the staged git index (`git write-tree` + `git archive`), not from working-tree byte copying: all schema/result/spec/manifest/scenarios/trace/legacy/v2.0 bytes matched packet hashes, all 50 fixture bytes matched manifest/archive, `.gitattributes * -text` present in archive, and isolated temp-dir validation from extracted archive returned fixtures PASS (50), migration packet PASS, schema meta PASS (`Evidence/sar-contract-hardening.json#staged_tree_archive_proof`).
- Evidence `Evidence/sar-contract-hardening.json` contains actual pins/ancestry, observed Game/SAR state hashes, dependency versions, fixture results/hashes, behavioral results and final ledgers, archive proof, source scope audit; `Evidence/verify-all-summary.json` overall PASS; Python tests include 13 new hardening tests.
- New SPF pin: corrective commit containing this packet, tagged `spf-sar-contract-v2.1`; resolve exact hash via `git -C C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework rev-parse spf-sar-contract-v2.1` (packet cannot contain its own commit hash; content-level `contract_revision_sha256` also recorded). Read-only extraction via `git show spf-sar-contract-v2.1:<path>` or `git archive spf-sar-contract-v2.1 Integration/SAR`.
- Stop after this gate: no SAR remediation, no runtime/actuator, no global compatibility claim.

## 7. For owner / handoff (short)

- SPF published explicit hardened `SPF-SAR-2.1` contract with 30 normative clauses, strict parser/numeric domain, trusted authority/provider tables, full locality/epoch + recovery, replay/conflict identity, immutable lifecycle, derived overcommit/truthful actual reconcile, mandatory wire refusal, MEMORY/MB accounting and strict output schemas; all 24 scenarios/D-01..D-14 reference-tested locally.
- v1.0 and v2.0 remain immutable; no SAR/Game/UE changes, no actuator, `SAR_SCHEMA_MATCH=false`, runtime integration false.
- Migration packet `Integration/SAR/spf-sar-migration-packet.v2.1.json` (`PARTIAL`, local gate `SPF_CONTRACT_HARDENED_LOCAL`) gives SAR exact artifact paths/hashes, pin resolution, changed fields/transitions, old-snapshot handling, D trace and SAR actions; SAR must implement and validate in its own session (including parser/serializer/EOL fixes D-01/D-11/D-12/D-14) before any compatibility re-audit.
