# SPF <-> SAR INTERFACE CONTRACT v1

Status: **CONTRACT ONLY** (`Integration/SAR/spf-sar-interface.schema.json`, fixture `spf-sar-interface.fixture.json`).
No automatic physics actuator is granted in SPF-THERMAL-BRIDGE-1. SAR is not modified.

## Observed external state

`C:/Users/Hasee/Desktop/projekt/SangiusAdaptiveRuntime` exists and was read READ-ONLY. At the SPF-THERMAL-BRIDGE-1 observation time it had no git commit (`git log` reported no commits yet; files were untracked), so SPF prepared this minimal versioned schema/fixture without changing SAR. Refresh in the SPF-SPH-PRESSURE-ENERGY-REFERENCE-1 read-only audit: SAR now has commits; the external head advanced during the gate (`d3dfb268c32f315763ab5eeaef406124d77e118d` earlier, `bbed321a4012885e7138f7a50497f9ff4a917856` at final verification, recorded in `Evidence/sar-compatibility-audit.json`) with external worktree state changing during the gate (clean at final observation; not modified by SPF). SAR's own `Data/Knowledge/spf-sar-compatibility.json` records `PARTIAL_SEMANTIC_MISMATCH_CONTRACT_ONLY_NOT_RUNTIME_INTEGRATION` (no `CONTRACT_MATCH`, no runtime integration, no automatic actuator). The observed SAR contracts agree on the ownership split used here: SPF owns physical admissibility/state/required support; SAR owns planning/budget/priority/queues; Unreal/Chaos owns native execution/collision lifecycle. Known SPF fixture/schema defect recorded for a separate gate: the committed fixture uses `measured_cost.status="NOT_MEASURED_UE"` in 2 places while the committed cost.status enum allows `SYNTHETIC_ESTIMATE | MEASURED_STANDALONE | MEASURED_UE | NOT_MEASURED | NOT_APPLICABLE` (`SAR-INTERFACE-FIXTURE-ENUM-DEFECT`); fixture/schema were not changed in this gate. See `Evidence/sar-compatibility-audit.json`.

## Authority split

- **SPF** describes available physical operations, admissibility predicates, read-only physical hard caps, protected state/support, validity epoch, transition preconditions, and accepts/refuses/pends/unresolves SAR proposals.
- **SAR** may propose budget envelopes, soft targets, priority and optional adaptation options; it cannot mutate physical caps, matter/solver state, or required support.
- **Unreal/Chaos** remains owner of rigid/contact/collision lifecycle. No physics actuator is implemented by this contract.
- Residency policy is **not duplicated**: the 3D protected-support/aging policy remains in SPF research/evidence, and SAR only receives admission status/allowed optional capacity through the contract.

## Protected-support invariant (regression fixture)

`Core/python/spf/representation_3d.py` now implements and tests:
1. Mandatory required support (including dormant/sleeping bodies) is admitted deterministically every tick and is **never aged, rotated, preempted or silently released**.
2. Aging/round-robin applies **only** to optional/preload cells in remaining capacity after mandatory support.
3. If mandatory required cells exceed the hard cap, admission is explicitly `REFUSED` with reason `MANDATORY_REQUIRED_OVER_HARD_CAP`; all unsatisfied required cells are reported, optional admission is zero, and no silent release occurs.
4. Fixture metrics: 20 mandatory + 80 optional, budget 40 → mandatory stable, aging grants all 80 optional (max optional wait 3 ticks) while FIFO starves 60 optional; mandatory=60 over cap=40 → REFUSED, 60 unsatisfied required, 0 optional admitted.

## Contract fields

Schema version `1.0`: authority, validity_epoch, physical_operations, safe_adaptation_options, hard_resource_caps (read-only physical caps), soft_targets, protected_state (SPF/solver-owned, immune to SAR mutation), protected_support, transition_preconditions, decision (`ACCEPTED/REFUSED/PENDING/UNRESOLVED`, explicit accepted/refused/pending/unresolved options, `physical_caps_modified=false`, `protected_support_released=false`). Costs carry explicit units and estimated/measured status; temporary peaks and locality are explicit. No automatic physical actuator (`automatic_actuator=false`, `actuator_grant=NONE_IN_THIS_GATE`).

## SPF-SAR-CONTRACT-1: canonical v2.0 contract and migration packet (2026-12-16)

