# CONTRACT-GAPS — material authority, water/shape, exclusions/versioning

No external contract is ratified by this handoff. Each gap below names the
owner, current evidence and minimal acceptance needed. Existing evidence is
referenced, not duplicated.

## 1. Material authority & ResolutionReceipt (I04; owner: project + Game + SPF)

Evidence: `tools/wgs/evidence/materialization_material_reconciliation.json`
(existing, unchanged), code `tools/wgs/wgs_ref/material_reconciliation.py`.
Pinned comparison:
- Game `Game/docs/data/materials.csv`: 1,611,586 bytes, SHA-256
  `cc40118c5800458752d1ce3289c0f9033bce6227f06eb26568cb5378a07812b1`.
- SPF historical pinned materials blob: 1,606,299 bytes, SHA-256
  `4d1e1bbb3b743a708445640bb374fa2e36d39ca77a4e2971c84b5c19acaf8a69`
  (raw file hashes differ; normalized CRLF->LF equal to SPF hash). Current SPF
  HEAD `d737d47a` has materials.csv sha `4d1e1bbb...`; historical commit object
  currently `UNKNOWN_MISSING_AT_COMMIT` (see `DEPENDENCY-MATRIX.md`).
- Full catalog: 5286 rows x 38 columns; ID sets/order equal, 0 duplicates,
  0 raw field mismatches, 0 typed numeric mismatches, 0 category/phystype/
  thermal-mechanical mismatches. Raw hash and normalized hash are separate
  fields; byte difference is CRLF vs LF representation only.
- Units are **PARTIAL**, not resolved: 21 explicit units, 5 ambiguous catalog
  units (`elec`, `lifedrain`, `memory`, `timeres`, `dielectric_strength`),
  12 unit-less columns. Do not guess those 17 or convert by assumption.
- Six used materials (Water/Granite/Basalt/Copper/Quartz/Loam) are raw-equal
  rows but not authority.

Minimal candidate `ResolutionReceipt` contract
(`wgs.material-resolution-receipt.candidate/1`, in existing module/evidence):
- `logical_material_id`, `source_authority_id`, `authority_policy_id` /
  `authority_status` + provenance, exact catalog/schema/version pin
  (`schema_version`, `schema_sha256`, `catalog_sha256`), `row_identity` /
  `row_sha256`, typed normalized physical values with unit status
  (`value`, `unit`, `unit_status`), `resolve_result`, diagnostics,
  `test_only`, `runtime_grant=false`.
- Fail-closed distinct results observed in tests: `MATERIAL_MISSING`,
  `MATERIAL_DUPLICATE`, `SEMANTIC_CONFLICT`, `VERSION_MISMATCH`,
  `CATALOG_HASH_MISMATCH`, `UNTRUSTED_AUTHORITY`, `UNIT_MISMATCH`,
  `UNKNOWN_UNIT`, plus `RESOLVED_TEST_ONLY` only for explicitly marked
  TEST_ONLY policy fixtures. No fallback/alias/new MaterialId.
- Integrity is not authorization: a recomputed/same checksum does not grant
  authority; authority must come from an external ratified policy record, not
  a caller boolean. `WGS_CATALOG_AUTHORITY_RESOLVED=NOT RESOLVED` remains.

Owner fields still unresolved: formal material authority (Game vs SPF),
machine-readable Unit schema/units for the 5 ambiguous + 12 unit-less columns,
typed thermal/mechanical field coverage, policy record/ratification format.

## 2. Water / physical materialization handoff (I06; owner: Terrain/Water + AM/SPF)

Existing native APIs inspected (paths/sha in `materialization_dependencies.json` and
`native_materialization_sandbox_shape_blocker.json`):
- `WaterSph::FVolume` (`Runes/WaterSphCore.h`): stores only `FBox Bounds`,
  `double MassKg`, `float DensityKgM3`, `float SurfaceZCm`, `double TemperatureK`,
  `bWellMixed`, `bFrozen` — **AABB-only, no exact disc occupancy, no material
  id, no energy/enthalpy field**.
- `StTerrain::MakeLakeVolume` (`Terrain/StTerrainLakePatch.cpp`): cylinder mass
  `rho*pi*r^2*depth` into `FVolume`; bounds remain AABB; **hardcodes
  `TemperatureK = WaterRefTemperatureK` (293.15 K)** vs mixed fixture
  `initial_temp_k = 283 K`; no material id/enthalpy.
- `StTerrain::FWaterVolumeDescriptor` (`BoundsCm`, `SurfaceZCm`) and
  `BuildWaterBodies/ApplyWaterBodiesToCore`: AABB mass path; **forbidden for
  disc birth**, allowed only for bbox inspection.
- `AStTerrainLakeVolume::StTerrainLakeConfigure/SpawnLakeVolume`: world actor +
  engine cylinder collider + MaterialState/actor components; not pure
  transient REST shape API; still leaves `FVolume` AABB-only.
- `WaterSph::FCore::AddParticle/AddLatticeGrain/WakeFromVolume`: lattice
  discretization without owner-approved exact-disc error budget; not used as
  shape substitution.
- `UMaterialData::ImportFromRow` (`Data/MaterialData.cpp:100`) exists; sandbox
  test prepares real transient Water row import from pinned CSV (not run).

Water oracle (flat fixture r=1.5 m, depth=0.5 m, rho=1000 kg/m³):
area `7.0685834705770345 m²`, volume `3.5342917352885173 m³`, mass
`3534.2917352885173 kg`; wrong AABB area `9 m²`, wrong AABB mass `4500 kg`;
excess `4/pi-1 = 0.27323954473516276` (~27.32395%). AABB corner outside disc
check: `(255,255,-25) cm` is ~205 cm from center (>150 cm) yet inside
`FVolume.Bounds`. Boundary/overlap/region-spanning/cleanup acceptance must be
owner-approved; energy/enthalpy formula must not be invented without SPF/AM
authority (explicit PARTIAL/NOT RUN).

