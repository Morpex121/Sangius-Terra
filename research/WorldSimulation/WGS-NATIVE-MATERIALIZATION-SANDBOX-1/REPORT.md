# WGS-NATIVE-MATERIALIZATION-SANDBOX-1 — REPORT

## Verdict

**`WGS_NATIVE_MATERIALIZATION_SANDBOX_PARTIAL_LOCAL`**

Blockers: **`BLOCKED_OWNER_SLOT`**, **`BLOCKED_SHAPE_CONTRACT`** (water).
Source-only native test unit prepared; **NOT compiled, NOT executed**. No UE
build/editor/Monolith was invoked, no production source, terrain/waterbridge,
catalog, config, target, save, golden or old evidence changed. This is not
independent acceptance and not a production actuator grant.

## 1. Pins / preflight (S01)

- Worktree `C:/Users/Hasee/Desktop/projekt/Game-WGS`, branch
  `terralab/wgs-genesis-foundation-1`, HEAD
  `3e5b0c36460cf5ea2b0aaeee4129daf31f25712d` (expected, match); worktree clean
  before edits; ancestry to `ea071e20de83dad060a3d2e422b0d7575c9ea1d2`,
  `8f313ba28812d8dffe43fb21076f312f136a34d9`,
  `09ce29ebd5f9226a2bf22abf1dc0db677950826c` verified.
- Previous native evidence preserved: `WGS_NATIVE_VERIFICATION_VERIFIED_LOCAL`
  on exact ea071e20 only (3 builds exit 0, 4 WGS + 6 terrain tests PASS,
  2x191 pre-existing warnings, 2 test-only fixes); not repeated or transferred.
  Previous materialization gate `WGS_MATERIALIZATION_CONTRACT_CANDIDATE_VERIFIED_LOCAL`
  on `3e5b0c36...` preserved.
- Pinned golden: mixed plan `f2aa4dc7...`, projection `7a00104b...`; Game
  catalog `cc40118c...`; SPF pin `433341086...` / blob `4d1e1bbb...`;
  exclusions manifest hash `3b6a052d...`; contract candidates remain NOT
  RATIFIED. `WGS_CATALOG_AUTHORITY_RESOLVED=NOT RESOLVED`.
- **Owner slot NOT granted**: the owner message contained no separate line
  `OWNER_SLOT_GRANTED: Game-WGS / WGS-NATIVE-MATERIALIZATION-SANDBOX-1 / exclusive UE build and test slot`;
  the prompt file itself is not permission and the previous slot is not
  inherited. Therefore S03/S04/S05 native work is NOT RUN.

## 2. S01–S06 status

| Status | Result |
|---|---|
| S01 preflight / native target | **PASS (static)**; real APIs found; water shape preservation **BLOCKED_SHAPE_CONTRACT** |
| S02 input/contract boundary | **PASS (static/Python)**; no false authority/grant; material importer prepared in native test only |
| S03 native water experiment | **NOT RUN — BLOCKED_OWNER_SLOT**; source test prepared (capability probe/characterization, not shape PASS) |
| S04 native negatives/idempotency | **SOURCE PREPARED, NOT RUN** (owner slot absent) |
| S05 build/execution/regressions | Native build/execution **NOT RUN**; existing **49 Python reference tests PASS** (exit 0, 33.655 s, log `native_materialization_sandbox_reference_tests_49.log`) and `check_world.py` **PASS** (exit 0, 2.184 s, log `native_materialization_sandbox_check_world.log`); old evidence/golden/catalog unchanged; native binaries unchanged `f03beb55...` |
| S06 verdict/handoff | **`WGS_NATIVE_MATERIALIZATION_SANDBOX_PARTIAL_LOCAL`**; compact actionable handoff in §4; stop |

## 3. Actual API capability map and why water is blocked (S01/S03 static)

Real pinned Game source APIs inspected (hashes in
`tools/wgs/evidence/native_materialization_sandbox_preflight.json`):