Status: **CONTRACT_VERIFIED_IN_SPF / PARTIAL migration packet**. `SAR_SCHEMA_MATCH` is **NOT claimed**; SAR must implement its adapter and validate in its own session. `ACTUATOR_GRANT=NONE_IN_THIS_GATE`, `automatic_actuator=false`, no runtime integration. SAR repository remains **READ-ONLY and untouched**; Game untouched; no UE run; no production SPH/Terra changes.

### Legacy v1.0 defect reproduced (not silently fixed)

- Real validator: `jsonschema.Draft202012Validator` **4.26.0** (MIT; open-source transitive deps pinned in `Integration/SAR/requirements-contract.txt`; no vendor code copied, project license unchanged, no paid SDK).
- `Integration/SAR/spf-sar-interface.fixture.json` against `Integration/SAR/spf-sar-interface.schema.json`: **2 errors** at `physical_operations[1].measured_cost.status` and `safe_adaptation_options[0].measured_cost.status`: value `NOT_MEASURED_UE` is outside enum `SYNTHETIC_ESTIMATE | MEASURED_STANDALONE | MEASURED_UE | NOT_MEASURED | NOT_APPLICABLE`.
- Semantics fixed in v2 language, not by a silent semantic edit: **absence of measurement is NOT zero and NOT measured savings**. Legacy `NOT_MEASURED_UE` maps to v2 `status="NOT_MEASURED"`, `environment="UE_RUNTIME"`, `value=null`, `confidence=null`, `sample_age_s=null`.
- Legacy v1.0 schema/fixture are left immutable as published version 1.0 (hashes recorded in migration packet/evidence). Fixing only that fixture would not solve the contract; v2.0 supersedes it with explicit negotiation and migration.

### Canonical v2.0 artifacts

- Schema: `Integration/SAR/spf-sar-contract.v2.schema.json` — JSON Schema Draft 2020-12; `schema_version="2.0"`, `contract_version="SPF-SAR-2.0"`.
- Fixture corpus: `Integration/SAR/v2/fixture-manifest.json` + 26 committed fixtures (10 positive, 16 negative) under `Integration/SAR/v2/fixtures/{positive,negative}/`, all validated with the real jsonschema validator; positive must pass, negative must fail at declared path/keyword.
- Behavioral corpus: `Integration/SAR/v2/behavioral-scenarios.json` — 14 independent state-machine scenarios (schema validation does NOT prove transactional correctness).
- Machine-readable migration packet: `Integration/SAR/spf-sar-migration-packet.json` (status `PARTIAL`, `sar_schema_match=false`, `runtime_integration=false`, `actuator_grant=NONE_IN_THIS_GATE`, `automatic_actuator=false`, pinned SAR commit `bbed321a4012885e7138f7a50497f9ff4a917856`, file SHA-256s, field/enum mappings, incompatibilities INC-001..INC-012, actions for SAR).
- Code/tests/evidence: `Core/python/spf/sar_contract.py`, `Tools/build_sar_contract_v2.py`, `Tests/test_sar_contract.py`, `Evidence/sar-contract-v2.json`.

### v2.0 wire contract semantics

