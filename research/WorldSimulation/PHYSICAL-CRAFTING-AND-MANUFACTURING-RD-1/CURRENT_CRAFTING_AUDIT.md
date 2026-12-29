# CURRENT_CRAFTING_AUDIT — Gate A

Audited tree: `7abb51be6d543091abc9835c6a63f0f2b225ccae` (`codex/central-integration-1`, TerraLab R3 candidate).
All paths and line numbers are relative to `Game/` at that SHA. Evidence is source inspection and the gate
docs already in the tree; no UE build/test was run in this session.

Status vocabulary: `IMPLEMENTED_RUNTIME`, `IMPLEMENTED_DISABLED`, `SOURCE_ONLY`, `RD_ONLY`,
`DESIGN_ONLY`, `ABSENT`, `UNKNOWN`.

## 1. Material catalog, identity and data

| Finding | Status | Evidence |
|---|---|---|
| Material catalog CSV (5286 rows, 38 columns including density, t_melt, t_boil, strength, mohs, kth, elec, specific heats, latent fusion/vaporization, young_modulus, thermal_expansion, porosity, tensile_strength, activation_energy, origin/gangue/yield_pct) | IMPLEMENTED_RUNTIME (data) | `docs/data/materials.csv`; `Game/Data/MaterialData.cpp:100` `UMaterialData::ImportFromRow`; `Game/Data/MaterialData.cpp:37` `UMaterialData::ToProfile` |
| MaterialId type is `FName MaterialId` on `UMaterialData`, no single global numeric MaterialId | IMPLEMENTED_RUNTIME | `Game/Data/MaterialData.h` (`FName MaterialId`); `Game/Data/MaterialData.h:186,189` |
| Catalog is expandable; row count is data, not code invariant | IMPLEMENTED_RUNTIME | `docs/data/materials.csv`; `Data/DataSchemaTests.cpp`; AGENTS DATA-COUNT-FREE law |
| Provenance/history per material entity beyond `origin` column | ABSENT | no `Provenance` symbol in `Materials/*`; `ZoneSaveGame.h` records only material id/state fields |
| Multiple species/element composition on a body | ABSENT | `FMaterialProfile` has one `MaterialName`; no species array; `FZoneFieldEntry` carries `CatalogId`/`Fraction` only for slice field sampling (`WMS/WmsCopperRuntime.h:21-38`) |

## 2. Material state: phase, enthalpy, density, volume, damage

| Finding | Status | Evidence |
|---|---|---|
| Single-material physical profile (`FMaterialProfile`) with `Density_kgm3`, cp, kth, melting/boiling, solid/liquid/gas cp, latent heats, Young modulus, tensile strength, porosity | IMPLEMENTED_RUNTIME | `Game/Materials/MaterialProfile.h:25-145` |
| Enthalpy contract: `EnthalpyJPerKgAtTemperature` (line 120), `GetStateFromEnthalpy` (line 156), `AddHeatEnergy` (line 222), `AddVolumetricHeatEnergy` (line 251) | IMPLEMENTED_RUNTIME | `Game/Materials/MaterialProfile.cpp:120,156,222,251`; tests `Materials/MaterialEnthalpyTests.cpp`, `Materials/MaterialTests.cpp` |
| Gradual `SolidFraction` across fusion plateau | IMPLEMENTED_RUNTIME | `MaterialProfile.h:72`; `MaterialProfile.cpp:240-244` |
| Thermal state component: `MassKg`, surface/core temps, `ApplyHeatEnergy`, `ApplyVolumetricHeatEnergy`, thermal shock, burning | IMPLEMENTED_RUNTIME | `Game/Materials/MaterialStateComponent.h:30-115`; `.cpp:84-176` |
| `PlasticDeformation` is a scalar field only; no yield-surface, backstress, hardening law, or return mapping | DESIGN_ONLY / field | `MaterialProfile.h:90` `float PlasticDeformation`; no J2/yield symbols in tree |
| Plasticity, wear, damage mechanics as general constitutive model | ABSENT | no return mapping / hardening / wear symbols in `Source/Game` |
| Density/volume derived from authoritative geometry vs catalog | MIXED | `SliceGeometry::Volume(Poly) * 1e-6 * rho` at `Levels/MaterialLabSliceBody.cpp:588`; geometry provides volume for slice pieces; profile provides rho |

