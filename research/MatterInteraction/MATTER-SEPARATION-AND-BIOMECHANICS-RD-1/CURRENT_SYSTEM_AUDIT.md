# CURRENT_SYSTEM_AUDIT — Gate A (R3 / baseline `7abb51be`)

Baseline: `codex/central-integration-1` @ `7abb51be6d543091abc9835c6a63f0f2b225ccae`
(`terralab/am-numerical-core-native-1`, `terralab/character-physics-native-1` and
`terralab/structural-matter-native-1` all start from this commit). Worktree:
`C:/Users/Hasee/Desktop/projekt/Game-MatterSeparationRD1`. All symbols/paths below are
read directly from this baseline; no production source was modified.

Legend: **IMPL** = implemented and reachable in production/tests, **EXP** = experimental /
test-room / lab candidate, **OFF** = feature exists but disabled/blocked, **STUB/UNKNOWN**.
Terminology: *physical structure loss* (bonds/continuum/rigidity), *geometric topology
change* (mesh/surface), *functional consequence* (control/actuator/resource graph) are
three distinct layers; the baseline currently implements only a subset of each and does
not tie them through one material/state ledger.

## 1. Real matter path in R3

| Stage | Real symbols / files / lines (baseline SHA) | State owner | Units | Status |
|---|---|---|---|---|
| MaterialId / profile | `FMaterialProfile` `Materials/MaterialProfile.h:27`; fields `:34-112`; `MakeStoneProfile :142`, `MakeIronProfile :153`, `MakeWaterProfile :174`, `MakeWoodProfile :214`, `MakeFleshProfile :234`, `MakeIceProfile :278`; catalog `Data/MaterialData.h/.cpp`; `UMaterialLabFixture::FindDataById` lookup in `Runes/SliceRouter.cpp:421` | `FMaterialProfile` (float), catalog asset/row | kg/m³, J/kgK, W/mK, K, GPa, MPa, J/kg, gameplay floats | **IMPL** (data-driven for thermal/phase; fracture thresholds partly gameplay) |
| Geometry | Procedural compound tree `Levels/MaterialLabSliceBody.cpp:747` `SpawnProceduralTree`, `:828` `CutCompoundAndSpawn`; FConvexPoly cm `Runes/SliceGeometry.h:9`; `RuneHybrid*` DynamicMesh/Voxel source `Runes/RuneHybridPlaneCut.h`, `RuneHybridSliceCut.h`, `RuneHybridVoxelSource.h` | `FConvexPoly` (`TArray<FVector>` float, cm); `FDynamicMesh3` (double, cm); voxel `FSnapshot` | cm (float) vs m (double) elsewhere | **IMPL** for SLICE convex/compound; **EXP** for DynamicMesh/voxel |
| Physical representation | `URunePhysicsComponent` (`Runes/RunePhysicsComponent.cpp`, 1357 lines) wraps Chaos primitive; `UGeometryCollectionComponent` fracture carriers; `USlicePieceComponent` (`Levels/MaterialLabSliceBody.h:12`) stores `EnergyJ`; `UMaterialStateComponent` thermal/phase; SPH water `Runes/WaterSphCore.*` | Chaos solver + RunePhysicsComponent + MaterialStateComponent + `UWaterSphCore`/lake volumes | Chaos kg·cm/s; SI façade `A*SI.h` DTOs | **IMPL** rigid game bodies; **OFF** SPH production stepping |
| Contact / field | `UThermalPropagationSubsystem` (`Materials/ThermalPropagationSubsystem.h`) Chaos PreSolve contact graph (`ContactGraph :95`), `ApplyPair :86`, `ThermalTickSeconds=0.25f`, `ThermalConductionScale=20000.f`, `ContactExpiryTicks=0` (`ThermalPropagationSubsystem.cpp:34-43`); `MaterialContactReactions`; `URunePhysicsComponent::AccumulateMaterialImpulse :935`; `Physics/MaterialReactions.*`, `EMNetworkSubsystem` | `UThermalPropagationSubsystem` edges + `UMaterialStateComponent` + `URunePhysicsComponent` | m² contact area; gameplay conduction scale; gameplay charge units | **IMPL** (thermal/chem contact graph); not general stress field |
| Stress / deformation | `FMaterialProfile::GetYoungModulusPa :122`, `GetThermalShockStressPa` `MaterialStateComponent.cpp:194`; `EvaluateThermalShock :204`; `URunePhysicsComponent::ComputeImpactLoad :977`, `EffectiveImpactThreshold :988`; `FractureGCShockUnitsPerMPa=20.f` `FractureGC.h:173`; `RuneHybridMaterialModel::ResistanceFraction` linear `SofteningPerK=.005`, min `.25` | profile + physics component | Pa in thermal-shock σ=EαΔT; gameplay shock units for impact/fracture; no full tensor | **IMPL (scalar triggers)**; no continuum stress/strain field |
| Damage / bond loss | Impact `HandleImpactHit` `RunePhysicsComponent.cpp:1049`; thermal/cast fracture `ApplyThermalShock` (calls `FractureGCProductionFracture` at `:301`); stress seam `ApplyFractureStress :1224`; `FractureGC::FractureGCShouldFracture` `FractureGC.h:37`; GC `FractureGCProductionCrumble :164`; voxel fracture `RuneVoxelFracture.*`; sparse fracture `RuneRoomSparseFracture.h:23,30-32,148-198` | `FRunePhysicsProfile`, `FractureThreshold/Brittleness`, `FProfile{Resistance,Anisotropy,Removal}` | gameplay shock units; declaration says *NOT calibrated material mechanics* (`RuneRoomSparseFracture.h:30`) | **IMPL (gameplay thresholds)**; **EXP** sparse fracture (test room); no bond/damage field tied to material E/σ/Gc |
| Separation / components | Cut: `SliceRouter::TrySlice` `SliceRouter.cpp:399` (compound path `:237`, static hull path via `SliceRouterHullPoly :85`); `SliceGeometry::ClipByPlane :166`; impact split `SliceContinuation::BreakAtImpact :139`; GC planar/runtime cut `FractureGC.cpp:90,140`; voxel sparse fragment flood `RuneRoomSparseFracture.h:160` | SliceRouter registry + `SliceRouterCompounds`; GC component; voxel snapshots | cm/float for SLICE; m/double for SparseVoxel/RigidBody | **IMPL** SLICE convex/compound; **IMPL** GC shatter (rendering caveat); **EXP** sparse voxel |
| New bodies / state transfer | `MaterialLabSliceBody::FSliceCutLedger` `MaterialLabSliceBody.h:31-39` (mass + energy only: `MSrcKg,MPiecesKg,MKerfKg,MChipsKg,MDustKg,ESrcJ,EPiecesJ,EKerfJ,ChipCount,CSrc,DeltaCSrc,KerfCm,CellCm`); `SliceContinuation::Transfer` `SliceContinuation.cpp:73` (intensive T/charge/profile, `Body->SetPhysicsLinearVelocity(... AtPoint(...))` `:134`); `FractureGC::FFractureGCHalfState` `FractureGC.h:59` (T/Phase/Charge/Volume/Centroid); `RuneRoomRigidBody::ValidateTransfer` `RuneRoomRigidBody.cpp:229` | ledger struct / actors; **no single ledger owner** | mixed cm/kg/J vs SI m/double | **IMPL** partial mass/thermal; **EXP** full SI validator unused in production |
| Surface / collision | SLICE pieces `UProceduralMeshComponent` + `FKConvexElem` (`SpawnPieceEx`, `SpawnCompoundPiece*`); `RuneHybrid*` `UDynamicMeshComponent` + native convex hull (`RuneHybridSliceCut.h:56-62`); GC Chaos convex hull (`FractureGC.cpp` pipeline comment `FractureGC.h:94-102`); cap raster/UV-ish slots `SliceGeometry::RasterizeCap`, `SliceField::RasterizeCapField` | component-local | cm/UE units | **IMPL** convex proxy/caps; **EXP** DynamicMesh; no skinning/soft surface |
| Adaptation / budget | `RuneActiveBodyBudget.*`; `SliceRouterMaxPiecesPerRoom=200` `SliceRouter.cpp:26`; `World/SimLoadGovernor.*` 3-level cap ladder `SimLoadGovernor.h:44-60`; `ArsContracts.h` shadow-only `FSarDecision bShadowOnly=true,bApplied=false`; visual LOD `Ars*Backend` | budget subsystem; ARS/SAR | counts/ms/MB | **IMPL** caps/telemetry; no structural representation LOD (coarse↔fine continuum) |
| Persistence / WMS | `World/ZoneStateSubsystem.*`, `World/ZoneSaveGame.h` `FZoneBodyRecord :136-163`; `Levels/ZoneBodyPersistence.cpp` `SnapshotBody :41`, `CommitCut :154`; `WMS/WmsCopperRuntime.*`, `WmsCopperBridge.h` `FWmsWriteScope`; `WmsCopperNotifyMutation/CutCompleted/NotifyActor` | `UZoneStateSubsystem` + WMS copper runtime | cm/float transform/velocity; kg/J double mass/energy | **IMPL only for TT5_Copper** scoped; other bodies return true without validation (`ZoneCopperId :113`, early return `:157`) |

