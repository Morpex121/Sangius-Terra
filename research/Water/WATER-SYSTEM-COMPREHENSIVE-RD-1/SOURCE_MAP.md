# SOURCE_MAP

Все SHA получены `git rev-parse HEAD` клонированных репозиториев 2026-12-24
(`C:/Users/Hasee/AppData/Local/Temp/opencode/ws-ext/`, вне репозитория проекта).

## Наш проект
- Baseline: `Game` @ `edf378e7f6949f5e3a51b5ea863ffaf34461367d` (`master`),
  worktree `C:/Users/Hasee/Desktop/projekt/Game-WaterSystemRD1`,
  branch `terralab/water-system-comprehensive-rd-1`.
- Исходники воды: `Game/Source/Game/Runes/WaterSphCore.{h,cpp}`, `WaterSphNeighbors.h`,
  `WaterSphCoarsen.cpp`, `WaterIceMotion.cpp`, `RuneShallowWaterSubsystem.{h,cpp}`;
  `Materials/MaterialProfile.h`; `Terrain/StTerrainLake*`, `StTerrainWaterBridge.*`;
  `World/SimLoadGovernor.*`; `Game/docs/data/materials.csv:3400` (Water), `:1659` (Ice).

## Открытые репозитории

### SPlisHSPlasH — MIT — `043c373094728d599f4b3999a043fe6520bae662`
- `SPlisHSPlasH/SPlisHSPlasH/Pressure/DFSPH/TimeStepDFSPH.cpp`: `step():117`,
  `pressureSolve` (divergence/constant-density итерации), параметры `iterationsV`/`maxErrorV` (:97–107)
- `.../Pressure/PBF/TimeStepPBF.cpp`: `step():92`, `pressureSolve():198`, `pressureSolveIteration():227`
- `.../Pressure/PCISPH/TimeStepPCISPH.cpp`: `step():81`, `pressureSolve():142`, `pressureSolveIteration():189`
- `.../Pressure/IISPH/TimeStepIISPH.cpp`: `step():92`, `pressureSolve():312`, `predictAdvection():148`
- `.../Pressure/WCSPH/TimeStepWCSPH.cpp`: `step():68`, `computePressureAccels():150`
- `.../Pressure/PF/TimeStepPF.cpp`: `step():124`, `solvePDConstraints():199`, `updatePositionsAndVelocity():269`
- `.../BoundaryModel_Akinci2012.cpp`: `performNeighborhoodSearchSort():112`, `deferredInit():148`;
  также `BoundaryModel_Bender2019.*`, `BoundaryModel_Koschier2017.*`
- `.../NeighborhoodSearch.h:10–12`: `#if defined(USE_CompactNSearch)` → `CompactNSearch::NeighborhoodSearch`
- `.../Simulation.cpp`, `.../TimeStep.cpp` — оркестрация шага

### DualSPHysics — LGPL-2.1 — `92c27e03c0fdcd082c306915934cf25194886f67`
- `src/source/JCellDivGpu_ker.cu`, `JCellDivGpuSingle_ker.cu` — cell division GPU
- `src/source/JSphGpuSimple_ker.cu` — GPU SPH
- `src_mphase/...` — multi-phase; `examples/`, `doc/`

### fluid-engine-dev — MIT — `94c300ff5ad8a2f588e5e27e8e9746a424b29863`
- `include/jet/pci_sph_solver3.h:23` (`PciSphSolver3`), `include/jet/sph_solver3.h`
- `include/jet/flip_solver3.h:25` (`FlipSolver3 : PicSolver3`), `apic_solver3.h`
- `include/jet/anisotropic_points_to_implicit3.h` — surface (anisotropic kernel)

### CubbyFlow — MIT — `aac2e6ac21e6affaa46856eb434c95e6bca4a04a`
- `Sources/Core/CUDA/CUDAPCISPHSolver2.cu`, `Sources/API/Python/Solver/Particle/PCISPH/PCISPHSolver.cpp`,
  `Sources/API/Python/Particle/SPH/SPHSystemData.cpp`

### CompactNSearch — MIT — `4d07da2ed7c3f7fe084c9b7f22273d045d7ead51`
- `include/CompactNSearch.h:23` (`class NeighborhoodSearch`), `:34` конструктор радиуса поиска;
  `src/CompactNSearch.cpp`, `include/PointSet.h`, `include/DataStructures.h`

### cuNSearch — MIT — `9575b429e4f51ff2b706f09ef062681247799089`
- GPU-порт NeighborhoodSearch (counting sort/CSR); исходники в корне репозитория

### splashsurf — MIT — `47b64cc841ed4793b64c22e00051c07b53d78c63`
- `splashsurf_lib/src/sph_interpolation.rs:76` (`new`), `:109` (`interpolate_normals_inplace`),
  kernel `CubicSplineKernel` (:117)
- `splashsurf_lib/src/marching_cubes.rs:100` (`triangulate_density_map`)
- `splashsurf_lib/src/density_map.rs`, `reconstruction.rs`, `uniform_grid.rs`, `generic_tree.rs`
- `splashsurf_lib/src/dense_subdomains.rs:69–73` (sparse subdomain thresholds),
  `:508 decomposition_dense`, `:694 decomposition_sparse`

## Не проверенные (UNKNOWN / вне сессии)
- NVIDIA PhysX/Flex — закрытые внутренности; Niagara Fluids — плагин UE; Mantaflow,
  OpenVDB/NanoVDB — в этой сессии не клонировались.
- `UShallowWaterSubsystem` — движковый плагин (вне `Game/Source`).
