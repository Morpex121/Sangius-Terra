# WATER SHAPE CONTRACT CANDIDATE + ELIGIBILITY POLICY (R05 / F-NH-07)

Status: **CANDIDATE CONTRACT ONLY**, not implemented, not ratified; current
`wgs.plan/1`/projection bytes unchanged; `DESCRIPTOR_ONLY` stays
`DESCRIPTOR_ONLY`, MAPPED=0. No production physics/Terrain/Bridge changes and
no new body/actor/save/actuator.

## 1. Read-only consumer evidence (Game baseline `9058f15d...`)

- `Terrain/StTerrainChunk.h:52-55`: `FWaterVolumeDescriptor { FBox2D BoundsCm;
  float SurfaceZCm; }`; `BuildWaterDescriptors` emits contiguous below-sea cell
  rectangles (`StTerrainChunk.cpp:170-216`).
- `Terrain/StTerrainWaterBridge.cpp:29-92`: `StTerrainWaterBridgeVolumeCm3`
  uses `Desc.BoundsCm` cell centers to sum `CellArea * (SurfaceZCm - cell
  height)`; `BuildWaterBodies` (`:95-132`) derives `MassKg = density *
  VolumeCm3 * 1e-6`, `TemperatureK = WaterSph::WaterRefTemperatureK`, bounds
  and expects `ApplyWaterBodiesToCore` (`:135-161`) to apply ONE REST body to
  `WaterSph::FCore` (others skipped warning). Thus **BoundsCm/SurfaceZCm are
  consumed as actual water volume, not broad phase**.
- Disc `water_body` radius 1500 mm -> r=1.5 m: exact disc area `pi*1.5^2
  = 7.0685834705770345 m^2`; AABB area `3*3 = 9 m^2`; relative geometric excess
  `9 / (pi*2.25) - 1 = 4/pi - 1 = 0.2732395447351627` (~27.32395%) at equal
  depth, density and flat relief. This is NOT a universal error for arbitrary
  relief/depth; do not compensate area by altering density/depth (different
  physical geometry).

## 2. Reference eligibility policy (implemented, non-mutating)

`tools/wgs/wgs_ref/terralab_eligibility.py`:
`evaluate_water_eligibility(plan, projection, *, catalog_authority_resolved=False,
trusted_wms_transaction=None, shape_contract=None)` returns
`wgs.water-eligibility/1` decision:
- `physical_materialization_allowed=false`, `physical_apply_allowed=false`,
  `production_authorized=false` ALWAYS in this gate;
- `inspection_allowed` / `broad_phase_bbox_allowed` true for a valid inspectable
  descriptor (inspection/reference descriptor parsing unaffected);
- fail-closed reasons: `LOSSY_DISC_TO_AABB`,
  `DESCRIPTOR_MISSING_REQUIRED_FIELDS`, `MISSING_SHAPE`, `MISSING_DEPTH`,
  `MISSING_TEMPERATURE`, `MISSING_MATERIAL`, `UNKNOWN_WATER_TARGET_TYPE`,
  `UNKNOWN_WATER_MAPPING`, `NO_WATER_FEATURE`, `CATALOG_AUTHORITY_UNRESOLVED`,
  `WMS_TRANSACTION_REQUIRED`, `WMS_TRANSACTION_NOT_AUTHORITATIVE_IN_GATE`,
  `SHAPE_CONTRACT_CANDIDATE_ONLY`, `PRODUCTION_MATERIALIZATION_NOT_AUTHORIZED`,
  `ACTUATOR_GRANT_NONE_IN_THIS_GATE`;
- even a hypothetical shape-preserving candidate contract (exact disc geometry,
  depth/surface, initial temperature/material, caller-supplied authority
  booleans/transaction) can set `hypothetical_conditions.all_reference_conditions_met=true`
  but still returns physical apply false / production unauthorized — no
  actuator grant is implied by passing hypothetical inputs;
- inputs are never mutated; golden mixed plan/projection bytes/hash unchanged.

## 3. Candidate `wgs.water-shape-contract.candidate/1` (future, not implemented)

Needed before any shape-aware physical boundary (owner decision, not choosing
someone else's physics):
- **Original geometry**: exact disc/other shape in integer mm, center/radius or
  closed polygon, region + owner `logical_id`, plan/projection hash, source pin;
  no silent bbox substitution; if bbox is published it is explicitly
  broad-phase-only.
- **Vertical / depth / bottom semantics**: surface elevation, bottom/bed
  definition, depth vs terrain integration, relief sampling convention,
  cross-region/multi-chunk ownership of a shape spanning boundaries.
- **Initial thermodynamic state**: initial temperature K, phase/fraction
  semantics, reference density/cp from pinned material row, units.
- **Material pin**: `material_id`, catalog source + catalog_sha256 +
  row_sha256; catalog authority resolved by owner (Game/SPF pins differ today;
  no unification in WGS).
- **Volume / mass / energy**: exact integration over terrain/geometry,
  `mass` and energy conservation rules, tolerance/no silent approximation,
  explicit no-compensation policy (density/depth may not absorb shape error).
- **Authority/WMS**: only a ratified WMS transaction/identity/virgin
  authorization can permit creation; WGS reference eligibility is advisory,
  never actuator.
- **Tolerance**: declared numeric error budget and comparison against exact
  geometry; failure -> refusal with diagnostics, no fallback bbox.

## 4. Tests (R05)

- Golden mixed eligibility: deny physical, inspect allowed, lossy/depth/temp/
  material/catalog/WMS/production reasons present; independent numeric area
  example equals pi*2.25 / 9 / 4/pi-1; inputs unchanged.
- Missing plan/projection depth, temperature, material, shape, target_fields,
  unknown target type/status -> specific rejection codes; no water -> reject.
- Hypothetical shape-preserving contract with caller-resolved authority flag and
  transaction -> reference conditions met but physical/production still false;
  inspection works; no golden changes.
- Existing /1 plan/projection remain byte-identical; MAPPED=0, DESCRIPTOR_ONLY=1.
