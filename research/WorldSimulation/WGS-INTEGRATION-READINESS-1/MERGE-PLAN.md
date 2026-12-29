# MERGE-PLAN — DAG, conflict watchlist, ratification order, rollback

**No merge/cherry-pick/push was performed and none is authorized by this
handoff.** Integrator Codex must use an owner-approved private branch/worktree
and sequential slot. `master_merge=false`.

## 1. WGS commit lineage (based on master `9058f15d`)

`09ce29eb` (foundation) -> `95de6fd3` (adapter) -> `44402056` (source harness)
-> `8f313ba2` (reference remediation) -> `6b45ecc5` (verification preflight)
-> `ea071e20` (actual native verification; PASS scoped only here) ->
`3e5b0c36` (materialization contract/preparation) -> `0bd059c0` (native sandbox
source-only capability probe; current HEAD).

Diff vs master `9058f15d`: 175 files, all under `tools/wgs/**`,
`Game/docs/WGS-*/**`, plus exactly two new test-only C++ files:
- `Game/Source/Game/Terrain/StTerrainWgsNativeReadonlyHarnessTests.cpp`
- `Game/Source/Game/Terrain/StTerrainWgsNativeMaterializationSandboxTests.cpp`
No production source, config, targets, Build.cs, Content, catalogs, saves or
existing fixtures/golden modified by WGS branch.

## 2. Dependency DAG (proposed; owners must ratify)

```
Game master 9058f15d + WGS branch 0bd059c0 (docs/tools/test-only)
  ├─> [0] Handoff local validation (49 Python tests, check_world, manifest)
  ├─> [1] AM/Asset/Library 3D shape/height contract + MaterialLab API
  │        └─> Dry Copper stock transient slice (owner slot)
  ├─> [2] Terrain/Water + AM/SPF shape-preserving water/temp/material/energy contract
  │        └─> Water exact-disc transient slice (owner slot)
  ├─> [3] WMS canonical runtime contract + WGS provider/namespace/receipt
  │        + transaction intent/staging/publication/recovery protocol + B1..PROV-1 closure
  │        └─> WMS initial-region persistence slice (owner slot)
  ├─> [4] Exclusion manifest ratification + per-feature target APIs
  │        + material authority policy + asset placeholder resolution
  │        └─> mixed_lab full materialization (after 2+3)
  └─> [5] Playable/ARS/LOD/Asset real runtime + D3D12/cook/package/cross-platform
           └─> Real integrated Playable/D3D12 slice (after 2-4)
```
Stages 1 and 2 may be developed in parallel only if owners/slots allow; no
parallel heavy UE builds. Stage 3 is independent contract work until stage 2/4
needs region birth; stage 4 requires both 2 and 3. Stage 5 requires all.

## 3. Minimal merge/cherry-pick plan for Codex (do not execute in this gate)

