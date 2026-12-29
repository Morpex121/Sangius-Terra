# WGS-MATERIALIZATION-CONTRACT-1 — REPORT

## 1. Verdict

**`WGS_MATERIALIZATION_CONTRACT_CANDIDATE_VERIFIED_LOCAL`**

Executor-local candidate verification only; **not independent acceptance and
not production integration**. External contracts remain unratified. No native
build/editor/WMS/SPF/SAR runtime call was made in this gate; previous native
verdict `WGS_NATIVE_VERIFICATION_VERIFIED_LOCAL` remains scoped to exact
`ea071e20de83dad060a3d2e422b0d7575c9ea1d2` artifacts only.

## 2. Pins, isolation, baseline (M01)

- Worktree `C:/Users/Hasee/Desktop/projekt/Game-WGS`, branch
  `terralab/wgs-genesis-foundation-1`, HEAD
  `ea071e20de83dad060a3d2e422b0d7575c9ea1d2` matches expected; worktree was
  clean (empty `git status`) before this gate's edits; ancestry to
  `6b45ecc53fb190a9ca6623ade9bba05d0df4b7e4` and
  `8f313ba28812d8dffe43fb21076f312f136a34d9` verified.
- Previous native evidence on ea071e20 inspected:
  `native_verification_final_result.json` (`WGS_NATIVE_VERIFICATION_VERIFIED_LOCAL`),
  build evidence 3 successful builds (exit 0: 980.57 s / 38.96 s / 9.62 s),
  WGS harness 4/4 Success, GEN-1 6/6 Success, 2x191 pre-existing asset
  warnings (`ChunkDeterminism/ChunkSeam/ChunkWaterDescriptors/ChunkMeshValid`
  0 warnings; `WorldDeterminism` 191, `WorldZoneDeterminism` 191 — actual
  missing project content meshes/InputActions warnings, recorded as baseline
  and not fixed/masked), 2 test-only fixes documented
  (`FPlatformMisc::GetSHA256Signature` Windows assertion -> self-contained
  SHA-256; material_id validator strengthening), failing repro evidence
  present. No native execution repeated.
- Dependency table with paths/symbols/commits/blob/hashes/scope/ratification:
  `tools/wgs/evidence/materialization_dependencies.json`.
- Gate-start 41 existing reference tests PASS (exit 0) and `check_world.py`
  PASS (exit 0); exact commands/logs in `materialization_baseline.json`.

## 3. M01–M07 results and exact command runs

