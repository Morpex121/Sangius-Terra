# WGS-INTEGRATION-READINESS-1 — REPORT

## Verdict

**`WGS_INTEGRATION_HANDOFF_READY_LOCAL`**

Local handoff package is complete and reproducible; this does **not** mean
runtime readiness, production acceptance, or independent acceptance. All
external unresolved blockers remain open and are listed with owners below.
No UE build/editor/Monolith/cook/heavy slot was executed; no production C++,
catalog, saves, engine/config or foreign worktree was modified; `master_merge=false`.

## Baseline / I01

- Worktree `C:/Users/Hasee/Desktop/projekt/Game-WGS`, branch
  `terralab/wgs-genesis-foundation-1`, HEAD
  `0bd059c0fa53e45b94a4e77b71f8a6c951511254` (expected, match); ancestry to
  `3e5b0c36...`, `ea071e20...`, `8f313ba2...` verified; worktree clean before
  gate edits.
- Existing **49 Python tests PASS** (exit 0, 40.035 s, log
  `tools/wgs/evidence/integration_readiness_reference_tests_49.log`);
  `check_world.py` PASS (exit 0, 3.234 s, log
  `integration_readiness_check_world.log`; seed 1337, raster hash
  `12188749168393421555`, anchors 10/0 fails, water 3/0 fails).
- Golden bytes unchanged: mixed plan `f2aa4dc7...`, projection `7a00104b...`;
  water plan `a62935aa...`, projection `9ad81e39...`; metal plan
  `fc12833f...`, projection `f629074b...`; Game catalog `cc40118c...`.
- Protected 70-file manifest changed=[]; 156 tracked old evidence/golden/
  fixture/data files changed vs HEAD=[]; old raw evidence preserved.
- Native PASS remains scoped **only** to exact `ea071e20` (3 builds exit 0,
  4 WGS + 6 terrain tests, nullRHI; 2x191 pre-existing warnings separately
  recorded; 2 test-only fixes documented). New sandbox commit `0bd059c0` is
  **source-only** (3 tests prepared, 0 compiled/run; `BLOCKED_OWNER_SLOT` +
  `BLOCKED_SHAPE_CONTRACT`). No PASS transferred to new HEAD.

## I01–I08 results

| Check | Status | Evidence / result |
|---|---|---|
| I01 freeze baseline/evidence | **PASS** | `integration_readiness_preflight.json`, reference logs, `integration_readiness_protected_hashes.json`, scope; observed/tested/proposed/blocked/NOT RUN separated in manifest |
| I02 dependency inventory | **PASS (with explicit UNKNOWN)** | 13 rows in `integration_readiness_dependencies.json` + `DEPENDENCY-MATRIX.md`: WMS `1d486f9b`/accepted R2 `89026028`/review `1156002c`/R3 blocked; SPF current HEAD `d737d47a` materials `4d1e1bbb...`/schema `e2fed2fa...`; SPF historical pin `433341...` currently **UNKNOWN_MISSING_AT_COMMIT** (cat-file missing) preserved prior evidence only; AM/TerraLab Playable `69e0c0db`; Terrain/Water `0bd059c0`; SAR `20b3162c` schema `880c6fa2...`; ARS-02 `7b42032c` partial lease blocked + ARS-01 `b4a31052`; LOD/SIM-LOAD; Assets/visual `2b099ffb`; Playable `69e0c0db`; master `9058f15d` |
| I03 integration interface package | **PASS (candidate/proposal)** | `wgs-integration-readiness-manifest.json` + `INTERFACE-MANIFEST.md`: inputs/outputs, canonical serialization/versioning/cross-platform gap, 45 feature rows (`mixed_lab` 15, `water_lab` 10, `metal_lab` 10) with stable ID/provenance/source hashes/units/ownership/required target API/required receipt/unsupported fields/loss-error budget/cleanup/acceptance vector; mixed mapping preserved `MAPPED=0/DESCRIPTOR_ONLY=1/UNSUPPORTED=14`; exclusion manifest mandatory proposal not ratification, negative vectors/plan hash link documented |
| I04 material authority | **PASS (evidence package; authority NOT RESOLVED)** | 5286x38 full comparison preserved; raw hashes Game `cc40118c...` vs SPF `4d1e1bbb...`; CRLF/LF representation-only normalization; 0 semantic mismatches; units PARTIAL (21 explicit / 5 ambiguous / 12 unitless); ResolutionReceipt candidate with exact pins/typed fields/unit status/provenance/fail-closed; integrity vs authorization separated; actual receipts UNTRUSTED_AUTHORITY; owner fields in `CONTRACT-GAPS.md`; no new catalog copied |
| I05 WMS transaction handoff | **PASS (candidate protocol; WMS NOT RUN)** | `TRANSACTION-RECOVERY.md`: authority query/intent-reservation/staging/validation/commit-publication/recovery, binding world/region/namespace/revision/epoch/fence/plan/recipe/material/exclusion/request, real DurableStore gaps, crash-window matrix, forbidden double-create/back-to-virgin/replay/stale/forged/resurrection, test vectors; exact-repeat noop != grant; synthetic receipt never grant; no WMS API implemented |
| I06 physical materialization handoff | **PASS (blocker/handoff; native NOT RUN)** | `CONTRACT-GAPS.md` §2 + existing sandbox evidence: FVolume AABB-only/no exact occupancy/material id/enthalpy; MakeLakeVolume hardcodes 293.15 K vs fixture 283 K; oracle area `7.0685834705770345 m²`, volume `3.5342917352885173 m³`, mass `3534.2917352885173 kg`, wrong AABB mass `4500 kg`; corner outside disc inside box; boundary/overlap/region-spanning/cleanup; dry Copper `MaterialLabFixture::SpawnBody` alternative prerequisites; 3 sandbox tests source-only + future build/regression commands; energy formula not invented |
| I07 integration sequence/acceptance | **PASS (plan only)** | `ACCEPTANCE-MATRIX.md` + `MERGE-PLAN.md`: DAG, 6 vertical stages (handoff -> dry object -> water -> WMS persistence -> mixed_lab -> D3D12/Playable), prerequisites, exact tests, observable results, owners, expected failure diagnostics; merge/cherry-pick order of 8 WGS commits, conflict watch paths/symbols, ratification order, rollback/stop criteria; no general orchestrator claimed |
| I08 final handoff | **PASS (local)** | `Game/docs/WGS-INTEGRATION-READINESS-1/` contains required `INTEGRATION-HANDOFF.md`, `DEPENDENCY-MATRIX.md`, `CONTRACT-GAPS.md`, `TRANSACTION-RECOVERY.md`, `ACCEPTANCE-MATRIX.md`, `MERGE-PLAN.md`, `REPORT.md` + `INTERFACE-MANIFEST.md` + machine manifest; internal consistency validation in `integration_readiness_manifest_check.json`; scope outside=[]; protected ok; one scoped commit |

