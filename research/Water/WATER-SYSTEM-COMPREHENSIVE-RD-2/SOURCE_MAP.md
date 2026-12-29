# SOURCE_MAP — RD-2

## Проект (центральная база `7abb51be6d543091abc9835c6a63f0f2b225ccae`)
- `Game/Source/Game/Runes/WaterSphCore.h/.cpp` — `FCore`, `FVolume`, `FLedgerEntry`,
  `ComputeDensityPressure:252-280`, `StepForces:282-384`, `CflSubstepCount:211-233`,
  `ResolveCells:119-160`, `MergePair:386-434`, `SplitGrain:436-484`,
  `WakeFromVolume:487-549`, `StepSleep:615-696`, `Step:698-731`
  (blob `WaterSphCore.cpp` = `4cc34452fc04c3b68dda897446293a9b7d089dfa`, идентичен edf378e7).
- `Runes/WaterSphNeighbors.h` — `FNeighborGrid`.
- `Runes/WaterSphCoarsen.cpp` — `CoarsenOnce:45`, `EnforceCaps:54`, `CoarsenTo:63`.
- `Runes/WaterIceMotion.cpp` — `FreezeMovingPatch:20`, `ThawMovingPatch:48`, `StepIce:73`.
- `Runes/RuneShallowWaterSubsystem.{h,cpp}` — фасад, `WakeOnBody:194`, `DrainSphOnFreeze:272`,
  `UndrainSphOnThaw:328`, `Sph.StepSleep(0.f):323`.
- `Runes/RunePhysicsWorldSubsystem.cpp:388` — `WaterCore.StepIce(DeltaSeconds)` (единственный
  production-вызов SPH-ядра; `FCore::Step` — 0 вызовов).
- `Materials/MaterialProfile.h:174` — `MakeWaterProfile` → `Materials/TerraWaterCatalog.h`.
- `Materials/TerraWaterCatalog.h` — generated CSV revision `4d1e1bbb...`: density 1000,
  kth 0.6, cp_s 2217, cp_l 4217, cp_g 2067, t_melt 273, t_boil 373, Lf 350016, Lv 2350080.
- `docs/data/materials.csv:3400` — Water row (authority).
- `Central/TerraR3.h` — property parity check; `Central/WaterInputTests.cpp` — non-SPH
  material input test.
- `WMS/WmsCopper*` — только медный контур; water provider отсутствует.

## Read-only ветки
### `terralab/am-numerical-core-native-1` @ `72763a869ccb2e389324a36182cabd0811cfb9cf`
- `Game/Source/Game/AM/AMNumericalCore.{h,cpp}` — FP64/FP32, reductions, adaptive scalar.
- `Game/Source/Game/AM/AMSphHydroCandidate.{h,cpp}` — SI double SPH candidate:
  `FParams` (BPa 2000, Gamma 7, Rho0 1000, Kernel Poly6/CubicSpline, Viscosity
  None/Monaghan/LegacyLump; CflSafety 0.8, CflAcousticCoeff 0.4, CflAdvectiveCoeff 0.4,
  CflViscousCoeff 0.125, CflAccelCoeff 0.25, MaxSubsteps 4096; Boundary hard AABB
  restitution 0.2, WakeImpactSpeedMS 1.0; MaxNeighborsPerParticle 256);
  `EvaluateState` (MixedResolutionUnsupported), `EvaluateDensityFor`,
  `EvaluateForceFor` (consistent pair force + Monaghan), `Step` (local CFL + post-check),
  `EvaluateTransition` (split/merge invariants & refusals).
- `Game/Source/Game/AM/AMObserveAdapter.{h,cpp}` — observe-only ARS/SAR contracts.
- `Game/docs/AM-NUMERICAL-CORE-NATIVE-1/REPORT.md` — PARTIAL, NOT_RUN.

### `terralab/matter-interaction-native-1` @ `e781300f8fdd00273754effaecbd5ed22f3efcef`
- `Game/Source/Game/Materials/Matter/MatterThermalCore.{h,cpp}` — conservative thermal
  graph, `MatterNativeConduction1DCN`, `FMatterPhaseCV` / enthalpy phase cycle
  (cp_s 2217, cp_l 4217, cp_g 2067, Tm 273.15, Tb 373.15, Lf 350016, Lv 2350080).
- `MatterActiveCoarseCore.{h,cpp}` — active-chunk diffusion, `MatterNativeCoarsen`/`Refine`.
- `MatterGasCore.*`, `MatterReactionCore.*`, `MatterAdapters.*`, `MatterTypes.h`.
- `Game/docs/MATTER-INTERACTION-NATIVE-1/REPORT.md` — NATIVE_SOURCE_CANDIDATE_UNVERIFIED;
  water profile decision requires `bRatified=true` (`WATER_PROFILE_OPEN`).

## Открытые источники (локальные клоны в `%TEMP%/opencode/ws-ext/`, read-only)
- SPlisHSPlasH MIT `043c373094728d599f4b3999a043fe6520bae662`:
  `SPlisHSPlasH/Pressure/DFSPH/TimeStepDFSPH.cpp` (`step:117`, `pressureSolve:252`,
  `divergenceSolve:386`, `pressureSolveIteration:544`, `divergenceSolveIteration:621`,
  `computeDFSPHFactor:1107`, `computeDensityAdv:1192`, `computeDensityChange:1248`,
  `computePressureAccel:1300`, `compute_aij_pj`), defaults constructor lines 28–42
  (minIter 2, maxIter 100, maxError 0.01, maxIterV 100, maxErrorV 0.1),
  `SPlisHSPlasH/SPHKernels.h:17-95` (CubicKernel), `BoundaryModel_Akinci2012.cpp:53-77`
  (pseudo-volume), `Simulation.cpp:70-73` (CFL default, max dt 0.005),
  `FluidModel.cpp:242-253` (`m_V = diam³`).
- CompactNSearch MIT `4d07da2e...`, cuNSearch MIT `9575b429...`, splashsurf MIT
  `47b64cc8...`, DualSPHysics LGPL-2.1 `92c27e03...`, fluid-engine-dev MIT `94c300ff...`,
  CubbyFlow MIT `aac2e6ac...` — см. RD-1 SOURCE_MAP и `LICENSE_NOTICES.md`.

## RD-2 артефакты
- `scripts/rd2_lab.py` — SI-лаборатория: kernels, AM mirror, DFSPH port, boundary_box.
- `scripts/wcsph_cm_mirror.py` — копия RD-1 CPU-зеркала WaterSphCore (cm).
- `tests/run_rd2_experiments.py` — S1–S5, M1–M2, SURFACE_methods.
- `raw/rd2_results.json`, `raw/rd2_run_log.txt`, `raw/source_evidence.txt`.
- `src/cpp/WaterDfsphCandidate.{h,cpp}`, `src/hlsl/WaterDfsph.hlsl`.