## 2. Existing hooks that matter for this RD

- **Chaos / GeometryCollection**: `FractureGC` (source-mesh runtime cut, connection
  graph, `CrumbleActiveClusters`) is production for cast thermal/impact shatter. Known
  PIE caveats recorded in `AGENTS.md` (`PIE-CLAW-DIAG`): runtime GC fragments pass flags
  but are not rendered/moved in RHI-PIE; `ClusterGroupIndex` may hold leaves kinematic.
  Owner decision in `AGENTS.md`: cut path = SLICE, runtime GC excluded from cut path,
  GC remains for shatter; authored/baked GC is deferred. Do not treat GC as verified
  arbitrary cutting.
- **Procedural/Dynamic mesh**: `UProceduralMeshComponent` for SLICE pieces; UE
  `UDynamicMeshComponent` / `FDynamicMesh3` (`DynamicMesh/DynamicMesh3.h`) already a Game
  module dependency (`RuneHybridSliceCut.h:27-30`); `RuneHybridPlaneCut::Stage` wraps UE
  plane cut on closed mesh (`MaxInputTriangles=16384`, `MaxOutputTriangles=32768`).
  `RuneHybridSliceCut` explicitly documents that arbitrary static mesh sources are
  blocked (cooked LOD0 CPU access + seam boundary loops + open props).
