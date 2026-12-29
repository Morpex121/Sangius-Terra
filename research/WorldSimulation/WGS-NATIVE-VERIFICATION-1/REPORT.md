# WGS-NATIVE-VERIFICATION-1 — REPORT

## 1. Verdict

**`WGS_NATIVE_VERIFICATION_VERIFIED_LOCAL`**

Explicit owner slot authorization (`OWNER_SLOT_GRANTED`) removed the previous
`BLOCKED_OWNER_SLOT` blocker. A real `GameEditor Development Win64` build of
`Game-WGS/Game/Game.uproject` succeeded, and all 10 mandatory native automation
tests executed and passed:

- 4/4 WGS harness tests: `Game.WGS.Harness.ProjectionFixture`,
  `WaterDescriptor`, `Coordinates`, `Materials` — `Success`, 0 errors,
  0 warnings, exit code 0.
- 6/6 GEN-1/world-fold tests: `Game.Terrain.ChunkDeterminism`, `ChunkSeam`,
  `ChunkWaterDescriptors`, `ChunkMeshValid`, `WorldDeterminism`,
  `WorldZoneDeterminism` — all `Success`, 0 errors, exit code 0; two tests
  emitted 191 pre-existing missing-asset warnings each (engine/project content
  warnings, not test failures).

`WGS_NATIVE_VERIFICATION_VERIFIED_LOCAL` is executor-local self-verification,
not independent acceptance or production integration. Previous
`WGS_NATIVE_READONLY_HARNESS` is superseded by the executed evidence here.

## 2. Baseline / worktree / scope

- Worktree: `C:/Users/Hasee/Desktop/projekt/Game-WGS`
- Branch: `terralab/wgs-genesis-foundation-1`
- Baseline HEAD at start: `6b45ecc53fb190a9ca6623ade9bba05d0df4b7e4`
  (ancestry to foundation `09ce29eb`, adapter `95de6fd3`, harness
  `44402056`, remediation `8f313ba2` verified).
- Game baseline: `9058f15d63cf09731f010c7a13bc63494ad06069`.
- Authorized scope kept: test-only edits to
  `Game/Source/Game/Terrain/StTerrainWgsNativeReadonlyHarnessTests.cpp`,
  new `tools/wgs/evidence/native_verification_*`, and this docs folder.
  No production source, config, target, Build.cs, Content, fixture, golden,
  catalog or old evidence was modified.
- Build refreshed tracked `Game/Plugins/DccMcpUnreal` generated files; all
  tracked plugin changes were restored to HEAD and untracked build `.old` files
  removed. Generated `Game/{Binaries,Intermediate,Saved}` are ignored and not
  committed.
- Authorized harness verification changes: SHA-256 `e40cd104...` ->
  `c1e9395619c497309c2dc7c0a22aecd973fcfd2ee6f6e49683ab4f24d2dec9e1`
  (61754 bytes).

## 3. V01–V08 / N02–N06/N09 table

