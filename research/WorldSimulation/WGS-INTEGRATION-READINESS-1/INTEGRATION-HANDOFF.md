# WGS INTEGRATION HANDOFF — single entry point for Codex

**Gate:** `WGS-INTEGRATION-READINESS-1`
**Verdict:** `WGS_INTEGRATION_HANDOFF_READY_LOCAL`
**Meaning:** handoff package is complete and reproducible **locally**; it is
**not** runtime readiness, **not** production acceptance and **not**
independent acceptance. All unresolved external contracts remain open.

## 1. Baseline (frozen read-only context)

- Worktree: `C:/Users/Hasee/Desktop/projekt/Game-WGS`
- Branch: `terralab/wgs-genesis-foundation-1`
- HEAD: `0bd059c0fa53e45b94a4e77b71f8a6c951511254`
- Game master baseline: `9058f15d63cf09731f010c7a13bc63494ad06069`
  (WGS branch is based on it; master is untouched and has no
  `Game/Source/Game/WMS/` directory).
- Ancestry verified: `3e5b0c36460cf5ea2b0aaeee4129daf31f25712d`,
  `ea071e20de83dad060a3d2e422b0d7575c9ea1d2`,
  `8f313ba28812d8dffe43fb21076f312f136a34d9`.
- Previous native PASS is scoped **only** to exact `ea071e20...`:
  `GameEditor Development Win64`, 3 builds exit 0, 4 WGS + 6 GEN-1/terrain
  tests PASS under `-nullrhi`, 2x191 pre-existing asset warnings recorded,
  2 test-only harness fixes. It is **not** transferred to `0bd059c0` or any
  new binary.
- New native sandbox commit `0bd059c0` is **source-only**: 3 automation tests
  prepared, not compiled/run; blockers `BLOCKED_OWNER_SLOT` and
  `BLOCKED_SHAPE_CONTRACT`.
- Pinned golden: mixed plan `f2aa4dc763abda75d7279d05673feca17a0ee148e60ed2a13d1ca8d06144224d`,
  projection `7a00104bbb80591ddba7bbdfe0f9910f384e1c7c76807b05ffc4fec368461b6e`;
  water plan `a62935aa...`, projection `9ad81e39...`; metal plan
  `fc12833f...`, projection `f629074b...`; Game catalog
  `cc40118c...`; SPF historical pin `433341086...` / normalized material blob
  `4d1e1bbb...`. Exact pins are in `wgs-integration-readiness-manifest.json`.
- Existing 49 Python tests + `check_world.py` are the regression baseline for
  this handoff; raw logs are under `tools/wgs/evidence/integration_readiness_*`.

## 2. Read order / artifact map

1. `REPORT.md` — I01–I08 evidence/status summary and verdict.
2. `DEPENDENCY-MATRIX.md` — current immutable commits, symbols, hashes,
   owners, compatibility, missing contracts (foreign worktrees read-only).
3. `CONTRACT-GAPS.md` — material authority/ResolutionReceipt, water/shape
   blocker, exclusion manifest, canonical/versioning/cross-platform gaps.
4. `TRANSACTION-RECOVERY.md` — candidate WMS region-birth protocol,
   crash-window matrix, real WMS gaps, forbidden cases and test vectors.
5. `ACCEPTANCE-MATRIX.md` — vertical-slice sequence, exact tests,
   observable results, owners, expected failure diagnostics.
6. `MERGE-PLAN.md` — DAG, commit order, conflict watchlist, rollback/stop rules.
7. `INTERFACE-MANIFEST.md` — WGS input/output manifest and all 45 feature
   rows (`mixed_lab` 15, `water_lab` 10, `metal_lab` 10).
8. `wgs-integration-readiness-manifest.json` — machine-readable single source
   for pins/statuses/dependencies/features/blockers/evidence.

Existing WGS artifacts (reference, do not duplicate/rewrite):

- `Game/docs/WGS-GENESIS-FOUNDATION-1/` — reference planner/contract.
- `Game/docs/WGS-TERRALAB-READONLY-ADAPTER-1/` — read-only projection adapter.
- `Game/docs/WGS-NATIVE-READONLY-HARNESS-1/` — source-only native harness.
- `Game/docs/WGS-REFERENCE-REMEDIATION-1/` — remediations, R04 exclusions and
  R05 water eligibility candidates.
- `Game/docs/WGS-NATIVE-VERIFICATION-1/` — actual native build/test evidence
  on `ea071e20` only.
- `Game/docs/WGS-MATERIALIZATION-CONTRACT-1/` — material reconciliation,
  WMS handoff, water handoff, preparation-only prototype.
- `Game/docs/WGS-NATIVE-MATERIALIZATION-SANDBOX-1/` — source-only sandbox
  capability probe + shape blocker/report.