Owner minimal change request:
1. Terrain/Water + AM/SPF: add/wrap shape-aware REST/exact disc or approved
   canonical discretization with declared geometry/error budget and readable
   occupancy/geometry invariant; do not pass AABB as physical volume.
2. Parameterize `initial_temp_k=283 K` and material pin/identity through
   authoritative API; define energy/enthalpy via SPF/AM contract.
3. Approve occupancy/boundary/overlap/region-spanning/cleanup acceptance and
   transient test-only lifecycle; no production actuator grant.

Existing source-only sandbox 3 tests (not compiled/run; `0bd059c0`):
`Game.WGS.Sandbox.WaterFixtureMaterialPin`,
`Game.WGS.Sandbox.WaterNativeCapabilityProbe`,
`Game.WGS.Sandbox.WaterRequestGuardsAndIdempotency`.
Future native commands (only after separate `OWNER_SLOT_GRANTED`):
`dotnet .../UnrealBuildTool.dll -Project=.../Game-WGS/Game/Game.uproject GameEditor Development Win64`
then `UnrealEditor-Cmd.exe ... -ExecCmds="Automation RunTests Game.WGS.Sandbox.WaterFixtureMaterialPin+Game.WGS.Sandbox.WaterNativeCapabilityProbe+Game.WGS.Sandbox.WaterRequestGuardsAndIdempotency+Game.WGS.Harness.ProjectionFixture+Game.WGS.Harness.WaterDescriptor+Game.WGS.Harness.Coordinates+Game.WGS.Harness.Materials+Game.Terrain.ChunkDeterminism+Game.Terrain.ChunkSeam+Game.Terrain.ChunkWaterDescriptors+Game.Terrain.ChunkMeshValid+Game.Terrain.WorldDeterminism+Game.Terrain.WorldZoneDeterminism;quit" ... -nullrhi` (not run).

Dry Copper alternative (independent slice, **not** water replacement):
`MaterialLab::FMaterialLabFixtureDesc` / `UMaterialLabFixture::SpawnBody`
(`Levels/MaterialLabFixture.h:15/39`, `.cpp:97`) supports engine Cube/Trunk,
volume/mass from `Profile.Density_kgm3`, MaterialState/Presentation/RunePhysics
and Chaos simulation; requires UWorld/GameInstance/assets (Copper asset
present), transient world + explicit destroy, and owner-approved 3D height/depth
for `metal_stock` (plan has 2D box 600x600 mm only). Not implemented/run here.

## 3. Exclusion manifest, canonical serialization, versioning (I03)

- Existing candidate `wgs.exclusions.manifest/1` and validator
  `tools/wgs/wgs_ref/exclusions_candidate.py`; fixtures
  `tools/wgs/fixtures/exclusions_candidate/`; report
  `Game/docs/WGS-REFERENCE-REMEDIATION-1/EXCLUSIONS-CONTRACT-CANDIDATE.md`.
- Status remains `CONTRACT_CANDIDATE / NOT RATIFIED / NOT INTEGRATED`.
- Proposal (not ratification): make an explicit exclusion manifest mandatory
  for any future materializable plan; bind exact plan/recipe/world/region/
  version and plan hash; enforce full-shape closed coverage, route capsules,
  inclusive clearance and boundary touch; missing manifest is a diagnostic and
  blocks physical eligibility. Negative vectors already prove boundary touch,
  route cross, water overlap rejection; positive `mixed_lab.manifest.json`
  validates. Owner must ratify policy/touch/capsule/attestation/plan-2 choice.
- Golden bytes unchanged: `wgs.plan/1` and `wgs.terralab.projection/1` remain
  immutable. Proposed schema evolution: versioned new schema/candidate only
  (`wgs.plan/2` or separate manifest reference) with explicit migration policy;
  never rewrite old golden/schema silently.
- Canonical serialization: UTF-8 canonical JSON, sorted keys, compact, no
  NaN/Inf, `allow_nan=false`; raw vs normalized file hashes distinct; CRLF/LF
  representation difference must not be mistaken for semantic/authority change.
  Cross-platform determinism is **NOT RUN** (Python float repr/platform/edit
  normalization not certified); WMS manifest CRLF/LF defect is a recorded
  integration lesson.
- Required receipts for future materializable features are listed per feature in
  `INTERFACE-MANIFEST.md` / manifest `plans[*].features[*]`.

## 4. Unresolved field/owner summary

| Field/contract | Current state | Owner |
|---|---|---|
| Material authority (Game/SPF) | NOT RESOLVED; rows equal, units PARTIAL | Project + Game catalog + SPF authority |
| Unit schema (5 ambiguous, 12 unitless) | UNKNOWN/unresolved; no guess | Game catalog/SPF unit owner |
| WMS runtime contract/provider binding | `wms_contract_ratified=false`; open blockers | WMS owner + project |
| Water exact shape/occupancy/temp/material/energy | `BLOCKED_SHAPE_CONTRACT` | Terrain/Water + AM/SPF |
| Exclusion manifest ratification/apply policy | candidate only | Author/level + project |
| AM thermal anomalies / energy contract | open observations/energy authority absent | AM/thermal owner |
| SAR schema/runtime/actuator | `SAR_SCHEMA_MATCH=false`; runtime NOT RUN | SAR owner + project |
| LOD/Assets/Playable integration | NOT RUN/owner acceptance pending | LOD/Assets/Playable/ARS owners |
| Canonical cross-platform determinism | NOT RUN | Project/engine integration owner |