- **Authority split**: every message carries `authority {physical_authority=SPF, budget_authority=SAR, authority_grant=NONE_IN_THIS_GATE, automatic_actuator=false}` and owner `{owner_id, owner_role SPF|SAR|UE_CHAOS}`.
- **Version negotiation**: `version_negotiation {supported_versions contains "2.0", minimum_required_version="2.0", unsupported_version_behavior="REJECT_EXPLICIT", silent_downgrade_allowed=false}`; unsupported/missing version must be refused explicitly, never silently downgraded.
- **Stable IDs**: `message_id`, `offer_id`, `transaction_id`, `decision_id`, `ack_id`, `reconcile_id`, `cancel_id`, `expiry_id`, `notice_id`; duplicate request/ACK/reconcile idempotent without extra reservation/credit.
- **Locality/representation**: `{scope WORLD|REGION|CELL|BODY|SINGLE_MATERIAL, world_id, region_id, coordinate_system, coordinate_system_version, representation_ids[], count, ids?}` with conditional requirements; representation IDs and coordinate-system version are explicit.
- **Validity epoch**: `{epoch, generation, state_revision, material_revision, model_revision, solver_revision, representation_revision, capability_revision}`; missing or stale/mismatched -> refusal.
- **Resource vector**: per-component `{kind CPU_TIME|GPU_TIME|MEMORY|IO|WORK_UNITS, unit, status, value, confidence, sample_age_s, environment, measurement_source}` in explicit phases `estimated`, `theoretical`, `measured`, `temporary_peak`, `old_resource_release`, `new_resource_resident`. Statuses: `SYNTHETIC_ESTIMATE`, `MEASURED_STANDALONE`, `MEASURED_UE`, `NOT_MEASURED`, `NOT_APPLICABLE`, `UNKNOWN`; non-measured/unknown/not-applicable require null value/confidence/sample-age. Hard caps are read-only (`read_only_physical_cap=true`); soft targets are explicitly `is_hard_limit=false`.
- **Predicates/atomicity/support**: per-offer `physical_predicates[{id,expression,required}]`, `protected_state[]`, `protected_support[]`, `transition_preconditions[]`, `atomic_transition_required=true`, `requires_reserve_before_allocate=true`; mandatory support never rotated/released, optional aging only after mandatory admitted, mandatory over hard cap explicitly refused with all required unsatisfied and zero optional.
- **Lifecycle**: separate `decision_outcome` (`ACCEPTED|REFUSED|PENDING|UNRESOLVED`) and `lifecycle_state` (`REQUESTED|RESERVED|PENDING|APPLIED_ACK_AWAITING_RECONCILE|APPLIED_RECONCILED|REFUSED|FAILED|CANCELLED|EXPIRED|UNRESOLVED`).
- **ACK vs reconciliation**: ACK has `credits_resource=false`; pending/failed ACK never credits; failure releases reservation only; reconcile requires ACK-applied state and `authoritative_provider` (`SPF|UE_CHAOS`), `credits_resource=true`, `double_credit_allowed=false`; only measured release/new/savings credit once, `theoretical_cost` is recorded and never credited.
- **Cancel/expiry/shrink**: cancel checks owner conflict, mandatory support never cancellable, optional cancel/expiry release reservation; late ACK rejected with no credit; `CAPACITY_SHRINK` sets explicit overcommitted `UNRESOLVED_EXPLICIT_NO_FORCED_DEALLOCATION_SAFE_RELEASES_ONLY`, `forced_deallocation_allowed=false`, `new_allocations_allowed_when_overcommitted=false`.
- **No arbitrary physics effects**: resource reconciliation does not grant physical effects; no runtime bridge/actuator introduced.

### Mapping table: old SPF v1.0 <-> canonical v2.0 <-> SAR mock 1.0

Machine-readable full table is in `Integration/SAR/spf-sar-migration-packet.json` (`field_mapping`, `enum_mappings`, `incompatibilities`). Summary:

