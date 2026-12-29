# SOURCE_MAP — path:line@SHA (actual symbols verified read-only)

All SHAs from `INPUT_LOCK.json`. Line numbers are from the corresponding
candidate worktree files (read-only). Native manifests place paths relative to
repo root; RD packages relative to package root under `Game/docs/<ID>/`.

## Core anchors used for contracts

- `Game/docs/WATER-ADAPTIVE-INTERFACE-AND-STABILITY-RD-3/src/cpp/WaterTransferLedger.h:59@b51c5ea7ffdfee5ab50e67fe00222ff0438707aa` — `class FTransferLedger` (single authority region ledger, snapshot/plan/validate/commit/rollback).
- `.../WaterTransferLedger.h:68` `Plan(...)`, `:84` `Commit(...)`, `:109` rollback invariant, `:150` events.
- `.../src/cpp/WaterDfsphR3.h:136@b51c5ea7...` — `class FCoreDfsphR3`, `:35` `EStatus`, `:56` `FParams`, `:113` `FLedgerR3`, `:128` `FStepResult`.
- `Game/Source/Game/AM/AMNumericalCore.h:12@72763a869ccb2e389324a36182cabd0811cfb9cf` — `namespace AmNumerical`; `:17` `EPrecision`, `:25` `EQuantity`, `:43` `EStatus`, `:64` `FVec3d`, `:112` `ApplyFieldScalarF64`, `:114` `ApplyFieldScalarF32`, `:130` `FCpuFeatures`, `:145` `FDispatchDecision`, `:154` `ResolveBackend`.
- `Game/Source/Game/Materials/Matter/MatterAdapters.h:17@e781300f8fdd00273754effaecbd5ed22f3efcef` — `namespace MatterNative`; `:43` `MatterNativeBuildEnthalpyMaterial`, `:68` `FMatterFieldSourceSpec`, `:99` `MatterNativeCaptureFieldSource`.
- `Game/Source/Game/Materials/Matter/MatterThermalCore.h:59@e781300f...` — `class FMatterPhaseCV`; `:71` `AddHeat`; `:110` `class FMatterThermalGraph`; `:120` `Step`.
- `Game/Source/Game/CharacterPhysics/CharacterPhysicsContact.h:20@5d6dea12112d840958645c4a3f20b6a023241b51` — `SolveCollision1D`; `:111` `EffectiveMassAtPoint`; `:113` `SolvePointContact`.
- `Game/Source/Game/CharacterPhysics/CharacterPhysicsAdapters.h:67@5d6dea12...` — `FStructuralContactRequest`; `:87` `ValidateStructuralContactRequest`; `:89` `BuildStructuralContactRequest`; `:101` `PublishStructuralContact`; `:108` `FSPFPhysicsAudit`; `:130` `FWMSCharacterDurableRequest`.
- `Game/Source/Game/SMS/SmsTypes.h:14@6f23e8ea053966f849fe56a5455922e5de360998` — `namespace SmsNative`; `:103` `FSmsLedger`; `:214` `FSmsModelSelection`.
- `Game/Source/Game/SMS/SmsFragments.h:20@6f23e8ea...` — `FSmsFragment`; `:42` `SmsAggregateFragments`; `:46` `FSmsConservationResult`; `:63` `SmsCollisionProxyOracle`.
- `Game/Source/Game/WorldSimNative/WorldSimNativeAdapters.h:23@acce73593d514351014e3eaf91b3cd29ee588485` — `FWsEntityIdentity`; `:37` `FWsMaterializationRequest`; `:50` `WsAdapterBuildMaterializationRequest`; `:56` `IWsAbsoluteClockSource`; `:63` `EWsSimMode`; `:65` `FWsClockCursor`.
- `Game/docs/MATTER-SEPARATION-AND-BIOMECHANICS-RD-1/src/cpp/MatterSeparationTypes.h:7@f6082f32c19552b3a48a5218226bf84466d843ee` — `namespace MatterSeparationRd`; `:34` `FStableId`; `:62` `FLedger`; `:75` `FBodyState`; `MatterSeparationFunctionalGraph.h`, `MatterSeparationTopology.h`, `MatterSeparationSoftMaterial.h`.
- `Game/docs/PHYSICAL-CRAFTING-AND-MANUFACTURING-RD-1/src/cpp/CraftOperationTransaction.h:19@84bee5b0e666a9d4793b08fbceccc934ec4dc1cc` — `class FOperationTransactionStore`; `CraftProcessTypes.h`, `CraftProcessGraph.h`, `CraftMaterialStateView.h`, `CraftPropertyQuery.h`, `CraftProcessHistory.h`.
- `Game/docs/SPACETIME-AND-GRAVITATIONAL-FIELDS-RD-1/src/cpp/SPACETIME_FIELDS_CORE.h:17@70bbb4dee3bbc1c141781c2b3cb42a19bcac05f3` — `namespace StSpacetimeFields`; `:49` `FFieldSample`; `:78` `FClockDomain`; `:98` `class FClockScheduler`; `:120` `FPortalTransform`; `:137` `FAffineChart`; `:150` `FRegionState`.
- `Game/docs/ELECTROMAGNETIC-MATTER-INTERACTION-RD-1/src/cpp/EmTypes.h:11@3e2d2f22dbdbec86256a8d70f9005b134cebf7ca` — `namespace EmRd1`; `:82` `FEventKey`; `:100` `FStatus`; `EmChargeThermalTransaction.h:15` `FThermalState`; `:60` `FJouleEvent`; `:67` `ETransactionStatus`; `:69` `FTransactionPlan`.

