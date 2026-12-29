# SOURCE_MAP — RD-3

## Preflight / ветки
- RD-3 worktree: `C:/Users/Hasee/Desktop/projekt/Game-WaterAdaptiveRD3`,
  branch `terralab/water-adaptive-interface-and-stability-rd-3`,
  base `021b09293a4fc14e98d69517fb16bba51f3cb20c` (RD-2) → ancestor
  `7abb51be6d543091abc9835c6a63f0f2b225ccae` (central) → ancestor
  `edf378e7…` (RD-1 base).
- RD-1 `40eb6a52593228ed957c2ec7ef0a656255a2a9ab` (untouched).
- RD-2 `021b09293a4fc14e98d69517fb16bba51f3cb20c` (untouched).
- Read-only: AM Numerical Core `72763a869ccb2e389324a36182cabd0811cfb9cf`;
  Matter Interaction `e781300f8fdd00273754effaecbd5ed22f3efcef`;
  Character Physics `5d6dea12112d840958645c4a3f20b6a023241b51`;
  Structural Matter `6f23e8ea053966f849fe56a5455922e5de360998`;
  World Simulation `acce73593d514351014e3eaf91b3cd29ee588485`.

## Наш проект (baseline 7abb51be)
- `Game/Source/Game/Runes/WaterSphCore.{h,cpp}`: `FCore`, `ComputeDensityPressure:252-280`,
  `StepForces:282-384`, `CflSubstepCount:211-233`, `ResolveCells:119-160`,
  `MergePair:386-434`, `SplitGrain:436-484`, `WakeFromVolume:487-549`,
  `StepSleep:615-696`, `Step:698-731`; blob `4cc34452fc04c3b68dda897446293a9b7d089dfa`
  совпадает с RD-1 base.
- `Runes/WaterSphNeighbors.h`, `WaterSphCoarsen.cpp`, `WaterIceMotion.cpp`,
  `RuneShallowWaterSubsystem.{h,cpp}` (facade: `Sph.StepSleep(0.f):323`).
- `Runes/RunePhysicsWorldSubsystem.cpp:388`: `WaterCore.StepIce(DeltaSeconds)`.
  `FCore::Step` в production — 0 вызовов.
- `Materials/MaterialProfile.h:174` → `Materials/TerraWaterCatalog.h` (CSV revision
  `4d1e1bbb…`: cp_s 2217, cp_l 4217, cp_g 2067, Lf 350016, Lv 2350080, t_melt 273.0,
  t_boil 373.0); `docs/data/materials.csv:3400`.
- `Central/TerraR3.h`, `Central/WaterInputTests.cpp`, `WMS/WmsCopper*`.

## Read-only ветки (что прочитано)
- AM Numerical Core (`72763a86`): `AMNumericalCore.*`, `AMSphHydroCandidate.*`
  (SI double, consistent pair force, Monaghan, local CFL, canonical pairs,
  MixedResolutionUnsupported), `AMObserveAdapter.*` (observe-only ARS/SAR).
- Matter Interaction (`e781300f`): `MatterThermalCore.*` (enthalpy phase CV:
  cp_s 2217, cp_l 4217, cp_g 2067, Tm 273.15, Tb 373.15, Lf 350016, Lv 2350080;
  `WATER_PROFILE_OPEN`, `bRatified`), `MatterActiveCoarseCore.*` (active chunks,
  coarsen/refine), `MatterGasCore/ReactionCore/Adapters`, report.
- Character Physics `5d6dea12`, Structural Matter `6f23e8ea`, World Simulation `acce7359`:
  HEAD проверены; исходники не заимствовались (ownership/read-only).

## Открытые источники (клоны в `%TEMP%/opencode/ws-ext/`)
- SPlisHSPlasH MIT `043c373094728d599f4b3999a043fe6520bae662`:
  `Pressure/DFSPH/TimeStepDFSPH.cpp` (constructor defaults lines 28–42; `step:117`;
  `pressureSolve:252`; `divergenceSolve:386`; `pressureSolveIteration:544`;
  `divergenceSolveIteration:621`; `computeDFSPHFactor:1107`; `computeDensityAdv:1192`;
  `computeDensityChange:1248`; `computePressureAccel:1300`; `compute_aij_pj:1372`),
  `SPHKernels.h:17-95` (CubicKernel), `BoundaryModel_Akinci2012.cpp:53-77`,
  `Simulation.cpp:70-73` (CFL default max dt 0.005), `:295` (supportRadius=4r),
  `FluidModel.cpp:242-253` (m_V=diam³).
- CompactNSearch MIT `4d07da2e…`, cuNSearch MIT `9575b429…` (CSR/sort pattern),
  splashsurf MIT `47b64cc8…` (surface), DualSPHysics LGPL-2.1 `92c27e03…` (algorithm
  only), fluid-engine-dev MIT `94c300ff…`, CubbyFlow MIT `aac2e6ac…`.
- Литература (проверялась как источник алгоритмов, не копировалась): Bender &
  Koschier DFSPH (2015/2017, SPlisHSPlasH реализация), Akinci et al. 2012 boundary
  coupling, Monaghan 1992 viscosity, Xu 2009 / Lind 2012 particle shifting (future).

## RD-3 артефакты
- `scripts/rd3_lab.py`: DFSPH variants (`DfsphR3Params`, `dfsph_step_r3`,
  `dfsph_adaptive_frame`), `TransferLedger`, `shallow_water_applicable`,
  neighbor algorithms (`neighbors_brute`, `neighbors_sorted_csr`, `neighbors_hash`,
  `VerletNeighborCache`), surface tiles (`surface_theta_field_tiled`).
- `scripts/rd2_lab.py` imported read-only from RD-2 package (present in base commit).
- `tests/run_rd3_experiments.py`: REPRO, C, D, E, F, G, H, J; canonical digest;
  `raw/rd3_results.json`, `raw/rd3_digest.txt`, `raw/environment.json`,
  `raw/rd2_repro_results.json`, `raw/rd2_repro_log.txt`.
- `src/cpp/WaterDfsphR3.h/.cpp`, `src/cpp/WaterTransferLedger.h`,
  `src/cpp/WaterDfsphR3Tests.cpp` (NATIVE_SOURCE_UNVERIFIED, BUILD_NOT_RUN).
- `src/hlsl/WaterDfsphR3.hlsl` (NATIVE_SOURCE_UNVERIFIED, GPU_NOT_MEASURED).
- Документы: SPEC.md/json, CHANGELOG.md, REPORT.md, BASELINE_REPRODUCTION.md,
  STABILITY_ABLATION.md, ENERGY_AUDIT.md, MIXED_RESOLUTION.md,
  ADAPTIVE_INTERFACE_CONTRACT.md, PERFORMANCE_REPORT.md, GPU_EXECUTION_PLAN.md,
  MEMORY_BUDGET.json, ACCELERATION_FIELDS.md, PORT_MATRIX.json, OPEN_BLOCKERS.json,
  ACCEPTANCE_MATRIX.json, INTEGRATION_HANDOFF.md, LICENSE_NOTICES.md, manifest.json.