## 3. Material transformations and reactions

| Finding | Status | Evidence |
|---|---|---|
| Four fixed transformations: `CharToCharcoal`, `MeltToLava`, `FreezeToIce`, `OxidizeToRust` | IMPLEMENTED_RUNTIME (narrow) | `Game/Materials/MaterialTransform.cpp:8-49`; `MaterialTransform.h:14-22,49` |
| Transform driven by threshold time/temperature; product density/conductivity scales | IMPLEMENTED_RUNTIME (narrow) | `MaterialTransform.h:40-66`; `MaterialTransform.cpp:49-120` |
| General user-defined recipes / technology maps | ABSENT | no `Recipe`/`Crafting`/`Manufactur` symbols in production headers; only named transform enum |
| Contact reactions / Arrhenius progress | IMPLEMENTED_RUNTIME (field chemistry) | `Materials/MaterialContactReactions.*`, `Physics/MaterialReactions.*`, `Materials/MaterialProfile.h:106-110` |
| Thermal propagation subsystem and thermal shock | IMPLEMENTED_RUNTIME | `Materials/ThermalPropagationSubsystem.*`, `MaterialStateComponent.h:86-110` |
| Casting of molten material (molds, filling, shrinkage) | ABSENT | `Source/Game/Casting/*` is rune casting (`CastDispatcher`, `CastRequest`, `CastSnapshot`), not manufacturing casting |
| Mixing / alloying / composition blending | ABSENT | no composition blend API; `FMaterialProfile::MaterialName` replaced by transform table only |

## 4. Cutting, topology transactions and mass ledgers (SLICE)

| Finding | Status | Evidence |
|---|---|---|
| Slice opt-in registry: `SliceRouter::RegisterSliceable/RegisterCompound/TrySlice`, `TryImpact` | IMPLEMENTED_RUNTIME (opt-in) | `Game/Runes/SliceRouter.h:9-30`; `Runes/SliceRouter.cpp:399` `TrySlice` |
| Plane cut ledger (`FSliceCutLedger`), convex pieces, mass from volume*rho, composition field distribution | IMPLEMENTED_RUNTIME | `Levels/MaterialLabSliceBody.h:31`; `Levels/MaterialLabSliceBody.cpp:207,217,588,1111` |
| Continuation of material state/fields to children on cut | IMPLEMENTED_RUNTIME | `Levels/SliceContinuation.cpp:73` `Transfer`; called `SliceRouter.cpp:68` |
| Cut commit to zone persistence: `ZoneBodyPersistence::CommitCut` with parent tomb + pieces + dust | IMPLEMENTED_RUNTIME (copper-scoped persistence) | `Levels/ZoneBodyPersistence.cpp:154-190`; `Runes/SliceRouter.cpp:72` |
| Kernel fixes already in baseline: cap sorted around section centroid, grazing fallback, exact kerf remainder, watertight convex hull | IMPLEMENTED_RUNTIME | AGENTS canon; `Levels/SliceMaterialMemoryTests.cpp`, `SliceContinuationTests.cpp`; no re-verification by build this session |
| E3 "cut survives and restores after reload" fully closed | UNKNOWN / OPEN | `docs/PLANET-PLAN.md:194`; WMS copper-only evidence; docs/Terralab open blockers; not closed here |
| General non-convex / multi-material topology transaction with rollback | ABSENT | `SliceRouter` convex/compound path; no general transaction API (`TrySlice` returns bool, no rollback token) |
| Explicit chips/offcut entity ledger as material sinks | PARTIAL | slice dust record in `ZoneBodyPersistence.cpp:189`; kerf chips exist in SLICE-3; no general mass ledger DTO |

## 5. Physics, mass/inertia and contacts