| Check | Status | Evidence / actual result |
|---|---|---|
| M01 baseline/native evidence + dependency table | **PASS** | `python tools/wgs/run_materialization_contract.py baseline` exit 0, 37.48 s, log `materialization_cmd_baseline.log`; 41 existing tests PASS (exit 0, 48.657 s in that run), `check_world.py` PASS (exit 0, 4.223 s); 3 builds / 4+6 tests / 2 fixes verified from preserved native evidence; 19-entry dependency table written; baseline warnings separated. |
| M02 material authority / full catalog reconciliation | **PASS (candidate; authority NOT RESOLVED)** | `... materials` exit 0, 2.727 s. Full 5286x38 comparison: ID sets/order equal, 0 duplicates, 0 raw field/typed/category/phystype/thermal-mechanical mismatches; byte difference is CRLF-vs-LF representation only (normalized SHA-256 equal `4d1e1bbb...`). Units comparison **PARTIAL** (21 explicit / 5 ambiguous catalog units (`elec`, `lifedrain`, `memory`, `timeres`, `dielectric_strength`) / 12 unit-less) because no ratified machine-readable Game unit schema; no conversion/guessing. Six used rows equal raw; actual ResolutionReceipts `UNTRUSTED_AUTHORITY`/row FOUND, `runtime_grant=false`; `WGS_CATALOG_AUTHORITY_RESOLVED=NOT RESOLVED`. Details `MATERIAL-RECONCILIATION.md`, `materialization_material_reconciliation.json`. |
| M03 WMS candidate handoff/binding | **PASS (candidate; WMS NOT RUN)** | `... wms` exit 0, 0.967 s. Immutable pin `89026028328ef287a6b189b829c6162c6d2096b6` inspected read-only via git objects; review archive `1156002c...` is review-only (26 paths under `docs/WMS/WMS-01B-R2/review/`), archived `WMS_01B_INDEPENDENT_ACCEPTED_SCOPED` scoped to storage core. Actual API `wms::DurableStore::Open/Commit/VerifyReceipt`, `Receipt` fields/constants/codes recorded; gaps declared owner decisions. Candidate request/receipt binding + synthetic TEST_ONLY fixture (`wms_test_only_valid_evidence.json`) verified; evaluate always `materialization_allowed=false`/`runtime_grant=false`; exact repeat only `EXACT_REPEAT_NOOP`, not permission. `wms_contract_ratified=false`, `WGS_WMS_RUNTIME_INTEGRATION=NOT RUN`. Details `WMS-HANDOFF.md`, `materialization_wms_handoff_evidence.json`. |
| M04 geometry/exclusions/15-feature mapping + water handoff | **PASS (candidate)** | `... mapping` exit 0, 2.977 s. 15/15 features accounted/provenance; status counts unchanged **MAPPED=0 / DESCRIPTOR_ONLY=1 / UNSUPPORTED=14**; all 15 rows have shape/params, target or NONE, owner, required input, expected side effects, invariant, next test, blocker, required receipts (`FEATURE-MAPPING.md`, `materialization_feature_mapping.json`). Water handoff: exact disc center (4000,4000), r=1500 mm; bounds search-only; flat fixture area `7.0685834705770345 m²`, AABB `9 m²`, excess `0.27323954473516276`; depth 500 mm/density 1000 -> volume `3.5342917352885173 m³`, mass `3534.2917352885173 kg`; independent second vector and zero/negative/nonfinite/overflow/unknown-shape/region-spanning/overlap/uncertainty negatives; energy deferred to authoritative SPF/AM contract; no variable-bottom flat formula; `physical_apply_allowed=false`. Exclusions candidate validates; negatives fail as expected (`materialization_water_shape_handoff.json`). |
| M05 preparation-only boundary | **PASS (TEST_ONLY, no payload)** | `... prepare` exit 0, 0.381 s. Deterministic `wgs.materialization-preparation.candidate/1` report for 15 features; repeated build hash identical; `status=PREPARATION_VALID_TEST_ONLY`; integrity/representability true, authority false; every feature has ID/source hash/required subsystem/diagnostics/blockers/required external receipts; `physical_apply_allowed=false`, `production_authorized=false`, `executable_payload_allowed=false`, `application_performed=false`, no executable payload field, no fake success receipt; negative inputs fail closed whole-plan (`PROJECTION_HASH_MISMATCH`, bad material receipt, missing/invalid exclusions, cross-world WMS, unknown kind). `materialization_preparation_report.json`. |
| M06 acceptance/evidence/scope | **PASS** | `... verify` exit 0, 48.296 s, log `materialization_cmd_verify.log`: existing 41 tests **41 OK** exit 0 (38.507 s, unchanged count), new targeted tests **8 OK** exit 0 (4.74 s), `check_world.py` PASS (exit 0, 3.206 s); protected 70-file manifest changed=[]; 78 tracked old evidence/golden/fixture/data files changed vs HEAD=[]; scope outside=[], no production/C++ paths touched; no native apply token hits in new Python; native binary SHA unchanged `f03beb55...`; git-scope only (not global filesystem guarantee). Evidence: `materialization_scope.json`, `materialization_protected_hashes.json`, `materialization_side_effects.json`, `materialization_result.json`. |
| M07 handoff/stop | **PASS** | Owner decision table in §5; first sandbox slice design only, NOT implemented/run (`NEXT-NATIVE-SLICE.md`, `materialization_next_native_slice.json`); no next gate started. |

Exact per-command exit code/wall time/log hash:
`tools/wgs/evidence/materialization_command_runs.json` (baseline/materials/wms/
mapping/prepare/verify all exit 0; 37.48 / 2.727 / 0.967 / 2.977 / 0.381 /
48.296 s; individual logs `materialization_cmd_*.log`).

## 4. Candidate contracts and flags

- Material reconciliation `wgs.material-reconciliation.candidate/1` (rows full
  equal, units PARTIAL); ResolutionReceipt
  `wgs.material-resolution-receipt.candidate/1`; policy schema
  `wgs.material-authority-policy.candidate/1` (TEST_ONLY fixtures marked and
  never runtime grants; no fallback/alias/new MaterialId).
- WMS request/receipt candidate `wgs.wms-materialization-request.candidate/1` /
  `wgs.wms-materialization-receipt-binding.candidate/1`; synthetic TEST_ONLY
  contract evidence schema `wgs.wms-contract-evidence.candidate/1`.
- Water handoff `wgs.water-shape-handoff.candidate/1` + candidate shape
  contract `wgs.water-shape-contract.candidate/1` (not integrated).