- Code/tests: `tools/wgs/wgs_ref/`, `tools/wgs/run_*.py`,
  `tools/wgs/tests/`, `tools/wgs/golden/`, `tools/wgs/fixtures/`,
  `tools/wgs/evidence/`.
- Test-only C++ (not compiled/run in this gate):
  `Game/Source/Game/Terrain/StTerrainWgsNativeReadonlyHarnessTests.cpp` and
  `Game/Source/Game/Terrain/StTerrainWgsNativeMaterializationSandboxTests.cpp`.

## 3. What the integrator can do immediately (no UE slot)

- Read-only reproduce reference baseline:
  ```powershell
  cd C:/Users/Hasee/Desktop/projekt/Game-WGS
  python -m unittest discover -s tools/wgs/tests -p test_*.py -v
  python Game/docs/data/world/check_world.py
  ```
  Expected: 49 tests OK, `check_world.py` PASS; pinned golden/projection hashes
  match manifest; no production/UE changes.
- Run read-only validators without generation/apply:
  `python tools/wgs/run_wgs.py selftest`, `python tools/wgs/run_terralab_adapter.py selftest`,
  `python tools/wgs/remediation_runner.py verify` (existing reference runners;
  do not add another planner).
- Inspect `wgs-integration-readiness-manifest.json`,
  `tools/wgs/evidence/integration_readiness_dependencies.json`, and existing
  evidence; verify feature accounting `MAPPED=0/DESCRIPTOR_ONLY=1/UNSUPPORTED=14`
  for historical `mixed_lab`.
- Prepare private integration branch/worktree and ownership decision requests
  (see `MERGE-PLAN.md`, `ACCEPTANCE-MATRIX.md`).

## 4. What requires explicit owner approval / cannot be done now

- Any UE build/editor/Monolith/cook/heavy slot: **no slot granted** for this
  gate; new native tests (including 3 sandbox tests) are source-only.
- Any production apply/actuator/world mutation/save/WMS/SPF/SAR/LOD/Asset/UE
  runtime integration: flags remain false/`NOT RUN`.
- Material authority resolution (`WGS_CATALOG_AUTHORITY_RESOLVED=NOT RESOLVED`),
  WMS canonical runtime contract (`wms_contract_ratified=false`), exclusion
  manifest ratification, water shape/temperature/material/energy contract,
  AM/SPF/Terrain/Playable/ARS/Asset owners' approvals.
- Merge/push into master or foreign branches: `master_merge=false`; only an
  owner-approved private integration branch may apply the merge plan.
- Any claim of real D3D12/RHI, cross-platform determinism, save persistence,
  runtime performance or independent acceptance.

## 5. Immutable safety rules for integration

- Never edit/copy over old golden plans/projections, pinned fixtures, catalogs,
  old evidence or production source to make a check pass.
- Never use `FWaterVolumeDescriptor` AABB / `WaterBridge` mass path as a
  shape-preserving disc birth; never invent an energy/enthalpy formula without
  SPF/AM authority; never count synthetic WMS receipt as runtime grant.
- Never store synthetic TEST_ONLY fixtures as production authority; never
  convert colors/units by guess and never equate matching catalog bytes to
  authority.
- Preserve `Game/Plugins/DccMcpUnreal/**` build-generated files at HEAD; never
  commit `Game/Saved/**`, user saves, binaries, Intermediate, DDC or foreign
  worktree content.
- Before any heavy phase: verify clean expected HEAD, no foreign editor/UBT
  conflict, own worktree outputs/logs, shared engine/DDC pre/post; on conflict
  stop heavy work, never kill foreign processes.
- Stop conditions and rollback are in `MERGE-PLAN.md` §4; if any stop
  condition triggers, record evidence and stop rather than weakening a gate.

## 6. Current hard blockers (all remain open)

`BLOCKED_OWNER_SLOT` (new native build/run), `BLOCKED_SHAPE_CONTRACT` (water
`FVolume` AABB-only/no occupancy/material id/enthalpy; `MakeLakeVolume`
temperature 293.15 vs fixture 283 K), material authority unresolved
(5 ambiguous units / 12 unitless, no external ratification), WMS contract not
ratified (current WMS integration handoff also has open B1/C1/D1/D2/E1/F/PROV-1),
AM thermal anomalies/energy contract, exclusion manifest candidate not
ratified, SAR schema/runtime not matched/authorized, LOD/Assets/Playable/ARS
runtime not verified. Owners and next actions: `CONTRACT-GAPS.md`,
`ACCEPTANCE-MATRIX.md`, `DEPENDENCY-MATRIX.md`, and manifest `remaining_blockers`.
