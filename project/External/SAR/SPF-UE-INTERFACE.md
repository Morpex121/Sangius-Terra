# SPF-UE-INTERFACE

Status: FUTURE_REFERENCE_CONTRACT for runtime integration (no SPF bridge, no UE runtime integration, no automatic actuator).
Canonical wire contract **SPF-SAR-2.0** is implemented contract-only at the SAR boundary (see section `SAR-ADAPTER-V2-MIGRATION-1` below): local `SAR_V2_SCHEMA_VALIDATED=true`, global **`SAR_SCHEMA_MATCH=false`**, `runtime_integration=false`, `actuator_grant=NONE_IN_THIS_GATE`, `automatic_actuator=false`.
Historical schema 1.0 / mock 1.0 sections below are preserved as history; the executable mock `SpfContract`/`SpfScenario`/`scenario-spf` is now explicitly **LEGACY_TEST_ONLY** and is not used by the canonical v2 boundary (no automatic fallback).

## Ownership

- **SPF** owns physical admissibility, matter state, conservation checks, physical representation, required support and physical transitions.
- **SAR** owns cost estimates, priority, admissible quality options, capacity and queues.
- **Unreal** owns native execution, GPU resources, Chaos, collision lifecycle and local visual controllers.
- One owner per parameter. SAR never writes SPF internals or Chaos internals; SAR never unloads required support; visual LOD changes never change collider identity.

## Neutral request/response statuses

`REQUESTED`, `RESERVED`, `PENDING`, `APPLIED`, `REFUSED`, `UNRESOLVED`, `CANCELLED`. Stable ids, revision, idempotence, no double accounting; stale results rejected at publish; live adaptive schedules depend on measurements (deterministic world frame timing not promised); deterministic replay only under explicit fixed schedule.

## Examples from owner brief (encoded as contract rules)

- SPF requests required chunk/predictive preload; SAR reserves or returns explicit unsatisfied; SPF decides physically safe result.
- GPU bottleneck -> SAR offers visual cost reduction; SPH/required support unchanged.
- VFX pool full -> lifecycle/release + visual admission first; never reduce physical detail because of decorative pool.
- A visual controller may change visual LOD independently without changing collider identity.

## SAR-UE-SHADOW-1 contract mock (`SAR-SPF-CONTRACT-MOCK-1.0`)

- Code: `Core/include/sar/SpfContract.h`, `Core/src/SpfContract.cpp`, scenario `python CLI/sar.py scenario-spf`.
- Versioned offer/request/ACK schema: provider id/version, matter/region identity, state generation/revision, physical preconditions, protected state/support, allowed option id, resource cost vector (estimate/measured, confidence, units), peak transitional reservation, deadline, dependencies, validity epoch, reason, owner, mandatory support.
- Statuses: REQUESTED / RESERVED / PENDING / APPLIED_ACK_AWAITING_RECONCILE / APPLIED_RECONCILED / REFUSED / FAILED / CANCELLED / EXPIRED / UNRESOLVED.
- ACK acceptance is separate from actual resource reconciliation; PENDING/ACK never credits memory/time; Reconcile credits measured change once; duplicate offer/ack/reconcile rejected; stale generation/revision ACK rejected; owner conflict cancel refused; late ACK after cancel rejected; unexpected budget shrink below committed usage sets explicit overcommitted UNRESOLVED, forbids forced deallocation and new allocations, only safe allowed releases reduce; mandatory support never cancelled/rotated; aging only among feasible optional jobs.
- Mock verification status: `MOCK_VERIFIED_NOT_RUNTIME_INTEGRATION`. No SPF headers/solvers linked; SPF repository READ-ONLY and unmodified.
- Fresh committed SPF snapshot for this gate: `Reference/SPF-14141044` (pinned `14141044b42d0a6eda2624c422c681e3a8d4e615`, separate manifest, base `Reference/SPF` immutable/untouched). Requested `SPF-THERMAL-BRIDGE-1` was not found in that committed HEAD; nearest committed contracts are `thermal_enthalpy`/`thermal_phase_change` in `contracts.json` and `SPF-THERMAL-SNAPSHOT-1` (`Evidence/thermal-snapshot.json`). Discrepancy recorded, not silently renamed.
- UE shadow adapter applies this boundary: telemetry/recommendations only, no physical representation authority, no SPF mutation. Compile/load/RHI statuses separate in `Evidence/ue-shadow-status.json`.

