# AM-NUMERICAL-CORE-NATIVE-1 — SOURCE_MAP

Baseline (central integration): `codex/central-integration-1` @
`7abb51be6d543091abc9835c6a63f0f2b225ccae` (terralab worktree
`C:/Users/Hasee/Desktop/projekt/Game-NumericalCoreNative`, branch
`terralab/am-numerical-core-native-1`).

## RD sources read via git show / ls-tree (read-only, license: internal repo RD output)

| Source (SHA / blob path) | Fact used | Destination in native source |
|---|---|---|
| SPF-AM-UNIFIED-MATTER-CORE-1 `b9582e2b`, `Game/docs/R&D/SPF-AM-UNIFIED-MATTER-CORE-1/SPEC.md` | state model, SI doubles, no-silent-fallback, ledger identity rules, error/tolerance philosophy | `AMNumericalCore.h` (`EPrecision`, `EQuantity`, `FAdaptiveScalar` policy alignment), `AMObserveAdapter.h` |
| SPF-AM `b9582e2b`, `tools/matter_core.hpp` | portable C++17 reference, double ledger/energy separation | design constraints (no global typedef switch, ledger stays FP64) |
| AM-VECTORIZED-PHYSICS-KERNELS-RD-2 `e8ef8494`, `tools/vp_simd.hpp` | explicit AVX2 8-lane FP32 ops (add/mul/fma/div/sqrt/rsqrt+Newton/poly5/clamp), scalar tails, guarded rsqrt specials, Kahan/Neumaier/pairwise | `AMNumericalCore.cpp`: `ApplyFieldScalarF64/F32`, `ApplyFieldAvx2F32`, `ApplyFieldDispatchF32`, `SumNaive/Kahan/Neumaier/Pairwise`, `GuardedRsqrtF64/F32` |
| AM-VECTORIZED `e8ef8494`, `tools/kernel_tests.cpp` | tail sizes 0,1,7,8,9; unaligned+canary; rsqrt specials; cancellation 1.0+999999*1e-6; 3 determinism repeats | `AMNumericalCoreTests.cpp`: `Game.AM.Numerics.FieldOpsTailsUnaligned`, `.ReductionsStable`, `.DispatchAndGuardedRsqrt` |
| AM-VECTORIZED `e8ef8494`, `PRECISION-DISPATCH-CANDIDATE.md`, `SPEC.md` | per-field precision split; scalar FP64 fallback; rsqrt Newton range; local frame note; no fast-math assumptions; CPUID/OS XSAVE requirement | `AMNumericalCore.h` `FCpuFeatures`, `ResolveBackend`; `CentralFieldAccelF32Selected` error bound 4e-3; `AMObserveAdapter` `EvaluatePrecisionBudget` |
| AM-VECTORIZED `e8ef8494`, `tools/gravity_rd2.cpp`/`SOURCE-MAP.md` | central gravity a=-Mu*r/(r^2+soft^2)^(3/2); pair counted once with Newton third law; tidal 2*Mu*R/D^3; local frame | `AMNumericalCore.cpp`: `CentralFieldAccelF64/F32Selected`, `PairGravityF64`, `TidalDifferentialAccelF64` |
| AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1 `7b79c63d`, `CONTRACT-CANDIDATE.md`, `SPEC.md`, `tools/cpp_prec.cpp` | FP32 stored + FP64 residual; hysteresis 0.8/0.2/100/hold; owner/epoch/revision; prepare/commit/abort/replay/stale; single owner; ledger KEEP_FP64 | `AMNumericalCore.h/.cpp`: `FAdaptiveScalar`, `AdaptiveScalarInit/Add/PlanTransition/Commit`, `RecommendedPrecision`, `IsLedgerIdentityQuantity` |
| AM-SPH-PHYSICAL-CANDIDATE-1 / freeze `de40b0c4`, `candidate/sph_candidate.h/.cpp` | C1 density/force, C2 policy/conflicts/near-coincident, local CFL ratios, work budget, transitions invariants/energy report, state hash, diagnostics/power residual | `AMSphHydroCandidate.h/.cpp`: `FCandidateCore`, `EvaluateState`, `ComputeDensityPressure`, `ComputeAcceleration`, `Step`, `EvaluateTransition/ApplyTransition`, `ComputePowerResidual`, `StateHash` |
| AM-SPH `de40b0c4`, `MATH-SPEC.md`, `FROZEN-SPEC.json` | Poly6 constants 315/(64πH^9), -945/(32πH^9), Tait B=2000/gamma=7/rho0=1000, u(ρ), tolerances 1e-12, H_i=2r_i, wake 1 m/s, e=0.2 | `AMSphHydroCandidate.cpp` kernels/EOS/params/tolerances |
| AM-SPH `de40b0c4`, `contracts/SAR-AM-TELEMETRY-BUDGET-CONTRACT.md`, schema v1 | provider AM_WATER, authority, epoch, cfl_state read-only, caps/governor/counters, resource_vector MEMORY/MB, proposal refusal typification, duplicate idempotent, stale epoch, no actuator | `AMObserveAdapter.h/.cpp`: `FSarTelemetry`, `ValidateSarTelemetryContract`, `ValidateSarProposal`, `MakeNotMeasuredSample` |
| AM-SPH `de40b0c4`, `contracts/ARS-WATER-VISUAL-PORT-CONTRACT.md`, schema v1 | stable identity/state version, presentation-only/test partition, no runtime activation | `AMObserveAdapter.h/.cpp`: `FArsVisualPartition`, `PartitionArsVisualTestOnly` |
| SPH-PRESSURE-FORM-1 `24ac777e` (docs `Game/docs/SPH-PRESSURE-FORM-1.md`) | symmetric pair pressure form `(P_i/ρ_i²+P_j/ρ_j²)`, H=max, pair antisymmetry, D2 SI units acceptance context | `AMSphHydroCandidate.cpp` `ComputeAcceleration`, D2 test in `Game.AM.Sph.DensityForceOracleD2` |
| SPH-HYDRODYNAMIC-CORRECTION-RD-2 `53e45606`, `tools/aw2/sph2.py` | cubic B-spline W/grad (h=dx, support 2h), Tait B=45000/no-tension option, Monaghan Pi (vdotr<0), dissipation power, local CFL 0.4h/c, capacity/neighbor completeness concept, hydrostatic-consistent spacing, dam-break material front/L1 | `AMSphHydroCandidate.cpp`: `CubicW/CubicGrad`, `GasPressure/Pressure` (+`bNoTension`), `MonaghanPi`, `BuildCanonicalPairs`, `BuildHydrostaticColumn`, `BuildDamBreakBlock`, `MeasureMaterialFrontX/MeasureColumnL1`, viscosity dissipation in `Step` |
| Existing production Game authority (base `7abb51be`): `Game/Source/Game/Runes/WaterSphCore.h` (`WaterSph::FCore`, `FVolume`, `FLedgerEntry`, `WakeImpactSpeedCmS`, `Latency`), `Game/Source/Game/Physics/PhysicalUnits.h` (`StandardGravity=9.81`, `CmPerM=100`) | units/constants/authority only; NOT edited, NOT called; SI conversion at boundary; production WaterSph untouched | comments/reference values in `AMSphHydroCandidate.h` params; no code dependency on WaterSph headers |
| `Game/Source/Game/Runes/RuneEffects.h`/`RuneMatrix.cpp` | preserved rune order/constants (not modified, not reimplemented) | out of this task's code; no changes |