- **Skeletal mesh / characters**: `PlayerCharacter.cpp:72-76`, `EnemyCharacter.cpp:20-24`
  use mannequin `USkeletalMeshComponent`; `RuneAnimDemoActor.*` uses skeletal mesh demo.
  Combat uses `HealthComponent` HP (`Runes/HealthComponent.*`), `SwordComponent` scalar
  `Damage=25.0f` and mesh bounds (`Combat/SwordComponent.h:18`), `EnemyComponent`
  `AttackDamage=20`. No soft tissue layers, no anatomical functional graph, no
  skeletal/soft-body cutting. `GetMesh()` skeletal mesh is visual/anim only.
- **Sword/contact**: `Combat/SwordComponent.*`; character `URuneParkour` (dash/double
  jump) untouched; `URunePhysicsComponent` handles body impacts and cast stress seam;
  `Runes/RunePhysicsStepTime.*` splits fixed step boundaries; `RuneRoomPairImpact.*`
  pair impact SI math. No Character↔structural contact handoff; native
  `character-physics-native-1` proposes adapters only.
- **Thermal / rune field**: `Materials/MaterialStateComponent.*`, `MaterialProfile.*`,
  `ThermalPropagationSubsystem.*`, `MaterialContactReactions.*`,
  `Materials/ThermalExpansionContact.h`; `Runes/RuneFieldSI.h`,
  `RuneFieldLedgerSI.h` (CANON: SI ledger tracks `PathWorkJ/SwitchingWorkJ`, **not
  heat**), `FieldResolution.*`, `FieldState.h`, `RuneEffectSolver.*`. Field deposit
  paths are gameplay/material routes; `SliceRouter`/`SliceField` manage kerf and cap
  fields separately.
- **Fracture**: `FractureGC.*`, `RuneVoxelFracture.*`, `RuneVoxelBlock.*`,
  `RuneRoomSparseFracture/Voxel/RigidBody.*`, `RuneHybridPlaneCut/BodyReplacement.*`,
  `Levels/SliceContinuation.*`, `SliceKerfChip.*`, `SliceHullCleanup.h`.