| Check | Status | Actual evidence / commands |
|---|---|---|
| V01/N09 slot + isolation | **PASS** | Prebuild snapshot `native_verification_owner_slot.json`: owner slot granted; HEAD matches, worktree clean, own runtime dirs absent; no active UnrealEditor/UBT/EditorCmd/cl; MSBuild node-reuse workers idle; resources free RAM ~21.9 GB / disk 48.1 GB. Build/test outputs under own `Game-WGS/Game/{Binaries,Intermediate,Saved}`. Post isolation `native_verification_post_isolation.json`: engine binaries, engine Intermediate and global DDC file count/bytes/max mtime unchanged pre vs post; no foreign process terminated. |
| V02/N02 compile | **PASS** | Command (cwd `Game-WGS`): `dotnet "C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/DotNET/UnrealBuildTool/UnrealBuildTool.dll" -Project="C:/Users/Hasee/Desktop/projekt/Game-WGS/Game/Game.uproject" GameEditor Development Win64`. UE 5.8.4 CL 58902052, MSVC 14.50.35739. Attempt 1 exit 0 (980.57 s); attempt 2 after test-only SHA fix exit 0 (38.96 s); attempt 3 after test-only validator fix exit 0 (9.62 s). Final `UnrealEditor-Game.dll`: 10784256 bytes, SHA-256 `f03beb550de0049b7069a8adeba67fd72860953e53a80a467902eac0ff536d02`. Evidence: `native_verification_build.json`, build logs in evidence. |
| V03/N03 native fixture | **PASS** | `UnrealEditor-Cmd.exe ... -ExecCmds="Automation RunTests Game.WGS.Harness.ProjectionFixture+Game.WGS.Harness.WaterDescriptor+Game.WGS.Harness.Coordinates+Game.WGS.Harness.Materials;quit" ... -unattended -nopause -nullrhi -nosound -log=WgsNativeHarness.log`; exit 0; 27.727 s; `Found 4 automation tests`; ProjectionFixture Success (0.048 s) + WaterDescriptor Success (0.033 s). LOG: Box `[250,250]-[550,550]` cm, SurfaceZ 0, bbox area 90000 vs disc 70685.8, `lossy=DESCRIPTOR_ONLY`. Report `native_verification_wgs_report.json`, excerpt `native_verification_wgs_tests_excerpt.txt`. |
| V04/N04 native coordinates | **PASS** | Same WGS run; `Game.WGS.Harness.Coordinates` Success (0.032 s), 0 errors/warnings; checks MakeLodParams/BuildChunkMesh 3200 cm, 289 verts, mm conversion/negative floor/boundary ownership and fixture pins. |
| V05/N05 native materials | **PASS** | Same WGS run; `Game.WGS.Harness.Materials` Success (0.130 s), 0 errors/warnings; real `UMaterialData::ImportFromRow` on transient object for Water/Granite/Basalt/Copper/Quartz/Loam from pinned `Game/docs/data/materials.csv`, no asset registration/SavePackage. |
| V06/N06 GEN-1/world-fold | **PASS** | `UnrealEditor-Cmd.exe ... -ExecCmds="Automation RunTests Game.Terrain.ChunkDeterminism+Game.Terrain.ChunkSeam+Game.Terrain.ChunkWaterDescriptors+Game.Terrain.ChunkMeshValid+Game.Terrain.WorldDeterminism+Game.Terrain.WorldZoneDeterminism;quit" ... -log=WgsGen1.log`; exit 0; 30.713 s; `Found 6 automation tests`; 6/6 Success, 0 errors, 0 failed, exit 0. `ChunkDeterminism`: `GEN-1 HashChunk Seed=1337 Coord=(0,0) = 14728171355113804687`; `WorldDeterminism`: `GEN-2d world fold hash Seed=1337 = 11759603763693644600`; `WorldZoneDeterminism`: same fold hash `11759603763693644600` (expected baseline change noted). Reports/excerpts in evidence. |
| V07 post-check/regression/scope | **PASS** | `python -m unittest discover -s tools/wgs/tests -p test_*.py -v`: exit 0, 41 tests OK (16.5 s), log `native_verification_reference_tests_post.log`. `check_world.py`: exit 0 PASS, log `native_verification_check_world_post.log` (not a substitute for GEN-1 C++). `native_verification_post_check.json`: against previous protected manifest, changed only authorized harness C++ (70 protected files; unexpected changed `[]`); old evidence preserved; golden/catalog/world/fixture hashes unchanged. |
| V08 contract status | **PASS (no ratification)** | R04 `wgs.exclusions.manifest/1` remains `CONTRACT_CANDIDATE / NOT RATIFIED / NOT INTEGRATED`; water shape contract remains candidate, native type is AABB descriptor only; `WGS_CATALOG_AUTHORITY_RESOLVED=NOT RESOLVED`; `wms_contract_ratified=false`; `SAR_SCHEMA_MATCH=false` observed only. |

## 4. Test-only harness defects found and fixed (not production)

Two native runs failed first due to harness-only issues; expected pins/asserts
were never weakened and production code was never touched:

1. **Run 1 crash (`exit 3`)**: `FPlatformMisc::GetSHA256Signature` asserts
   `No SHA256 Platform implementation` on Windows UE 5.8
   (`GenericPlatformMisc.cpp:2021`), first hit in `Coordinates`. Fix: harness
   computes SHA-256 itself with a self-contained FIPS 180-4 helper; removed
   unused `HAL/PlatformMisc.h`; expected fixture/catalog hashes unchanged.
   Evidence: `native_verification_failing_repro_1.json` (+ `.txt` excerpt),
   preserved log `Game/Saved/Logs/WgsNativeHarness_fail1.log`.