## License / provenance

All RD packages above are internal repository research output (no external GPL/AGPL/CC BY-SA
source copied; no external downloads in this task). Native code is written as a local
candidate under the repo's own module; algorithm constants are classic SPH formulations
(Poly6, Tait, cubic B-spline, Monaghan) transcribed from the committed RD material above.

## Native file map (exact paths)

- `Game/Source/Game/AM/AMNumericalCore.h` — precision policy, field API, dispatch, reductions,
  gradient, gravity/pair math, adaptive scalar declarations.
- `Game/Source/Game/AM/AMNumericalCore.cpp` — implementation (scalar FP64 reference, selected
  FP32, AVX2 kernel under compile+CPU/OS guard, scalar fallback).
- `Game/Source/Game/AM/AMSphHydroCandidate.h` — SPH candidate types/API (SI double).
- `Game/Source/Game/AM/AMSphHydroCandidate.cpp` — SPH candidate implementation.
- `Game/Source/Game/AM/AMObserveAdapter.h` — observe-only SAR/ARS/precision/work DTOs.
- `Game/Source/Game/AM/AMObserveAdapter.cpp` — validation and estimates.
- `Game/Source/Game/AM/AMNumericalCoreTests.cpp` — 13 UE automation tests (`NOT_RUN`).
- `Game/docs/AM-NUMERICAL-CORE-NATIVE-1/*` — this handoff package.