- **WMS hooks**: `FWmsWriteScope` gates `SliceRouter::TrySlice` admission (`:402-403`);
  `WmsCopperNotifyCutCompleted` inside `ZoneBodyPersistence::CommitCut :247`;
  `UWmsCopperRuntimeSubsystem` state machine in `WMS/WmsCopperRuntime.h`; only
  `TT5_Copper` is a WMS structural body. No general structural provider.

## 3. Implemented vs experimental vs off/stub (honest classification)

- **IMPLEMENTED (production/test reachable)**: `FMaterialProfile` enthalpy/phase/solid
  fraction; two-node thermal shock flag; thermal contact graph on Chaos contacts;
  SLICE convex/compound plane cut with kerf, mass/energy ledger, cap raster, chip
  ejection; SliceRouter wiring from `RuneCasterComponent.cpp:183` and
  `RunePhysicsComponent.cpp:282`; `SliceContinuation` repeat-cut + impact split;
  Zone persistence of Copper cut packet; GC runtime cut/crumble and voxel fallback;
  `SimLoadGovernor` cap ladder; ARS shadow contracts.
- **EXPERIMENTAL / TEST-ROOM**: `RuneRoomSparseVoxel/Fracture/RigidBody/Contact/
  ContactStep/StaticSupport/AtomicTransaction/GeneratedLifecycle`, `RuneHybrid*`
  (DynamicMesh/voxel/hybrid actor), `RuneRoom` F1–F5 tests. Pure SI math exists here
  (`RuneRoomRigidBody`) but has no production call site (`ValidateTransfer` is defined
  only in `RuneRoomRigidBody.cpp:229`; tests/adapters call it).
- **OFF / BLOCKED**: SPH production stepping OFF (STATUS/NEXT, `WaterSphCore` lazy/
  gated); known-red REST tests; `FractureGC` runtime GC rendering in PIE unconfirmed;
  WMS active only scoped Copper; `TerraLab R3` behavior not changed here.
- **STUB/UNKNOWN**: no general constitutive/stress solver; no bond/damage field; no
  volumetric tetrahedral cutting; no arbitrary concave/self-intersecting topology; no
  organism layered soft model; no functional graph; no material-independent structural
  event bus. `ArsMutableVisualBackend` scope is visual-only.

## 4. Duplication, ID and unit inconsistencies (found, not fixed)

1. **Multiple material identities**: `FName MaterialName` (`FMaterialProfile`),
   `UMaterialData` asset + `EMaterialType`, `FName CatalogId` (`FCompositionEntry`),
   `uint8 Material` voxel cell, `RuneRoomSourceMaterial::EPhysical`, `FName MaterialId`
   in `FZoneBodyRecord`. `SliceRouter` resolves material via lab fixture lookup
   (`FindDataById`) and special-cases `EMaterialType::Wood` to synthesize a two-ring
   density field with `Rho*(5/7)` / `Rho*(9/7)` and a stone cap contrast
   (`SliceRouter.cpp:194-218`). This is gameplay-specific, not a unified MaterialId.
2. **Two thermal states**: `FMaterialProfile`/`UMaterialStateComponent` (T, surface/core,
   enthalpy, phase, solid fraction, J) and `URunePhysicsComponent` (`Temperature`,
   `StoredCharge`, contact heat delta, gameplay capacities). `SliceContinuation::Transfer`
   syncs them manually (`:122-128`); `ApplyContactHeatDelta` is explicitly "diagnostic
   only signed contact transfer; does not affect temperature" for charge (`RunePhysicsComponent.h:195`).
   `ThermalPropagationSubsystem::ApplyPair` uses `ThermalConductionScale=20000.f`
   gameplay factor and float energy (`Energy = Difference * Conductance * AreaM2 * dt,
   :555-574`) while `FMaterialProfile` enthalpy is SI J/kg. Risk of double-counting heat
   between gameplay contact exchange and the SI/enthalpy path.
