# AM-NUMERICAL-CORE-NATIVE-1 — INTEGRATION_HANDOFF (for Codex / sixth agent)

Status: `PARTIAL / NATIVE_SOURCE_CANDIDATE_UNVERIFIED`. `BUILD=NOT_RUN`, `TEST_EXECUTION=NOT_RUN`,
`RUNTIME=NOT_RUN`, `PRODUCTION_ACCEPTANCE=false`, `INDEPENDENT_REVIEW_PENDING`.
Production SPH stepping remains **OFF**. No existing production file was edited.

## 1. Baseline / branch

- Base: `codex/central-integration-1` @ `7abb51be6d543091abc9835c6a63f0f2b225ccae`.
- Branch: `terralab/am-numerical-core-native-1`, worktree
  `C:/Users/Hasee/Desktop/projekt/Game-NumericalCoreNative`.
- Files added only under `Game/Source/Game/AM/` and `Game/docs/AM-NUMERICAL-CORE-NATIVE-1/`.
- Rollback: delete these two directories (or revert this branch's commits); no production file
  or data is affected. Commits are atomic per component: ownership, numerics, SPH candidate,
  observe adapter, tests, docs.

## 2. API / units / lifecycle

All new types live in namespaces `AmNumerical`, `AmSph`, `AmObserve`; no `using namespace`
escapes headers; no global singleton; no UObject; pure value/function APIs, deterministic, no
RNG, no mutable static state. Headers are UE-safe (standard library only, no RTTI/exceptions;
`std::vector`/`std::string` used locally).

- **Units**: SI doubles (m, kg, s, m/s, Pa, J, K). UE cm is NOT converted inside these kernels;
  the adapter boundary must apply `PhysicalUnits::CmToM` / `MToCm` once (existing
  `Game/Source/Game/Physics/PhysicalUnits.h`). Rune/ledger identity values are never touched.
- **Ownership**: `FCandidateCore` owns its `Particles`; no shared mutable state. `FAdaptiveScalar`
  has single `Owner` + `Epoch`; wrong owner/epoch/stale revision refused atomically.
- **Error semantics**: all fallible functions return typed `EStatus`/`ESphStatus`/
  `EObserveStatus` and leave state unchanged on refusal (policy conflicts, invariant failures,
  alias, non-finite input, domain, budget, schema/epoch/actuator). No silent clamp; explicit
  options only (`bNoTension`, `MaxNeighborsPerParticle<=0` unlimited, `bCflOverride` always refused).
- **Precision**: per-quantity policy; FP64 reference/ledger; FP32 selected path with declared
  relative error bound (central field 4e-3, guarded rsqrt 1 Newton); mixed FP32+FP64 residual
  with hysteresis. No global format switch.
- **AVX2**: `ApplyFieldAvx2F32` compiles only when the translation unit is compiled with
  AVX2+FMA (`__AVX2__`/`_M_AVX2` plus FMA/MSVC) **and** runtime CPUID+OSXSAVE+XGETBV check
  passes; otherwise `ResolveBackend` reports `bFellBack=true` and scalar path runs. Current
  `Game.Build.cs` does not enable `/arch:AVX2`, so AVX2 parity is NOT exercised until the sixth
  agent decides on a per-file compile option.
- **SPH candidate**: `FCandidateCore` is a local reference candidate only. `WaterSph::FCore`
  does not include it, does not call it, and is unchanged. To compare against production, run
  offline/automation only. Do not enable any runtime stepping or replace production kernels
  without owner approval and parity evidence.

## 3. Proposed exact patch points (NOT applied by this task)

1. **Build.cs AVX2 per-file option (proposal only)** — `Game/Source/Game/Game.Build.cs`:
   if owner approves explicit AVX2, compile only a dedicated small file that includes
   `AMNumericalCore.cpp` kernel with `/arch:AVX2` (MSVC) or `-mavx2 -mfma` (clang), keeping the
   rest of module flags unchanged; alternate simpler option: keep scalar-only and delete the
   guarded AVX2 block. Do not change global `bUseUnity`/compiler flags.
2. **Shared AM math for all branches** — use `AmNumerical` header API as the single proposed
   contract for field/reduction/pair/precision policy; ARS/SAR/Matter Interaction should consume
   only via handoff proposal; sixth agent merges without duplication.
3. **SAR/ARS v2/v2.1** — `AMObserveAdapter` implements v1 proposal contract only. `SAR_SCHEMA_MATCH=false`
   remains a blocker; do not mutate SAR schema/actuator until separately ratified.
4. **D2 production defect** — if owner wants the production `WaterSphCore.cpp` fixed, that is a
   separate gate with UE slot and parity evidence; this branch does not touch it.

## 4. Future UE test names (exact, no wildcard)

Build (only in a permitted slot, not now):
`powershell -ExecutionPolicy Bypass -File tools\ue\build_ue.ps1`
Tests:
- `Game.AM.Numerics.FieldOpsTailsUnaligned`
- `Game.AM.Numerics.ReductionsStable`
- `Game.AM.Numerics.DispatchAndGuardedRsqrt`
- `Game.AM.Numerics.GravityFieldAndPair`
- `Game.AM.Numerics.AdaptiveScalarPolicy`
- `Game.AM.Sph.KernelAndEos`
- `Game.AM.Sph.DensityForceOracleD2`
- `Game.AM.Sph.ViscosityAndBoundary`
- `Game.AM.Sph.NeighborCanonical`
- `Game.AM.Sph.CflAndDeterminism`
- `Game.AM.Sph.TransitionsConservative`
- `Game.AM.Sph.HydrostaticAndDamBreak`
- `Game.AM.Observe.ContractAndEstimates`

Note: these are new tests; if UE automation registration/compilation reveals API/header issues,
fix them under a new owner-approved slot, never weaken assertions to force green. Expected
count: 13; all currently `NOT_RUN`.

## 5. Dependencies / blockers

- Depends only on standard C++17 library and (for tests) UE `Misc/AutomationTest.h` + module
  include path `Game` already in `Game.Build.cs` (`PrivateIncludePaths.Add("Game")`).
- Blocker summary in `OPEN_BLOCKERS.json`: mixed-resolution D1 DEFER_BLOCKED, D2 production
  untouched, full 147/8/50 suite not ported, GPU/RHI absent, AVX2 not compiled/measured,
  legacy lump viscosity refused, benchmark timings NOT_MEASURED, SAR v2/v2.1 mismatch.
- No migration of existing save/state schema; `mc.state.v1` remains candidate; `FVolume`/ledgers
  untouched.

## 6. Acceptance boundary

This package is native source candidate only. Independent static review by Qwen is required
(`INDEPENDENT_REVIEW_PENDING`). No self-acceptance; owner acceptance is a separate act.