## Package-side maps (read-only candidates)

| Package | SHA | Key sources |
|---|---|---|
| STRUCTURAL-REFERENCE-RD-1 | `61db3d35afb327d8b1f58fd684670a540488e424` | `scripts/`, `src/structural_ref/{connectivity,fem,lattice,lifecycle,nodebeam,oracles,peridynamics}.py`, `tests/` |
| MATTER-INTERACTION-RD-1 | `becf3ed7768305ee001b4a19493574fd937ed30e` | `src/matter_rd/{active,coarse,gas,reaction,thermal,order,experiments,mutants}.py` |
| WORLD-SIMULATION-RD-1 | `f774594c4af94e92050666e9b82e26cc1da8a6f7` | `prototype/worldsim/{events,economy,agents,society,region,store,worldgen,canonical}.py` |
| CHARACTER-PHYSICS-RD-1 | `03fc96a02edade606e3ccca1b7a0670df1194962` | `tools/cp_model.py`, `tools/run_experiments.py` |
| WATER-SYSTEM-COMPREHENSIVE-RD-1/2 | `40eb6a52...` / `021b0929...` | `src/cpp/WaterSphResearch.h`, `src/cpp/WaterDfsphCandidate.*`, `scripts/*_lab.py` |
| MatSep RD1 | `f6082f32...` | `src/cpp/MatterSeparation*.{h,cpp}`, `src/matter_rd/*.py` |
| Craft RD1 | `84bee5b0...` | `src/cpp/Craft*.h`, `scripts/craftexp/*.py`, `tests/test_experiments.py` |
| Spacetime RD1 | `70bbb4de...` | `src/cpp/SPACETIME_FIELDS_CORE.*`, `src/hlsl/FieldSampleTiledCS.hlsl`, `scripts/spacetime_core.py` |
| EM RD1 | `3e2d2f22...` | `src/cpp/Em*.h`, `src/hlsl/EmPoissonRedBlackCS.hlsl`, `scripts/em_core.py` |
| AM-NUMERICAL-CORE-NATIVE-1 | `72763a86...` | `Game/Source/Game/AM/AMNumericalCore.*`, `AMObserveAdapter.*`, `AMSphHydroCandidate.*`, `AMNumericalCoreTests.cpp` |
| WORLD-SIMULATION-NATIVE-1 | `acce7359...` | `Game/Source/Game/WorldSimNative/*` |
| CHARACTER-PHYSICS-NATIVE-1 | `5d6dea12...` | `Game/Source/Game/CharacterPhysics/*` |
| MATTER-INTERACTION-NATIVE-1 | `e781300f...` | `Game/Source/Game/Materials/Matter/*` |
| STRUCTURAL-MATTER-NATIVE-1 | `6f23e8ea...` | `Game/Source/Game/SMS/*` |

Task's own code (new, not copied): `src/cpp/CrossSystem*.{h,cpp}`,
`tests/harness/{core,systems,scenarios}.py`, `scripts/*.py`. All native
sources are `NATIVE_SOURCE_CANDIDATE_UNVERIFIED`; BUILD=NOT_RUN.