3. **Fracture / stress duplication**: RunePhysicsComponent impact load uses
   `0.5*m*v²` gameplay shock units, thermal shock uses Pa `EαΔT`, GC uses
   `FractureGCShockUnitsPerMPa=20` bridge, SparseFracture uses declarative
   `FProfile{Resistance,Anisotropy,Removal}`; SLICE ignores stress/energy threshold
   entirely (only solid phase + plane) and cuts with kerf. There is no single
   fracture-work ledger: GC/SLICE do not debit a `FractureJ` channel; `FRuneCastOutcome`
   has `EFractureJ` gameplay bucket separate from `RuneRoomRigidBody::FChannels`.
4. **Geometry/state ledgers**: SLICE `FSliceCutLedger` has mass + internal energy only
   (no momentum, angular momentum, inertia, composition per part beyond field entries);
   `ZoneBodyPersistence::CommitCut` checks mass (1e-6 rel) and energy (1e-4 rel) only
   and only for Copper; `FZoneBodyRecord` stores velocities/transforms but no momentum
   or generation hash; `RuneRoomRigidBody::FConservation/FTransferDiagnostics` is SI and
   complete but test-room only. `FFractureGCHalfState` stores T/Phase/Charge/volume/
   centroid only; GC pieces rely on Chaos mass properties.
5. **Units mixed**: Chaos cm, kg, s (impulse kg·cm/s; `×100` to N·s); `PhysicalUnits.h`
   and `RunePhysicsTuning::UEMetersPerCentimeter` conversions; `FMaterialProfile`
   GPa/MPa vs SI Pa accessors; `SliceGeometry` cm/float; `SliceField` cm/J/kg·K; Sparse
   voxel input `OriginM/CellSizeM` m/double; `RuneRoomRigidBody` m/double; Water ledger
   double but water body uses Chaos cm façade. `1 J = 1e4 kg·cm²/s²` (CANON §4).
6. **Mesh topology limits**: SLICE static path only picks the largest convex element or
   largest box (`SliceRouterHullPoly :85-182`) and requires a closed outward hull;
   `SliceGeometry::IsWatertight` is unoriented edge count (AGENTS: does not catch
   inconsistent winding); `RuneHybridPlaneCut` requires closed `FDynamicMesh3` and
   rejects open/seam-split sources; `SliceGeometry::ClipByPlane` is convex-only with
   `PlaneEpsCm=1e-3`; non-convex/self-intersecting/non-manifold unsupported. Cap
   construction sorted around section centroid (AGENTS fix); grazing clips delegated
   to dominant side. No volumetric tetrahedral/topology surgery; no UV/material-slot
   continuity contract; no collision-proxy/skinning mapping beyond convex element
   rebuild.
7. **Timestep / scheduling**: Chaos physics step vs `ThermalTickSeconds=0.25 s` fixed
   timer (`PropagateHeat`), `RunePhysicsStepTime` fixed-step boundary splitting, GC
   deferred crumble timers, SliceRouter event-time zero-duration cut, SparseFracture
   job pump per-frame work cap (`Pump clamps to 4096 elementary units`), impact
   cooldown/window budgets. No common step/event order between mechanical fracture,
   topology commit, thermal propagation and WMS commit; thermal conduction is a
   `float` timer path without SI ledger; water/SPH has own CFL/substeps.

## 5. What is actually confirmed in R3 vs only claimed

**Confirmed by code/gates in baseline (read-only evidence; no test re-run in this task):**
- Plane-cut mass/energy ledger and kerf/chips for procedural compounds exists with
  explicit SLICE tests/gates (SLICE-1/2/3/4/5, SLICE-GRAZE-2, FIELD-RES-1 in
  `Levels/level-gates.json` / STATUS); `SliceContinuation` supports repeat cuts and
  impact break; `CommitCut` rejects mass/energy ledger mismatch for `TT5_Copper`
  (1e-6/1e-4 rel) and rolls back spawned children on failure (`SliceRouter::FinishCut :72-76`).
- Thermal/phase enthalpy model, solid fraction (LOG-44), two-node thermal shock
  σ=EαΔT with tensile compare, thermal contact graph fed from Chaos PreSolve
  (`ThermalPropagationSubsystem`) — code + tests exist (`Materials/*Tests.cpp`,
  FI1/FI2/FI3 pass recorded in CANON §4).
- Water SI/ledger work is scoped and partially blocked: WATER-2-LEDGER/STAB pass scoped;
  SPH-PRESSURE-SI-1 BLOCKED (75/79); production SPH stepping OFF; known-red REST tests
  (STATUS 2026-12-14 / NEXT). Do not treat water as universal fluid separation.