- `WaterSph::FVolume` (`Runes/WaterSphCore.h:49`): stores only `FBox Bounds`,
  `double MassKg`, `float DensityKgM3`, `float SurfaceZCm`,
  `double TemperatureK`, `bWellMixed/bFrozen`. **No exact disc shape,
  occupancy query, material id or energy/enthalpy field.**
- `WaterSph::FCore::SetVolume/GetVolume/SetBoundary/GetBoundary` (`WaterSphCore.h:190/196`);
  `AddParticle/AddLatticeGrain/WakeFromVolume` (`:199/203/223`) are lattice
  grains with declared lattice convention, not an approved exact disc shape
  with error budget.
- `StTerrain::FLakeDef` (`Terrain/StTerrainLakePatch.h:17`) and
  `StTerrain::MakeLakeVolume` (`StTerrainLakePatch.cpp:161`): computes honest
  cylinder **mass** `rho*pi*r^2*depth` into `FVolume`, but stores only AABB
  `FVolume.Bounds` (box min/max from center±radius, bed..surface). It
  hardcodes `TemperatureK = WaterRefTemperatureK` (293.15 K), not fixture
  `initial_temp_k=283 K`; no material id/enthalpy.
- `StTerrain::FWaterVolumeDescriptor` (`StTerrainChunk.h:35`) and
  `BuildWaterBodies/ApplyWaterBodiesToCore` (`StTerrainWaterBridge.cpp:95/135`)
  are the **disallowed** AABB mass path for disc birth; only bbox inspection
  allowed and not called for birth.
- `AStTerrainLakeVolume::StTerrainLakeConfigure/SpawnLakeVolume`
  (`StTerrainLakeVolume.cpp:32/329`) spawns a world actor + engine cylinder
  collider + MaterialState + actor components; it is not a pure transient
  REST shape API, still leaves `FVolume` AABB-only, and needs a world/asset
  runtime; not used without owner slot.
- `UMaterialData::ImportFromRow` (`Data/MaterialData.cpp:100`) exists; new
  test prepares real transient Water row import from pinned Game CSV (not run).

Pinned fixture values: disc center (400,400) cm, radius 150 cm, depth 50 cm,
surface 0 cm, initial temp 283 K, material Water, density 1000 kg/m³.
Independent literals: area `7.0685834705770345 m²`, volume
`3.5342917352885173 m³`, mass `3534.2917352885173 kg`; forbidden AABB mass
`4500 kg`; excess `4/pi-1 ≈ 27.32395%`. **Shape stays blocked because the
native state stores mass + AABB only (a point (255,255) cm is outside the
disc but inside stored bounds), temperature is hardcoded 293.15 K vs 283 K,
material id is absent from FVolume, and no authoritative energy/enthalpy
contract exists.** Energy/enthalpy is explicitly PARTIAL/NOT VERIFIABLE, not
masked.

## 4. Dry physical feature comparison + actionable owner handoff (S01/S06)

Static comparison only (no second parallel sandbox implemented/run):
`UMaterialLabFixture::SpawnBody` (`Levels/MaterialLabFixture.h:39`, impl
`:97`) supports engine Cube/Trunk shapes via `FMaterialLabFixtureDesc`
(`MaterialLabFixture.h:15`), computes cube/trunk volume mass from
`Profile.Density_kgm3`, spawns actor + MaterialState + Presentation +
RunePhysics + Chaos SimulatePhysics (requires `UWorld`/GameInstance/assets;
Copper asset exists under Content). It could be a dry Copper-stock slice
later, but it was not executed (no owner slot), does not replace water, and
its body/world/cleanup requirements are heavier than a pure transient core.

Minimal actionable handoff to Terrain/Water + AM/SPF + project owner:

1. Provide an owner-approved shape-aware REST/materialization contract/API
   (exact disc/cylinder shape or declared canonical discretization with an
   explicit geometry/error budget) and an observable occupancy/geometry
   invariant; do not use `FWaterVolumeDescriptor` AABB as physical volume.