## Scope / evidence / commit

- Allowed scope used: `tools/wgs/**` (minimal scope-prefix updates in 8 own
  checkers/tests + new evidence files) and new
  `Game/docs/WGS-INTEGRATION-READINESS-1/**`; no C++/production edits.
  `integration_readiness_scope.json`: outside_scope=[], c_plus_plus_changed=[],
  old tracked files changed=[].
- `integration_readiness_side_effects.json`: no native build/editor invoked by
  gate; native binary SHA unchanged `f03beb55...`; foreign ARS build observed
  read-only and not touched/killed.
- Raw evidence: `tools/wgs/evidence/integration_readiness_{preflight,dependencies,manifest_check,protected_hashes,scope,side_effects,result}.json`,
  `integration_readiness_reference_tests_49.log`,
  `integration_readiness_check_world.log`.
- Machine handoff manifest:
  `Game/docs/WGS-INTEGRATION-READINESS-1/wgs-integration-readiness-manifest.json`.
- Single atomic scoped commit at finalization (see git log; no merge/push).

## Remaining blockers and owners (all open; handoff does not ratify)

| Blocker | Owner | Status / detail |
|---|---|---|
| `B-MAT-AUTH` | Project + Game catalog + SPF authority owner | `WGS_CATALOG_AUTHORITY_RESOLVED=NOT RESOLVED`; rows equal but 5 ambiguous/12 unitless units unresolved; no ratified authority policy |
| `B-WMS-CONTRACT` | WMS owner + project owner | `wms_contract_ratified=false`; no WGS provider/namespace/receipt binding/transaction protocol; current WMS handoff open B1/C1/D1/D2/E1/F/PROV-1 |
| `B-WATER-SHAPE` | Terrain/Water + AM/SPF physics + project owner | `BLOCKED_SHAPE_CONTRACT`: AABB-only FVolume, no occupancy/material id/enthalpy, 293.15 vs 283 K; AABB WaterBridge forbidden for disc birth |
| `B-AM-THERMAL` | AM/thermal owner | Open Playable thermal anomalies; no owner-approved shape/initial-temp/energy contract |
| `B-EXCLUSIONS` | Author/level + project owner | `wgs.exclusions.manifest/1` candidate only; mandatory-apply/attestation/touch/capsule decisions pending |
| `B-SAR-RUNTIME` | SAR owner + project owner | `SAR_SCHEMA_MATCH=false`; runtime/actuator not authorized; independent audit pending |
| `B-LOD-ASSETS-PLAYABLE` | LOD/Assets/Playable/ARS owners | No WGS LOD/Asset/Playable runtime integration; ARS-02 runtime/LOD blocked; Playable owner acceptance pending; placeholder `placeholder:lab_platform` unresolved |
| `B-OWNER-SLOT` | Project owner | No `OWNER_SLOT_GRANTED` for new native build/runtime; sandbox 3 tests source-only; native PASS only `ea071e20` |

## Permanent flags

`production_generation_enabled=false`, `automatic_world_mutation=false`,
`actuator_grant=NONE_IN_THIS_GATE`, `automatic_actuator=false`,
`master_merge=false`, `WGS_CATALOG_AUTHORITY_RESOLVED=NOT RESOLVED`,
`wms_contract_ratified=false`, `SAR_SCHEMA_MATCH=false`, production mapping
`MAPPED=0/DESCRIPTOR_ONLY=1/UNSUPPORTED=14`, exclusion/water contracts
`NOT RATIFIED / NOT INTEGRATED`; WGS WMS/SPF/SAR/LOD/Asset/UE runtime, real
save, cross-platform determinism, D3D12/RHI `NOT RUN`; no native build/editor
run in this gate.

## Exact handoff path

**`Game/docs/WGS-INTEGRATION-READINESS-1/INTEGRATION-HANDOFF.md`**
(machine manifest: `Game/docs/WGS-INTEGRATION-READINESS-1/wgs-integration-readiness-manifest.json`).

Integrator can immediately reproduce 49 Python tests/check_world, inspect
manifest/dependencies, and plan owner approvals; any build/runtime/merge
requires explicit owner authorization and new slot. Stop after commit; next gate
not started.