- GC runtime cut produces clustered convex collections (code path), but PIE
  rendering/motion of runtime GC fragments is unconfirmed and `ClusterGroupIndex`
  kinematic-leaf caveat is recorded in AGENTS (`PIE-CLAW-DIAG`).

**Claimed/implied but NOT confirmed as arbitrary matter separation:**
- "Universal fracture" via `ApplyFractureStress`/`FractureGCTriggerFracture` is a
  scalar gameplay shock threshold into GC/voxel, not a stress/strain/energy field;
  fracture work is not balanced against external work or tracked in SI; object is
  hidden on fracture (`RunePhysicsComponent.cpp:1185`, 301 etc.) and replaced by
  up to 4 GC pieces (`RequestedPieces=4`) or voxel debris. PIE checks of fragments
  failed per AGENTS.
- Arbitrary cutting of baked/static non-convex meshes, multi-hull static bodies,
  open shells, skeletal/soft characters, or volumetric bodies — not present.
- Soft tissue/organism layered model, functional anatomy, necromantic control
  source, separated-component functional state — not present (only HP + flags).
- WMS structural persistence for arbitrary materials — only `TT5_Copper` scoped;
  non-Copper bodies bypass persistence validation (`ZoneCopperId` early return
  `ZoneBodyPersistence.cpp:157`).
- `RuneRoomRigidBody` SI conservation kernel is not wired to the player cut path;
  `RuneRoomSparseFracture` is test-room only (`ARunePhysicsTestRoom` capability
  tickets) and its material coefficients are declared gameplay abstractions.

## 6. Consequences (what is missing for the RD mission)

1. No material-agnostic fracture criterion coupled to a constitutive stress/strain
   field and a fracture-energy ledger; thresholds are gameplay scalars or E3 lattice
   calibration (E3 FAIL/open).
2. No unified MaterialId + DTO chain from catalog → geometry → physical body →
   fracture → child state → WMS identity → ARS/SAR representation.
3. No topology transaction that pre-validates closedness/orientation/mass/COM/
   momentum/angular momentum/inertia/enthalpy/composition and rolls back atomically
   for the general SLICE path (only mass/energy and only Copper are checked).
4. Geometry is convex/procedural-centric; no general volumetric/concave cutting,
   self-intersection policy, or skinning/UV/material-slot preservation contract.
5. Character/organism has HP and skeletal visuals, not layered soft bodies and
   functional graph separated from geometry.
6. Persistence/adaptation have no structural object model/lineage/generation dedup
   beyond scoped copper; no structural ARS/SAR representation LOD; budget limits
   silently refuse rather than continue/report backlog for SLICE (`max 200 pieces`).
7. No cross-system structural event bus with single-authoritative ownership; heat,
   impulse and fracture channels can be double-counted across gameplay/SI ledgers.

## 7. Ownership calls for Gate I (summary; details in INTEGRATION_HANDOFF.md)

- MaterialId/catalog/thermal/phase: **Materials (SPF/Matter)** — extend, do not fork.
- Structural state/topology transaction/ledger: **SMS (new structural layer)** —
  `RuneRoomRigidBody`/`RuneRoomSparseVoxel` are the closest real DTOs/validators but are
  test-room; production SLICE needs an adapter to one authoritative ledger.
- Geometry backend: UE GeometryFramework (`FDynamicMesh3`/`UProceduralMeshComponent`)
  already in module; external backend (e.g. Manifold/CGAL/libigl) only after license and
  comparison review (see `MODEL_COMPARISON.md`, `LICENSE_MATRIX.md`).
- Contacts/rigid lifecycle: **Chaos + Character** own contacts/impulses; structural
  layer consumes/proposes events; no second contact solver at runtime.
- Fluid/AM: **AM/SPH core** owns water state/ledgers; production SPH OFF; keep
  proposal interface.
- WMS: durable revision/identity provider must be added for structural bodies (currently
  Copper-only); ARS/SAR read-only consumers (shadow-only contract).
- WGS: initial procedural shapes/material profiles; no rat invented structural
  generator; procedural trees are a lab compound, not a general WGS structural API.