- Preparation report `wgs.materialization-preparation.candidate/1`.
- R04 `wgs.exclusions.manifest/1` remains `CONTRACT_CANDIDATE / NOT RATIFIED /
  NOT INTEGRATED`; water shape contract remains candidate; no `wgs.plan/1`
  change; golden bytes unchanged.

Permanent flags: `production_generation_enabled=false`,
`automatic_world_mutation=false`, `actuator_grant=NONE_IN_THIS_GATE`,
`automatic_actuator=false`, `master_merge=false`,
`WGS_CATALOG_AUTHORITY_RESOLVED=NOT RESOLVED`,
`wms_contract_ratified=false`, `WGS_WMS_RUNTIME_INTEGRATION=NOT RUN`,
`WGS_SPF_RUNTIME_INTEGRATION=NOT RUN`, `WGS_SAR_INTEGRATION=NOT RUN`,
`WGS_LOD_INTEGRATION=NOT RUN`, `WGS_ASSET_LIBRARY_INTEGRATION=NOT RUN`,
`WGS_UE_RUNTIME_INTEGRATION=NOT RUN`, `WGS_REAL_WORLD_SAVE_INTEGRATION=NOT RUN`,
`SAR_SCHEMA_MATCH=false`, `water_shape_contract_ratified=false`,
`exclusions_manifest_ratified=false`, `native_build_or_editor_run_in_gate=false`,
cross-platform determinism / real D3D12 RHI / first sandbox slice
implemented-or-run = `NOT RUN`/false. No user saves, production call sites,
Terrain/WaterBridge, catalogs, WMS/SPF/SAR/LOD/Asset runtime, merge or push.

## 5. M07 owner decisions required (compact table)

| Area | Who must approve | Decision needed | Current status / blocker |
|---|---|---|---|
| Material authority (Game vs SPF) | Project owner + Game catalog owner + SPF authority owner | Ratify one catalog/authority policy or keep split; define unit schema and whether SPF pin is reference only; approve `ResolutionReceipt` authority policy | `WGS_CATALOG_AUTHORITY_RESOLVED=NOT RESOLVED`; rows semantically equal after line-ending normalization, units PARTIAL; all actual receipts UNTRUSTED_AUTHORITY |
| WMS interface/receipt semantics | WMS owner + project owner | Ratify WMS canonical runtime contract; decide WGS provider/namespace extension, request_id/plan/material/exclusions receipt fields, region lifecycle/virgin/edited/deleted/empty reporting, exact-repeat vs rematerialization, separate materialization prerequisite receipt vs COMMIT_RECEIPT | WMS-01B-R2 `89026028...` independent accepted scoped storage core only; `wms_contract_ratified=false`; WMS runtime NOT RUN; candidate synthetic evidence only |
| Exclusion manifest | Author/level owner + project owner | Ratify/revise `wgs.exclusions.manifest/1` (mandatory apply? boundary-touch/clearance/capsule semantics, attestation, plan/2 embedding) | `CONTRACT_CANDIDATE / NOT RATIFIED / NOT INTEGRATED`; absence blocks preparation eligibility; mixed manifest validates, negatives fail |
| Shape-preserving water + terrain ownership | Terrain/Water owner + AM/SPF physics owner + project owner | Ratify exact shape/depth/bottom/surface/temperature/material/energy contract, terrain relief integration, region-spanning/overlap/owner semantics, no flat-formula for variable bottom; approve terrain-step/surface owner contracts | Water remains DESCRIPTOR_ONLY (`BoundsCm/SurfaceZCm` lossy, +27.3% flat fixture excess); no SPH/REST/WaterBridge; energy/physics contract deferred; terrain owner absent |
| First sandbox slot (next gate, not started) | Project owner | Explicit new isolated UE build slot + resource budget for single water_body transient test-only slice; previous slot not inherited | Design only in `NEXT-NATIVE-SLICE.md`; no UE build/editor/automation executed this gate |

## 6. Evidence map

New docs: `REPORT.md`, `MATERIAL-RECONCILIATION.md`, `WMS-HANDOFF.md`,
`FEATURE-MAPPING.md`, `NEXT-NATIVE-SLICE.md`,
`wgs-materialization-contract-gates.json`.
New code/tests/runner: `tools/wgs/wgs_ref/material_reconciliation.py`,
`tools/wgs/wgs_ref/materialization_preparation.py`,
`tools/wgs/run_materialization_contract.py`,
`tools/wgs/tests/test_materialization_contract.py`,
`tools/wgs/fixtures/materialization/wms_test_only_valid_evidence.json`.
New evidence under `tools/wgs/evidence/materialization_*` (all old evidence,
golden, fixtures and catalogs preserved byte-identical).