| Concept | SPF v1.0 (legacy) | SPF v2.0 (canonical) | SAR mock `SAR-SPF-CONTRACT-MOCK-1.0` | Required migration / incompatibility |
|---|---|---|---|---|
| Authority | `authority{spf_owns,sar_owns,ue_chaos_owns,actuator_grant}` | authority block on every message (`physical_authority=SPF`, `budget_authority=SAR`, `authority_grant=NONE_IN_THIS_GATE`, `automatic_actuator=false`) | provider/owner fields + scenario flags; no serialized authority block | serialize authority block; no actuator (INC-001/012) |
| Version negotiation | `schema_version=1.0` only | `schema_version=2.0`, `contract_version=SPF-SAR-2.0`, explicit negotiation/reject fields | `SAR-SPF-CONTRACT-MOCK-1.0`, only provider_version nonempty check | explicit negotiate/reject; no silent downgrade (INC-001) |
| IDs/owner | none | stable message/offer/transaction/decision/ack/reconcile/cancel/expiry/notice IDs + owner | offer_id/ack_id/owner_id/provider_id only | add transaction/decision/cancel/expiry IDs and owner shape |
| Locality/representation | `{kind,unit,count,ids?}` | world/region/cell/body/material scope, world/region/coordinate system/version, representation_ids, count/ids | matter_id/region_id strings only | structured locality + representation IDs required (INC-002) |
| Resource vector | separate cost objects + resourceCap | per-component kind/unit/status/value/confidence/sample_age/environment in estimated/theoretical/measured/temporary_peak/old_release/new_resident | `SpfCostVector` scalar cpu/gpu/vram + units string + measured bool/confidence; scalar old/new/peak MB | map scalars to per-kind units, split phases, explicit status/environment (INC-003) |
| Cost status semantics | legacy fixture wrongly used `NOT_MEASURED_UE` (outside enum) | status enum + environment; `NOT_MEASURED` + `environment=UE_RUNTIME` + `value=null`; not zero/not savings | measured bool + confidence only | explicit status/environment; map legacy value per enum mapping (INC-004/011) |
| Measured vs theoretical | estimated_cost/measured_cost | resource_vector phases + reconcile measured_release/new/savings vs `theoretical_cost`; only authoritative measured credits | `Reconcile(measured_freed_mb, measured_new_mb)` once; no theoretical field | keep theoretical separate; credit measured reconciliation only (INC-004) |
| Validity epoch | epoch/tick/sequence/state_revision | epoch + generation + state_revision + material/model/solver/representation/capability revisions | uint64 epoch/current_epoch/generation/revision | add full revision strings; reject missing/stale (INC-005) |
| Predicates/protected support | predicates + protected_support block | per-offer structured predicates, protected_state/support[], atomic transition, declaration policy | precondition string + protected_state vector + mandatory bool | structured predicates/atomic transition; preserve mandatory protection (INC-006/009) |
| Temporary peak/reserve | temporary_peak cost | reserve-before-allocate + temporary_peak/old/new vectors + shrink notice | peak/old/new scalar MB; ledger reserves peak | map to vectors; preserve reserve-before-allocate and no forced dealloc (INC-010) |
| Lifecycle/decision enums | decision.status only | separate decision_outcome + full lifecycle_state | full SAR SpfStatus incl. PENDING/ACK_AWAITING_RECONCILE/APPLIED_RECONCILED/FAILED/CANCELLED/EXPIRED/UNRESOLVED | map enums without conflating ACK/reconcile (INC-007) |
| ACK/reconcile/cancel/expire | absent | typed ACK/RECONCILE/CANCEL/EXPIRE/CAPACITY_SHRINK messages + idempotency/owner conflict/late ACK | behavioral C++ methods only; no typed wire messages | add typed messages preserving behavior; SAR own session (INC-008/012) |
| Protected support invariant | mandatory_required/hard_cap/admission_status/aging_policy | policy + per-message protected support + explicit over-cap refusal with all unsatisfied | mandatory_support bool/behavior; no counters shape | preserve invariant; add counters/unsatisfied list for full schema match (INC-009) |
| Overcommitted shrink | absent | typed CAPACITY_SHRINK const flags + safe-releases-only explicit status | SetVramBudget behavior; no typed notice | add typed notice mapping; no forced deallocation/new allocations (INC-010) |

Key incompatibility list (machine-readable INC-001..INC-012 in packet): version negotiation, structured locality, cost vector/units/status model, theoretical vs measured separation, full validity epoch, predicates/preconditions, lifecycle/decision enum split, typed ACK/reconcile/cancel/expire/shrink messages, protected support shape, legacy v1.0 fixture defect, and **no SAR_SCHEMA_MATCH claim** until SAR validates its own adapter. SAR read-only pinned blob SHA-256s were verified; SAR must implement the migration in its own session; runtime bridge/actuator remains NOT implemented.

## Limits

- Contract/fixture only; no SAR integration, no runtime trust/protocol transport.
- No packaged-runtime/UE actuator claim; thermal bridge is a direct native API (`DIRECT_API_ONLY` in fixture).
- The fixture's 40-chunk/33.3 ms values are project fixture/example inputs, not universal SPF laws or measured UE timing.
- Read-only compatibility audit (`Evidence/sar-compatibility-audit.json`) notes SAR mock/Runtime schema shape mismatches and legacy v1.0 fixture cost-status defect above; canonical v2.0 supersedes legacy v1.0 but **SAR_SCHEMA_MATCH is not claimed** and SAR adapter migration remains future SAR work. Mandatory support is never aged/rotated/released and mandatory-over-cap remains explicitly REFUSED (`MANDATORY_REQUIRED_OVER_HARD_CAP`).
- Schema validation (real `jsonschema` Draft202012Validator) proves structural validity only; transactional/behavioral correctness is separately tested by the 14-scenario state machine in `Core/python/spf/sar_contract.py`; neither constitutes a runtime bridge or actuator.