2. **Run 2 failure (`exit 255`)**: `ProjectionFixture` negative mutation
   `unknown material id rejected` expected false at harness line 1075, but
   `WgsHarnessValidateMaterialsObject` did not check the material object's
   `material_id` field. Fix (strengthening only): require `material_id` equal
   to required key and `terralab_umaterialdata_fields.MaterialId.value` equal
   to key. Evidence: `native_verification_failing_repro_2.json`,
   `native_verification_failing_report_2.json`, preserved log
   `Game/Saved/Logs/WgsNativeHarness_fail2.log`.
3. **Run 3 final (WGS)**: exit 0, 4/4 Success. **GEN-1 run**: exit 0, 6/6
   Success. Current harness build is the version tested.

## 5. Mandatory native tests (all executed, all PASS)

WGS harness (4):
`Game.WGS.Harness.ProjectionFixture`, `Game.WGS.Harness.WaterDescriptor`,
`Game.WGS.Harness.Coordinates`, `Game.WGS.Harness.Materials`.

GEN-1/world-fold (6):
`Game.Terrain.ChunkDeterminism`, `Game.Terrain.ChunkSeam`,
`Game.Terrain.ChunkWaterDescriptors`, `Game.Terrain.ChunkMeshValid`,
`Game.Terrain.WorldDeterminism`, `Game.Terrain.WorldZoneDeterminism`.

## 6. Pins / protected hashes / flags

- Protected pins unchanged: mixed plan `f2aa4dc763abda75d7279d05673feca17a0ee148e60ed2a13d1ca8d06144224d`;
  projection `7a00104bbb80591ddba7bbdfe0f9910f384e1c7c76807b05ffc4fec368461b6e`;
  Game catalog `cc40118c5800458752d1ce3289c0f9033bce6227f06eb26568cb5378a07812b1`;
  SPF pin `433341086bc3736dafd903958c085bda9a60a774`;
  SPF catalog `4d1e1bbb3b743a708445640bb374fa2e36d39ca77a4e2971c84b5c19acaf8a69`.
- Previous verification evidence files under `tools/wgs/evidence/native_verification_*` from the blocked attempt remain unchanged; new run artifacts use new names.
- Permanent flags: `production_generation_enabled=false`,
  `automatic_world_mutation=false`, `actuator_grant=NONE_IN_THIS_GATE`,
  `automatic_actuator=false`, `master_merge=false`,
  `WGS_CATALOG_AUTHORITY_RESOLVED=NOT RESOLVED`,
  `WGS_REAL_WORLD_SAVE_INTEGRATION=NOT RUN`,
  `WGS_WMS_RUNTIME_INTEGRATION=NOT RUN`, `WGS_SPF_RUNTIME_INTEGRATION=NOT RUN`,
  `WGS_SAR_INTEGRATION=NOT RUN`, `WGS_LOD_INTEGRATION=NOT RUN`,
  `WGS_ASSET_LIBRARY_INTEGRATION=NOT RUN`, `WGS_UE_RUNTIME_INTEGRATION=NOT RUN`;
  observed `wms_contract_ratified=false`, `SAR_SCHEMA_MATCH=false`.
  No user saves, persistence, WMS transactions, assets, cooks, packages,
  production generation or actuation were touched; no merge/push performed.

## 7. Raw artifacts

Primary evidence under `tools/wgs/evidence/`:
`native_verification_final_result.json`, `_build.json`,
`_execution.json`, `_owner_slot.json`, `_post_check.json`,
`_post_isolation.json`, `_wgs_report.json`, `_gen1_report.json`,
`_wgs_tests_excerpt.txt`, `_gen1_tests_excerpt.txt`,
`_build_initial.log`, `_build_after_sha_fix.log`, `_build_final.log`,
`_reference_tests_post.log`, `_check_world_post.log`,
`_failing_repro_1.*`, `_failing_repro_2.json`,
`_failing_report_2.json`.

Full raw test logs remain at
`Game/Saved/Logs/WgsNativeHarness.log` and `Game/Saved/Logs/WgsGen1.log`
(SHA-256/sizes in `native_verification_execution.json`); reports at
`Game/Saved/Automation/wgs-native-harness/index.json` and
`Game/Saved/Automation/wgs-gen1/index.json`.