## SPF-SAR-INTERFACE schema 1.0 reconciliation (SAR-UE-SHADOW-1 continuation)

- New versioned committed snapshot `Reference/SPF-2169cdc` (pinned `2169cdc44c89dd0b88c5cf849ee80816cc571c1e`, 15 files, SHA-256 manifest); earlier `Reference/SPF` and `Reference/SPF-14141044` remain immutable/untouched. SPF read-only.
- Assessment in `Data/Knowledge/spf-sar-compatibility.json`: verdict **`PARTIAL_SEMANTIC_MISMATCH_CONTRACT_ONLY_NOT_RUNTIME_INTEGRATION`** — NOT `CONTRACT_MATCH`.
- Aligned semantically: authority split, no automatic actuator (`actuator_grant=NONE_IN_THIS_GATE`, `automatic_actuator=false`), read-only physical caps/protected support never released, mandatory support never rotated for fairness, aging only feasible optional/preload, mandatory over cap explicit refuse/unresolved, stale generation/revision rejection, ACK separated from reconciliation, pending/ACK no credit, overcommitted shrink no forced dealloc/no new grants.
- Real mismatches recorded: SAR mock lacks structured `locality`; cost model shape (`SpfCostVector` measured bool+confidence vs SPF cost `{value,unit,kind,status}` enum with SYNTHETIC_ESTIMATE/MEASURED_STANDALONE/MEASURED_UE/NOT_MEASURED/NOT_APPLICABLE); resource vector shape; `validity_epoch` object vs SAR uint64 generation/revision/epoch; decision enum vocabulary; ACK/reconcile/cancel/expiry states absent from SPF schema 1.0; SAR lacks dedicated protected_support counters/unsatisfied list shape.
- **SPF committed fixture defect found:** `Reference/SPF-2169cdc/Integration/SAR/spf-sar-interface.fixture.json` fails its own schema validation in 2 places: `measured_cost.status="NOT_MEASURED_UE"` is not in the schema enum (`SYNTHETIC_ESTIMATE|MEASURED_STANDALONE|MEASURED_UE|NOT_MEASURED|NOT_APPLICABLE`). Recorded as proposal for a separate SPF session; SPF repository not edited; snapshot exact blobs preserved.
- Proposals for SPF session recorded in compatibility JSON (ACK/reconcile object, CANCELLED/EXPIRED/APPLIED states, numeric generation/revision aliases, optional locality on SAR offers, cost vector mapping, protected_support counters).

## Bootstrap status

- No SPF bridge: `NOT_IMPLEMENTED_IN_BOOTSTRAP`. No SPF solvers/headers compiled into SAR Core.
- `Reference/SPF` holds committed read-only snapshots (representation mapping, adaptive indicators, physical residency, solver coupling, SPH plan, registry) for interface study with SHA-256 provenance.
- `Reference/Game` holds committed SIM-LOAD/SIM-LOAD-ADDENDUM, SimLoadGovernor/SimLoadShard, WorldRulesData, RuneActiveBodyBudget, water splash presenter, terrain LOD, gates JSON.
- SPF historical policy prototype (~us timings) is historical standalone evidence, not UE frame cost; not duplicated in SAR Core.
- UE adapter skeleton `Unreal/Plugins/SangiusAdaptiveRuntime` is source-only (`SOURCE_CREATED`), not compiled/loaded; shadow/actuator gates are `SAR-NEXT.md` items.


## SAR-ADAPTER-V2-MIGRATION-1: canonical SPF-SAR-2.0 adapter (contract-only, 2026-12-16)

