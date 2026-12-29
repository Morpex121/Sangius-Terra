# NEXT-NATIVE-SLICE — M07 design only (NOT RUN / NOT IMPLEMENTED)

Evidence: `tools/wgs/evidence/materialization_next_native_slice.json`.
No native build/editor/automation was run in this gate; the previous native
PASS remains scoped to exact `ea071e20de83dad060a3d2e422b0d7575c9ea1d2`.

## 1. Recommended minimal first sandbox slice

**Single `water_body` feature `wgs:wgs.mixed_lab:mixed_lab:hydrology:water_body:water_zone`**
as an isolated **transient test-only experiment** with no real saves, no
production writers and no physical water body.

Why selected: it is the only mixed_lab feature with an actual native target
type (`StTerrain::FWaterVolumeDescriptor`), has a pinned exact-disc fixture
(r=1500 mm, center=(4000,4000) mm, depth=500 mm, T=283 K, material Water,
catalog/row pins), and can prove exact shape/volume/material pinning without
SPH/REST/WaterBridge. Explicitly excluded: SPH/REST body creation, WaterBridge
or `ApplyWaterBodiesToCore`/`BuildWaterBodies`, actor spawn, terrain changes,
world/save mutation, production writers, actuator/local grant, any other
feature materialization. Sandbox executed: **NO**.

## 2. Real native types/functions present vs missing

Present (from Game baseline `9058f15d...`, not changed): `StTerrain::FWaterVolumeDescriptor`
(`FBox2D BoundsCm; float SurfaceZCm;`) as descriptor only; `UMaterialData::ImportFromRow`
on transient `UMaterialData` (native-verified at ea071e20); terrain/water bridge
types exist but are owner-production code and must not be called in the slice.
Missing for the slice: a test-only exact-shape candidate descriptor carrying
center/radius/depth/surface elevation/initial temperature/material pins (does
not exist in production); `FWaterVolumeDescriptor` is lossy and insufficient;
an authoritative SPF/AM thermodynamic/enthalpy contract callable by WGS does
not exist; no native WMS materialization receipt/provider API exists.

## 3. Test-only C++ design (for future owner slot, not written now)

- Add/extend only a `WITH_DEV_AUTOMATION_TESTS` test-only file; no production
  call sites, no Build.cs/targets changes outside approval.
- Load pinned projection fixture and construct a local test-only struct from
  the exact disc values; assert independent literals: area `pi*1.5^2 =
  7.0685834705770345 m^2`, AABB 9 m^2, excess `4/pi-1 = 0.27323954473516276`,
  volume at depth 0.5 m `3.5342917352885173 m^3`, mass at 1000 kg/m^3
  `3534.2917352885173 kg`; assert `BoundsCm` is not physical volume.
- Load `Water` row from pinned `Game/docs/data/materials.csv` via transient
  `UMaterialData::ImportFromRow` (no SavePackage/asset registration).
- Assert `physical_apply_allowed=false`, `production_authorized=false`, no
  SPH/REST/WaterBridge/actor/save calls; failure codes for zero/negative/
  nonfinite/overflow depth, unknown shape, region-spanning, owner overlap and
  non-zero geometry uncertainty.
- Required fixtures: pinned `mixed_lab` projection fixture; hand-authored
  volume/mass and negative vectors; pinned Water row + owner material authority
  receipt (test-only/owner fixture clearly marked); owner-ratified water shape
  contract (currently candidate); synthetic TEST_ONLY WMS prerequisite fixture.
- Regression checks: previous native 4 WGS + 6 terrain tests remain PASS on
  ea071e20 only; new slice test asserts no writer/save/grant; existing 41 Python
  tests + check_world remain PASS; protected hashes/golden bytes unchanged.

## 4. Resource budget and slot

New explicit owner slot is required; previous slot is not inherited. Expected
work: one incremental `GameEditor Development Win64` build in isolated
Game-WGS worktree (estimated 1–2 min; no full build expected) and one
`UnrealEditor-Cmd` nullRHI automation run (estimated 30–60 s), own
`Game-WGS/Game/{Binaries,Intermediate,Saved}` and report/log paths, pre/post
shared engine/DDC snapshot, no foreign process termination. No UE build/editor
is authorized or executed by this gate.