| Finding | Status | Evidence |
|---|---|---|
| SI/UE conversion constants centralised | IMPLEMENTED_RUNTIME | `Physics/PhysicalUnits.h:1-60` |
| Body mass/inertia overrides, convex collision for slice pieces, inertia tensor scale | IMPLEMENTED_RUNTIME | `Levels/MaterialLabSliceBody.cpp:158,173,181,396,407,419`; AGENTS constraints on convex ≤64 vertices |
| Rune physics component: gravity/interaction/impact/capture hooks, `MarkInteracted` | IMPLEMENTED_RUNTIME | `Runes/RunePhysicsComponent.h:44,81,129`; `.cpp:1227,1339` |
| Chaos contacts and contact graph registry | IMPLEMENTED_RUNTIME | `MaterialStateComponent.h:18-20` (`OnRegister/OnUnregister`); `MaterialContactGraphTests.cpp` |
| Structural matter (SMS) deformation/fracture on baseline | SOURCE_ONLY / separate branch | branch `terralab/structural-matter-native-1` @ `6f23e8ea…`; baseline has docs/SMS-TERRALAB-SUPPORT-LOSS-1 and Terrain support-loss stand, not unified SMS runtime |
| AM/SPF unified matter core on baseline | NOT MERGED | branch `terralab/spf-am-unified-matter-core-1` @ `b9582e2b…`; baseline only references in Central/ARS tests and docs |
| Character physics native | separate branch | `terralab/character-physics-native-1` @ `5d6dea12…`; baseline has `Characters/PlayerCharacter.*` |

## 6. Tools, equipment, player interaction

| Finding | Status | Evidence |
|---|---|---|
| Sword combat component with hardcoded `Damage=25`, parry window | IMPLEMENTED_RUNTIME (combat-only) | `Combat/SwordComponent.h:6-24` |
| Physical tool properties (hardness, edge geometry, tool wear, work capacity) | ABSENT | no hardness/wear fields on `USwordComponent`; material `mohs` column exists in CSV but unused for tool physics |
| Player rune loadout: slots, chain, picker, `CastAtCursor` | IMPLEMENTED_RUNTIME | `Runes/RuneLoadoutComponent.h:13-115`; `Runes/RuneCasterComponent.cpp:365` |
| 44 runes declared in `ERuneId`; `DT_Runes.csv` has 10 data rows | IMPLEMENTED_RUNTIME (mismatch note) | `Runes/RuneTypes.h:7-52` (44 UMETA entries); `Content/SangiusTerra/Runes/DT_Runes.csv` (10 rows) |
| Player physical interaction inventory/items DTO | ABSENT | `git grep -l -E "Inventory|ItemStack|ItemDTO|FItem" -- Source/Game/*.h` returned no matches |
| Equipment/station as physical object (work area, fixture, clamp, energy source, waste) | ABSENT | no station/workbench symbols; only test/lab fixtures (`Levels/MaterialLab*`) |
| Yard joint physics constraint (playable demo link) | IMPLEMENTED_RUNTIME (demo) | `Playable/PlayableYardJoint.cpp:24-75` creates locked `UPhysicsConstraintComponent` when gap≤3 cm; no material interface |

## 7. Persistence, WMS, ARS, SimLoad, water

| Finding | Status | Evidence |
|---|---|---|
| Zone save game with `FZoneChangeRecord`, `FBodyStateContainer`, `FZoneBodyRecord` (mass, internal energy, solid fraction, parts/fields) | IMPLEMENTED_RUNTIME | `World/ZoneSaveGame.h:13-195` |
| WMS copper runtime subsystem, opt-in `ST.Wms.CopperRuntime` default 0, restore/handoff states | IMPLEMENTED_DISABLED (opt-in) | `WMS/WmsCopperRuntime.cpp:56`; `WMS/WmsCopperRuntime.h:74-165`; `WmsCopperBridge.h:8-10` |
| WMS structural provider for general matter | ABSENT | envelope provider is `GAME_COPPER_BODY_ZONE` v1.1 (`WMS/wms_envelope.h:10-11`); AGENTS notes WMS structural provider absent |
| ARS/SAR shadow adapter | IMPLEMENTED_DISABLED (shadow only, default OFF) | `ARS/ArsContracts.h:1-100`; `IsDefaultActivationEnabled()` returns false; actuator denied |
| SimLoadGovernor budget ladder (frame p95, grain pressure, census) | IMPLEMENTED_RUNTIME | `World/SimLoadGovernor.h:1-80` |
| Water SPH pure math core + facade; production SPH stepping OFF (SPH-PRESSURE-SI-1 BLOCKED, AM-03B paused) | IMPLEMENTED_DISABLED / BLOCKED | `Runes/WaterSphCore.h:1-100`; STATUS.md lines; AGENTS water section |
| WGS genesis materialization | SOURCE_ONLY / read-only harness | branch `terralab/wgs-genesis-foundation-1` @ `4da50c0d…`; `Terrain/StTerrainWgsNativeReadonlyHarnessTests.cpp` |
| WorldSim production items/economy | separate branch | `terralab/world-simulation-native-1` @ `acce7359…`; not merged into baseline source |