Gate status (local SAR-side execution): **`SAR_ADAPTER_V2_VERIFIED`** with `SAR_V2_SCHEMA_VALIDATED=true`.
**`SAR_SCHEMA_MATCH=false` is NOT claimed** (global flag remains false; independent cross-repo verification pending).
`runtime_integration=false`; `actuator_grant=NONE_IN_THIS_GATE`; `automatic_actuator=false`; no UE run; SPF/Game read-only and unmodified by SAR.

### Canonical snapshot and provenance

- `Data/SPFContract/v2/Integration/SAR/spf-sar-contract.v2.schema.json`: exact canonical schema from pinned SPF commit `68edae4ad49508b4877595a1544a983bade03a01` (**SPF-SAR-2.0**, schema `2.0`, Draft 2020-12), SHA-256 `3de6de13580f74fac2fe01988f0939669bb377032f975aa0e69560fe22e19563`. Not hand-rewritten/reduced; never read from mutable SPF working tree (`Tools/vendor_spf_v2_contract.py` uses read-only `git show`).
- `Data/SPFContract/PROVENANCE-MANIFEST.json`: 34 vendored entries with source commit/path/size/SHA-256; `Data/SPFContract/legacy-v1/` holds immutable published v1.0 schema/fixture.
- Real validator: `jsonschema==4.26.0` (MIT; transitive MIT deps `attrs==26.1.0`, `jsonschema-specifications==2025.9.1`, `referencing==0.37.0`, `rpds-py==2026.6.3`) pinned in `Data/SPFContract/requirements-jsonschema.txt`, `MCP/Server/requirements.lock.txt`, `THIRD-PARTY-NOTICES/manifest.json`, registry. Not vendored; Core remains C++17 stdlib only.
- Untouched legacy defect reproduced: v1.0 fixture has 2 `NOT_MEASURED_UE` values outside enum (`physical_operations/1/measured_cost/status`, `safe_adaptation_options/0/measured_cost/status`), mapped in v2 to `NOT_MEASURED` + `environment=UE_RUNTIME` + null value/confidence/sample_age; absence is never zero/savings.

### SAR boundary paths (real, tested)

- C++ canonical adapter/ledger: `Core/include/sar/SpfContractV2.h`, `Core/src/SpfContractV2.cpp`, JSON parser `Core/include/sar/JsonValue.h`; CLI `sar-core spf-v2-session` (canonical JSON-lines commands -> compiled SAR adapter).
- Python wire boundary: `Core/python/sar/spf_contract_v2.py` - explicit version negotiation -> real Draft 2020-12 schema validation -> `BridgeSession.wire_apply` -> validate SAR-generated `DECISION` schema; canonical encode/decode roundtrip.
- CLI: `python CLI/sar.py spf-v2-scenario`, `python CLI/sar.py spf-v2-check`.
- Tests: `Tests/test_spf_contract_v2.py` (11 tests) + compiled `Core/tests/test_sar.cpp::TestSpfContractV2Adapter` (23 C++ tests total).
- Evidence: `Evidence/spf-adapter-v2.json`, `Evidence/spf-adapter-v2-cross-repo.json`, readable report `SPF-SAR-ADAPTER-V2-REPORT.md`.
- Legacy mock isolated: `Core/include/sar/SpfContract.h`, `Core/src/SpfContract.cpp`, `Core/src/SpfScenario.cpp`, `scenario-spf`/`scenario-spf-legacy` are **LEGACY_TEST_ONLY** preserved as historical regression; canonical v2 boundary never calls them and has no automatic fallback.

### Verified behavior (schema validity and state machine are separate layers)