2. Parameterize initial temperature (283 K) and material pin/identity through
   the authoritative API/contract; define energy/enthalpy via SPF/AM rather
   than hardcoded `WaterRefTemperatureK` or absent fields.
3. Approve acceptance tests: exact disc area/volume/mass literals; AABB mass
   4500 kg forbidden; occupancy inside/boundary/corner checks; material id/
   temp observable; birth/inspect/cleanup no leftovers; negatives rejected
   before allocation; no SPH step/actuator/save.
4. Provide separate explicit `OWNER_SLOT_GRANTED` line for this gate before
   compiling/running the prepared test unit and existing 4+6 regressions.
5. Next integration prerequisite after successful water slice: WMS owner to
   ratify WGS provider/namespace/receipt extension and SPF owner to ratify
   material/energy contract; neither is claimed or pre-authorized here.

## 5. Prepared source-only native test unit (S04)

`Game/Source/Game/Terrain/StTerrainWgsNativeMaterializationSandboxTests.cpp`
(43,554 bytes, SHA-256 `731dc362a6ee3eb79893545a85dcfd6ef58fc4196c9ad474a608135cc9d8afe8`),
wrapped `#if WITH_DEV_AUTOMATION_TESTS`, unique namespace `WgsSandbox`, no
production entrypoints/writes; old harness unchanged
(`c1e9395619c497309c2dc7c0a22aecd973fcfd2ee6f6e49683ab4f24d2dec9e1`).

Prepared tests (not compiled/run):
- `Game.WGS.Sandbox.WaterFixtureMaterialPin` — reads pinned projection fixture
  + exclusion manifest, checks source hash/id/shape/params/material pins,
  parses pinned `materials.csv` Water row and calls real transient
  `UMaterialData::ImportFromRow`.
- `Game.WGS.Sandbox.WaterNativeCapabilityProbe` — calls actual
  `StTerrain::MakeLakeVolume` -> `WaterSph::FCore::SetVolume/SetBoundary`,
  asserts mass/T/bounds facts and documents AABB corner-outside-disc, T
  293.15 vs 283 K, absent shape/material/energy fields; cleanup resets core.
  This is an honest capability probe, **not** a shape-preserving PASS.
- `Game.WGS.Sandbox.WaterRequestGuardsAndIdempotency` — rejects malformed/
  tampered projection/manifest, wrong material, box shape, zero/negative/
  NaN/inf depth, wrong temperature unit, duplicate identity, exclusion
  conflict before allocation using test-only allocation counter; same-context
  local duplicate guard (explicitly NOT WMS proof); fresh-context repeat
  determinism; cleanup.

## 6. Evidence / flags / limitations

Evidence under `tools/wgs/evidence/`:
`native_materialization_sandbox_{preflight,source_review,shape_blocker,scope,side_effects,result}.json`,
`native_materialization_sandbox_reference_tests_49.log`,
`native_materialization_sandbox_check_world.log`.
Docs machine gates:
`Game/docs/WGS-NATIVE-MATERIALIZATION-SANDBOX-1/wgs-native-materialization-sandbox-gates.json`.

Flags unchanged: `production_generation_enabled=false`,
`automatic_world_mutation=false`, `actuator_grant=NONE_IN_THIS_GATE`,
`automatic_actuator=false`, `master_merge=false`,
`WGS_CATALOG_AUTHORITY_RESOLVED=NOT RESOLVED`, `wms_contract_ratified=false`,
production mapping `MAPPED=0/DESCRIPTOR_ONLY=1/UNSUPPORTED=14`, exclusion/water
contracts `NOT RATIFIED / NOT INTEGRATED`; WMS/SPF/SAR/LOD/Asset/UE runtime,
real save, cross-platform determinism and D3D12/RHI `NOT RUN`.
