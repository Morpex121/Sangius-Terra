# AM-NUMERICAL-CORE-NATIVE-1 — FILE OWNERSHIP (created before first source edit)

## Baseline

- Task branch: `terralab/am-numerical-core-native-1`
- Worktree: `C:/Users/Hasee/Desktop/projekt/Game-NumericalCoreNative`
- Baseline SHA (central integration HEAD observed in `codex/central-integration-1`, descendant of
  `edf378e7`, verified `git merge-base --is-ancestor`): `7abb51be...`
  (`git rev-parse codex/central-integration-1`). No merge/push/stash/reset/checkout of foreign
  branches.

## Existing components inspected read-only (never edited)

- `Game/Source/Game/Runes/WaterSphCore.h/.cpp`, `WaterSphNeighbors.h`, `WaterSphCoarsen.cpp`
  — production SPH authority; stepping remains OFF, untouched.
- `Game/Source/Game/Physics/PhysicalUnits.h`, `StellarPhysics.*` — unit/constant authority.
- `Game/Source/Game/Runes/RuneMatrix.cpp`, `RuneEffects.h`, `FieldState.h` — rune/field authority.
- `Game/Source/Game/Game.Build.cs`, `Game.uproject`, `Config/**`, `Content/**` — NOT touched.
- RD packages read via `git show` at pinned SHAs only:
  - SPF-AM-UNIFIED-MATTER-CORE-1 `b9582e2b` (portable reference core, SPEC).
  - AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1 `7b79c63d` (CONTRACT-CANDIDATE, SPEC, cpp_prec).
  - AM-VECTORIZED-PHYSICS-KERNELS-RD-2 `e8ef8494` (vp_common.hpp, vp_simd.hpp, SPEC,
    PRECISION-DISPATCH-CANDIDATE, kernel_tests.cpp).
  - AM-SPH-PHYSICAL-CANDIDATE-1 `de40b0c4` / freeze `de40b0c4` (sph_candidate.h/.cpp,
    MATH-SPEC, FROZEN-SPEC, SAR/ARS contracts).
  - SPH-HYDRODYNAMIC-CORRECTION-RD-2 `53e45606` (aw2/sph2.py, REPORT).

## New files owned by this task (all local, default NOT wired into any production path)

| File | Purpose |
|---|---|
| `Game/Source/Game/AM/AMNumericalCore.h` | Shared AM numerical utilities: precision policy, field ops, guarded rsqrt, reductions, gradient, gravity field/pair math, CPU dispatch, adaptive residual scalar |
| `Game/Source/Game/AM/AMNumericalCore.cpp` | Scalar FP64 reference + selected FP32 + guarded AVX2 kernel (compiled only when compiler target enables AVX2; scalar fallback always) |
| `Game/Source/Game/AM/AMSphHydroCandidate.h` | Local SPH hydrodynamic candidate: kernels, EOS, density, symmetric pair pressure force, Monaghan viscosity, boundary, local CFL, canonical neighbor grid, conservative transitions, hydrostatic/dam-break reference |
| `Game/Source/Game/AM/AMSphHydroCandidate.cpp` | Implementation of the above (SI doubles, OFFLINE_REFERENCE_CANDIDATE) |
| `Game/Source/Game/AM/AMObserveAdapter.h` | Observe-only precision/accuracy/work estimate + ARS/SAR read-only contract DTOs and validation |
| `Game/Source/Game/AM/AMObserveAdapter.cpp` | Implementation; never mutates physical state, never grants actuator |
| `Game/Source/Game/AM/AMNumericalCoreTests.cpp` | UE automation tests under `WITH_DEV_AUTOMATION_TESTS` (static source only; NOT RUN) |
| `Game/docs/AM-NUMERICAL-CORE-NATIVE-1/**` | `FILE_OWNERSHIP.md`, `REPORT.md`, `SOURCE_MAP.md`, `PORT_MATRIX.json`, `INTEGRATION_HANDOFF.md`, `OPEN_BLOCKERS.json`, `manifest.json` |

## Explicitly NOT edited / NOT activated

- No existing `Game/Source/Game/**` file is modified; no `Build.cs`, `.uproject`, `Config`,
  `Content`, `Content` assets, no shader/permutation, no effect/material defaults.
- `WaterSph::FCore`, `URuneShallowWaterSubsystem`, `USimLoadGovernorSubsystem`, WMS/WGS/ARS/SAR
  runtime paths are not called and not changed. Production SPH stepping stays OFF.
- No new global singleton, no global precision typedef switch, no mutable global state.
- No build/compiler/UBT/UHT/Editor/Monolith/GPU/test execution in this task.
  `BUILD=NOT_RUN`, `TEST_EXECUTION=NOT_RUN`, `RUNTIME=NOT_RUN`.
- Shared header/Build.cs integration (if the owner later wants AVX2 under MSVC `/arch:AVX2`) is
  left as a proposed exact patch point for the sixth integration agent in
  `INTEGRATION_HANDOFF.md`; not applied here.
