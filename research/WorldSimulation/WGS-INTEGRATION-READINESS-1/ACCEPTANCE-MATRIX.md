# ACCEPTANCE-MATRIX — staged integration and vertical slices (I07)

Status vocabulary: **observed / tested / proposed / blocked / NOT RUN**.
No stage below grants production/actuator authority. Every native/heavy stage
requires a separate explicit `OWNER_SLOT_GRANTED` and one sequential UE slot.
No general integration orchestrator is known to exist; each stage names its
real owner and prerequisites.

## 0. Mandatory regression baseline (before/after every integration step)

| Check | Exact command / test | Expected observable | Owner | Failure diagnostic |
|---|---|---|---|---|
| Python 49 reference tests | `python -m unittest discover -s tools/wgs/tests -p test_*.py -v` | `Ran 49 tests ... OK`, exit 0 (existing 41 + 8 materialization) | WGS integrator | `TEST_FAILED`; never weaken asserts |
| World check | `python Game/docs/data/world/check_world.py` | `PASS`, seed 1337, raster hash `12188749168393421555`, anchors 10/0 fails, water 3/0 fails | Terrain/WGS | any fail -> stop |
| Golden bytes | hashes in manifest/`golden_manifest.json` | mixed/water/metal plan+projection hashes unchanged; protected old evidence unchanged | WGS integrator | `GOLDEN_OR_PROTECTED_CHANGED` |
| Existing native baseline (only after owner slot) | `Game.WGS.Harness.{ProjectionFixture,WaterDescriptor,Coordinates,Materials}` + `Game.Terrain.{ChunkDeterminism,ChunkSeam,ChunkWaterDescriptors,ChunkMeshValid,WorldDeterminism,WorldZoneDeterminism}` | 4+6 Success, exit 0; ChunkHash `14728171355113804687`, world fold `11759603763693644600`; warnings separated (2x191 historical baseline) | Project owner slot / WGS | `NATIVE_BUILD_FAILED` / `TEST_FAILED` / hash mismatch |
| Native sandbox 3 tests (future slot) | `Game.WGS.Sandbox.{WaterFixtureMaterialPin,WaterNativeCapabilityProbe,WaterRequestGuardsAndIdempotency}` | WaterFixture material pin PASS; capability probe honestly reports shape gap unless shape contract fixed; negatives rejected before allocation; cleanup observed | Project owner slot + Terrain/Water | `BLOCKED_SHAPE_CONTRACT` / `BLOCKED_OWNER_SLOT` |

## 1. Vertical slice 0 — Handoff consumption (this gate, local only)

- Prerequisites: clean HEAD `0bd059c0`; docs/manifest present.
- Exact checks: 49 Python tests, `check_world.py`, manifest feature counts
  (`mixed_lab` 15 -> `MAPPED=0/DESCRIPTOR_ONLY=1/UNSUPPORTED=14`; `water_lab`
  10 -> 0/1/9; `metal_lab` 10 -> 0/0/10), no feature/grant contradiction,
  protected hashes unchanged.
- Observable: handoff complete locally; `WGS_INTEGRATION_HANDOFF_READY_LOCAL`;
  all production/runtime flags false/NOT RUN.
- Owner: integrator Codex + project owner acceptance separate.
- Failure diagnostics: schema/hash mismatch, missing evidence path, scope
  violation, any production grant flag true.

## 2. Vertical slice 1 — Dry object (Copper stock; alternative, not water replacement)

- Prerequisites: owner-approved 3D shape/height/depth contract for
  `metal_lab` `metal_stock` box (plan currently gives only 2D 600x600 mm; no Z
  height); AM/Asset Library confirms real `UMaterialData`/Copper asset lookup;
  transient test world + destroy cleanup; explicit owner slot.
- Real API candidate: `MaterialLab::FMaterialLabFixtureDesc` +
  `UMaterialLabFixture::SpawnBody` (`Levels/MaterialLabFixture.h:15/39`,
  `.cpp:97`) supports Cube/Trunk, mass `Profile.Density_kgm3 * VolumeM3`,
  MaterialState/Presentation/RunePhysics/Chaos; prerequisites UWorld/GameInstance/
  assets; `Copper.uasset` present.
- Exact tests (to implement/run after approval): transient one-body Copper
  fixture, identity/material id/density/mass/shape bounds/temperature/cleanup
  (destroy, no leftover actor/body), negative missing material/asset/wrong
  shape; plus existing `Game.Levels.MaterialLab*` regressions.
- Observable: one transient Copper body created/inspected/destroyed; no save/
  world mutation; mass/shape/identity measurements match independent fixture.
- Owner: AM/Asset/Terrain + project owner.
- Expected failures: `BLOCKED_OWNER_SLOT`, `MISSING_3D_SHAPE_CONTRACT`,
  `ASSET_PLACEHOLDER_UNRESOLVED`, `MATERIAL_AUTHORITY_UNRESOLVED`.
- Does **not** satisfy water acceptance.

## 3. Vertical slice 2 — Water exact disc births (mandatory main slice)

- Prerequisites: **ratified shape-preserving water contract/API** (exact
  disc/cylinder or approved canonical discretization with geometry/error
  budget, readable occupancy/geometry invariant); parameterized initial
  temperature 283 K and material pin Water; authoritative SPF/AM energy/
  enthalpy contract or explicit partial exclusion; owner slot; cleanup policy.