- 26/26 canonical fixtures unchanged (10 positive valid; 16 negative rejected with expected path/keyword from manifest).
- 14/14 canonical behavioral scenarios executed through the real C++ adapter/ledger (SPF Python state machine not invoked): valid lifecycle measured credit, duplicates/idempotency, stale/missing epoch, unsupported versions, locality mismatch, protected support release denied, mandatory over cap refusal (all required unsatisfied, zero optional), optional aging mandatory-first, peak overflow/mandatory conflict, owner-conflict cancel, late ACK after cancel/expire, failed transition no credit, capacity shrink overcommitted no new allocations, stale ACK/reconcile state guards.
- 6/6 additional SAR regressions: simultaneous pending offers limited peak, duplicate IDs with changed owner/payload no mutation/double credit, incompatible units no implicit conversion, estimated savings never credited as measured, SAR-generated canonical DECISION serialization/roundtrip, wire boundary rejects schema-invalid fixture before ledger side effects.
- Generated SAR messages: canonical `DECISION` with `owner_role=SAR`, `decision_outcome` separate from `lifecycle_state`, `physical_caps_modified=false`, `protected_support_released=false`, `automatic_actuator=false`, validated against canonical schema.
- Source audit confirms no `ActuatorRegistry`/`MockActuator`/`AdaptiveController`/physics/UE call in canonical adapter; `actuator_grant=NONE_IN_THIS_GATE`, `automatic_actuator=false`.

### Migration coverage

- `INC-001..INC-012` and 8 migration actions traced in `Evidence/spf-adapter-v2.json` (`migration_coverage`); SPF `spf-sar-migration-packet.json` remains **PARTIAL** and unmodified by SAR.
- Remaining: independent cross-repo verification/acceptance; runtime bridge/transport and actuator are separate owner-approved gates and are NOT implemented here.

## SAR-SPF-AUDIT-REMEDIATION-1: canonical SPF-SAR-2.1 remediation (contract-only, 2026-12-16)

Local status: **`SAR_REMEDIATION_VERIFIED_LOCAL`**. `SAR_SCHEMA_MATCH=false` (not claimed); `runtime_integration=false`; `actuator_grant=NONE_IN_THIS_GATE`; `automatic_actuator=false`.

- Pinned SPF: `433341086bc3736dafd903958c085bda9c60a774` (tag `spf-sar-contract-v2.1`, independently resolved exact); old pin `68edae4...` retained. Vendored byte-exact 61 entries under `Data/SPFContract/v2.1/`; old v1.0/v2.0 immutable; `.gitattributes` scoped `Data/SPFContract/** -text, Reference/** -text and HistoricalResearch/** -text` prevents EOL normalization; historical SAR blob defect `c458...` recorded and fixed.
- Current public wire boundary: `Core/python/sar/spf_contract_v21.py::V21Session.apply_wire` and `CLI/sar.py spf-v21-session` (strict UTF-8 JSON parse -> v2.1 schema -> operation/message_type route -> trusted owner/authority/provider -> semantic checks before mutation; result schema + DECISION schema validated). Trusted local ops: `apply_local` (`reserve_offer`, `mark_pending`, `refresh_epoch`) requiring trusted SPF authority. No unvalidated raw Python mutation methods.
- `sar-core spf-v2-session` is **disabled** (exit 2 `LEGACY_V2_SESSION_DISABLED` before reading stdin/mutation). Historical v2.0 C++ ledger is retained only as explicit test-only `spf-v2-session-legacy` / historical `sar.spf_contract_v2` module, isolated from v2.1; legacy UE shadow adapter untouched/disconnected. No automatic fallback.
- Verified: 50/50 fixtures (14+/36-; 36 parsed / 14 raw), legacy v1 defect 2 errors reproduced, 23/23 state-machine scenarios + D-14 conformance, D-01..D-14 remediation checks, 8 seeded deterministic sequences, C++ 23/23, Python 54/54; cross-repo audit PASS.
- Scope: contract-only sequential in-process; MEMORY/MB accounting only (unsupported kinds/units fail closed; fractional accounting rejected); offline trusted-context model only (no runtime auth/transport); no UE run/runtime bridge/actuator. Evidence: `Evidence/spf-adapter-v21.json`, `Evidence/spf-adapter-v21-cross-repo.json`, baseline files, `SPF-SAR-AUDIT-REMEDIATION-1-REPORT.md`.
- Next: fresh independent audit using exact final SAR commit and SPF pin; global `SAR_SCHEMA_MATCH` not auto-granted. v2.0 sections above remain historical.