## 8. Explicitly checked and absent (crafting-specific)

Searched all production headers/sources (`git grep -l -i -E "Recipe|Crafting|CraftStation|Workbench|Manufactur|Provenance|Quality"` and broader tool/join/wear terms):

- recipes/technology cards/DAG scheduler: ABSENT;
- crafting stations/forges/anvils (only `MaterialLabAssets.h:11` comment: no ingot/ore/metal/anvil mesh); ABSENT;
- tool wear/durability, quality scalar: ABSENT;
- joining/welding/soldering/adhesive bonds/interface energy: ABSENT (only test/demo yard constraint);
- homogeneous/heterogeneous material merging/splitting with composition: ABSENT (slice splits geometry/fields, not composition species);
- general topology transaction with snapshot/rollback/idempotency: ABSENT (SliceRouter uses direct calls; WMS copper has op audit);
- physical forming/plasticity return mapping: ABSENT;
- casting/mold filling: ABSENT;
- agent/automation craft interface: ABSENT (WorldSim on separate branch has simulation, not material process ops).

## 9. Reusable without a new algorithm (summary)

1. `FMaterialProfile` enthalpy segments + solid fraction (SI conversion still needed; the existing struct is float-based).
2. `Physics/PhysicalUnits.h` SI↔UE constants.
3. Material catalog + `UMaterialData::ImportFromRow/ToProfile` (data source for properties, with provenance flagging).
4. Slice plane clipping/ledger/continuation/CommitCut path for convex geometry removal and topology commit (reuse, not duplicate).
5. `FZoneBodyRecord`/`FBodyStateContainer`/`ZoneSaveGame` as persistence carrier (extend via proposed DTO, not rewrite).
6. `WmsCopperRuntimeSubsystem` audit/write-scope pattern as template for transactional mutation, not as general provider.
7. `ARS` schema negotiation and shadow caps as budget proposal template.
8. `SimLoadGovernor` LOD/budget ladder for adaptive production budgets.
9. Water SPH ledger double-accumulator convention (but NOT its stepping, which is OFF/blocked).
10. Rune casting pipeline (`CastDispatcher`, `CastAtCursor`, 44-rune enum) as the existing "field/physical impact" port; new operations must plug into it, not create a second magic authority.

## 10. Open cross-system blockers (not closed by this research)

- E3 cut persistence/restore: OPEN (copper-only evidence; WMS structural provider absent).
- HIGH-04: referenced in task brief as open; exact identifier was not found in this baseline's docs by grep, so recorded UNKNOWN/OPEN with no closure claim.
- SPH stepping OFF: confirmed (`WaterSphCore.h`, STATUS/NEXT); production SPH stepping not enabled.
- Copper-only WMS: confirmed (`WmsCopperBridge.h`, `WmsCopperRuntime.h`, `wms_envelope.h`).
- Thermal duplications: `FMaterialProfile` enthalpy is float-based while WMS ledger/body fields are double (`WmsCopperRuntime.h:45-60`, `FVolume.MassKg double`); `ZoneBodyRecord.InternalEnergyJ` is double but profile `InternalEnergy_J` float — mark duplication/risk, not fixed here.
- SAR/SPF schema mismatch: schema pin `ars.sar.shadow.sample.v1` (`ArsContracts.h:25`); WMS envelope `GAME_COPPER_BODY_ZONE` v1.1; not unified; mark open, no edits.