1. Confirm owner-approved target worktree/base and clean status; record
   `base` (likely master `9058f15d` or owner's newer integration branch),
   intended integration commit, and private branch name. Do not use a foreign
   worktree or shared master directly.
2. Transfer WGS as a private integration branch based on `9058f15d` with the 8
   WGS commits above (or owner-approved equivalent); do not cherry-pick
   unrelated foreign commits. Keep two C++ test-only files under
   `Game/Source/Game/Terrain/`; no production hooks.
3. Verify transferred path set equals WGS diff allowlist (tools/wgs, WGS docs,
   two C++ files); reject any Saved/Binaries/Intermediate/Plugins build
   output/foreign content. Verify `StTerrainMaterialTests.cpp` direct
   `#include "Terrain/StTerrainInstances.h"` if foreign branches are already
   present (WMS/ARS noted unity-blob compile risk; do not drop it).
4. Run non-UE checks first: 49 Python tests, `check_world.py`, golden/protected
   hashes, manifest consistency. If fail -> stop, do not proceed to slot.
5. Integration order for owner-approved feature branches (each on its own
   private branch/commit, sequential):
   - WGS docs/tools/test-only (this branch) — zero production behavior.
   - AM/Playable/Asset prerequisite fixes as approved; re-run regressions.
   - Terrain/Water shape contract + AM/SPF contract (stage 2) only after
     owner change request accepted.
   - WMS runtime/provider/transaction (stage 3) only after contract/blockers
     resolved and independent review.
   - ARS/LOD/Asset/Playable runtime (stage 5) after owner acceptance; preserve
     existing default-off/opt-in behavior.
6. Each stage: own branch/worktree, preflight (clean HEAD, no foreign
   editor/UBT/cl conflict, own outputs/logs/reports, shared engine/DDC pre/post),
   exactly one sequential UE build/test pipeline, raw logs/reports, per-test
   outcomes, warnings separated, cleanup verification, commit only scoped
   source/docs/evidence. If conflict/unexplained error -> stop.
7. After each stage update its gate/evidence with observed data; never raise
   mapping/authority/runtime flags without real evidence; owner acceptance is
   a separate act. Merge to master only by separate explicit owner instruction
   with full regression review.

## 4. Potential conflicts / trap watchlist (paths and symbols)

- **Path overlap check:** WGS diff vs WMS current head `1d486f9b`, Playable
  `69e0c0db`, ARS-02 `7b42032c` currently shows **0 path overlap** (different
  files), but absence of path overlap does not prove semantic/build
  compatibility.
- `Game/Source/Game/Terrain/StTerrainMaterialTests.cpp`: direct include
  `Terrain/StTerrainInstances.h` needed in WMS/ARS/Playable unity contexts;
  WGS adds new Terrain test translation units, which can shift unity blobs and
  surface missing includes (historical WMS note). Keep direct include.
- `Terrain/StTerrainLabGameMode.cpp`, `Terrain/StTerrainLabTargets.cpp`,
  `StTerrainInstances.*`: WMS/Playable hooks vs materialization/fracture tests;
  preserve default-off opt-in behavior and no hidden save/writer.
- `Materials/MaterialStateComponent.*`, `MaterialProfile.*`,
  `Runes/RunePhysicsComponent.*`, `Runes/RuneCasterComponent.*`: AM/thermal,
  WMS mutation hooks, Playable cast events; WGS must remain read-only unless
  owner-approved stage changes.
- `Game/Source/Game/WMS/*`: current WMS integration branch is candidate/blocked;
  master has no WMS directory; do not import WMS under WGS provider blindly;
  reconcile `wms_storage.h`/local JSON/policy code and open blockers.
- `Game/Source/Game/ARS/*`, `Data/MaterialVisualResolver.*`,
  `Materials/MaterialVisualAuthor.*`: ARS/visual/Asset branches separate; avoid
  duplicate class/helper names and plugin/MCP build outputs.
- `Game/Plugins/DccMcpUnreal/**` generated binaries/Intermediate: never commit
  build refreshes; restore tracked plugin files to HEAD and clean only own
  generated untracked artifacts (as done in native verification).
- `Game/Saved/**`, `Game/Saved/SaveGames/**`, user saves, DDC, logs/caches:
  never transfer/delete globally; isolate/backup if smoke needs saves.
- Canonical line endings/bytes: CRLF vs LF manifests/hashes must use explicit
  canonicalization; never assume checkout bytes equal canonical blob bytes.
- Unity/C++ compile collisions: unique namespace prefixes (`WgsSandbox`,
  `WgsHarness` already used); avoid unqualified generic helper names across
  new files.

## 5. Ratification order (owner gates before claiming integration)

1. Project owner chooses private integration branch/worktree and grants UE
   slot (only for each heavy stage).
2. Material authority owners resolve Game/SPF authority + unit schema.
3. Terrain/Water + AM/SPF owners ratify shape-preserving water/occupancy/
   temperature/material/energy contract.
4. WMS owner + project owner ratify WMS canonical runtime contract, WGS
   provider/namespace/receipt binding, region lifecycle and transaction/recovery
   protocol; close B1/C1/D1/D2/E1/F/PROV-1.
5. Author/level + project owner ratify exclusion manifest mandatory/apply
   policy.
6. AM/Asset/Library, SAR, ARS/LOD, Playable owners approve their slices and
   runtime/acceptance evidence; no WGS claim substitutes for them.

## 6. Rollback / stop criteria

- Stop immediately (no reset/stash, no kill) on: unexpected HEAD or dirty
  changes outside allowed scope; foreign worktree/process conflict; no explicit
  owner slot for heavy work; missing/unreadable pinned artifact required for a
  claim; shared engine/DDC modification risk; protected/golden/catalog change
  without approved migration.
- Any fail/error or unexplained pre-test `LogAutomationTest` error -> stop,
  preserve raw log/evidence, report exact failure; never weaken assertions or
  suppress expected errors to green.
- Any authority/receipt/shape gap -> fail closed (`NOT RESOLVED`,
  `BLOCKED_SHAPE_CONTRACT`, `wms_contract_ratified=false`), never fake pass.
- Rollback: integrate only on private branch; before commit restore transferred
  files from pinned base or remove only newly added allowlisted files; after
  commit use `git revert <integration-commit-sha>` on private branch (owner
  approval before any shared-history operation). Code rollback must not delete
  user saves; restore preflight backups if test smoke wrote saves. Preserve
  all evidence/logs/pins outside git history; report residual artifacts.
- No merge/push to master, no next gate start until owner reviews handoff and
  gives explicit new authorization.