- Oracle vectors: r=1.5 m, depth=0.5 m, rho=1000 -> area
  `7.0685834705770345 m²`, volume `3.5342917352885173 m³`, mass
  `3534.2917352885173 kg`; wrong AABB area `9 m²`, wrong AABB mass `4500 kg`
  forbidden; excess `4/pi-1 = 0.27323954473516276`; corner
  `(255,255,-25) cm` outside disc but inside AABB must fail occupancy check;
  boundary/overlap/region-spanning/unknown-shape/nonfinite/zero/negative/
  overflow depth negatives.
- Exact tests: 3 sandbox tests + 4 WGS harness + 6 terrain regressions above;
  add owner shape-aware acceptance tests for actual design/energy state.
- Observable: one REST water body with exact geometry/mass/temperature/material/
  energy (or explicit NOT RUN if contract absent), zero particles at REST,
  cleanup resets core/leaves no transient; no SPH step/save/WaterBridge call.
- Owner: Terrain/Water + AM/SPF physics + project owner.
- Expected failures: `BLOCKED_SHAPE_CONTRACT`, `NO_EXACT_OCCUPANCY`,
  `ENERGY_CONTRACT_MISSING`, `TEMPERATURE_CONTRACT_MISMATCH` (293.15 vs 283),
  `MATERIAL_ID_NOT_STORED`, `BLOCKED_OWNER_SLOT`.

## 4. Vertical slice 3 — WMS initial region persistence/authority

- Prerequisites: WMS canonical runtime contract ratified; WGS provider/
  namespace/request/receipt extension or approved alternative; transaction
  intent/staging/publication/recovery protocol implemented by WMS owner;
  material/exclusion pins and authority policy; owner slot; open WMS blockers
  B1/C1/D1/D2/E1/F/PROV-1 resolved/independently reviewed.
- Exact tests: candidate binding/evaluator vectors for wrong world/region/
  namespace, stale revision/epoch/fence, conflicting plan replay, wrong pins,
  duplicate receipt, forged checksum, corrupt/unavailable/mismatch, edited/
  deleted/empty region, exact-repeat no-op no-grant, resurrection tombstone;
  crash-window matrix rows x2 against real WMS/provider (not just unit seams).
- Observable: one authoritative initial region born with durable receipt bound
  to full scope; no double create/second virgin/legacy fallback; recovery
  completes or leaves pre-intent state; no fake receipt/runtime grant.
- Owner: WMS owner + provider owner + project owner.
- Expected failures: `WMS_CONTRACT_NOT_RATIFIED`, `WMS_01C_R3_BLOCKED_REVIEW`,
  `LOCK_BUSY`, `STALE_REVISION`, `NAMESPACE_MISMATCH`, `CHECKSUM_MISMATCH`,
  `CONFLICT_TX_ID`, `BLOCKED_OWNER_SLOT`.

## 5. Vertical slice 4 — mixed_lab all features / integration

- Prerequisites: stages 2+3; ratified exclusion manifest mandatory for
  materializable plans; per-feature target APIs (Terrain surface/step,
  AM/Asset objects/platform/resources, route/navigation, water); material
  resolution receipts/authority policy; asset placeholder resolved; owner slot.
- Exact tests: all 15 feature IDs accounted `MAPPED=0/DESCRIPTOR_ONLY=1/
  UNSUPPORTED=14` until real native evidence; per-feature owner acceptance;
  exclusion negative vectors; whole-plan fail-closed preparation; no partial
  apply; material/energy/temperature invariants; cleanup.
- Observable: only real per-feature native tests raise mapping status; all
  physical features validated before apply; no object scatter-as-body/route-as-
  nav/procedural-terrain-as-WGS claims.
- Owner: per-feature owners (Terrain/AM/Asset/Route/WMS) + project owner.
- Expected failures: `UNSUPPORTED_FEATURE_REQUIRES_OWNER_CONTRACT`,
  `UNKNOWN_FEATURE_KIND`, `MATERIAL_AUTHORITY_NOT_RESOLVED`,
  `EXCLUSIONS_MANIFEST_INVALID`, `UNKNOWN_MATERIAL`.

## 6. Vertical slice 5 — real D3D12 / Playable / runtime

- Prerequisites: stages 2–4; real D3D12/cook/package/Playable slot; Playable
  owner acceptance; save/restore policy; ARS static/LOD runtime evidence and
  LOD/Asset integration; cross-platform policy; owner slot.
- Exact tests: Playable 12/12 scoped automation, real D3D12 gate/visual
  captures, Playable OS input/save/reset/thermal combined checks, ARS scoped
  runtime/LOD checks, world restore/zone persistence regressions, packaged
  smoke; platform matrix separately.
- Observable: integrated runtime evidence only for executed configuration;
  explicit NOT RUN for unexecuted matrices/cross-platform.
- Owner: Playable/ARS/LOD/Asset owners + project owner.
- Expected failures: `RHI_NOT_RUN`, `PLAYABLE_ACCEPTANCE_PENDING`,
  `ARS_02_PARTIAL_LEASE_BLOCKED`, `WORLD_PERSISTENCE_PARTIAL`,
  `CROSS_PLATFORM_NOT_RUN`, `BLOCKED_OWNER_SLOT`.

## 7. Sequential UE slot / rollback discipline

Integration heavy work must be queued sequentially, never parallel: check
foreign editor/UBT/cl processes and shared engine/DDC pre/post; use own
worktree outputs/logs/reports; on conflict stop heavy phase, do not kill
foreign processes. Failure of any required invariant/regression triggers stop
and evidence capture; fixes may only be owner-approved, never weaken asserts or
rewrite golden/old evidence. Full rollback/stop details in `MERGE-PLAN.md`.
