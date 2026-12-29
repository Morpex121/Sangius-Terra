# GRAVITY-HANDOFF — AM-ARITHMETIC-THROUGHPUT-RD-1 (mandatory gravity gate)

Status: **OFFLINE CPU-ONLY, `REVIEW_PENDING`**. Not UE runtime, not production acceptance,
GPU `NOT_RUN`, no winner predeclared. Deliverables: `GRAVITY-BENCHMARKS.csv`,
`GRAVITY-ACCURACY.csv`, this file; raw evidence `evidence/gravity_{base,vec}_raw.json`,
`evidence/gravity-summary.json`, `evidence/mutations-summary.json`.

## 1. Existing implementations found and pinned (baseline `edf378e7`; see `SOURCE-MAP.md`)

- **Uniform field:** `PhysicalUnits.h:31` `StandardGravity=9.81 m/s^2`; `FieldState.h:151-155`
  default `FVector(0,0,-9.81)`; `GravityWellActor.cpp:308-311` gameplay pull
  `max(Mu/max(r^2,0.25),12)` m/s^2 with direction to centre; `RunePhysicsComponent.cpp:766-801`
  stellar amplification applied as uniform `-9.81*GravityMultiplier`; `RuneFieldSI.h` uniform
  profile `bUniform` (`RunePhysicsComponent.cpp:416-420`). Units SI m/s^2 (UE cm only at
  boundary).
- **Central / softened radial:** `GravityWellActor.cpp` Mu/r^2 gameplay law (above);
  `RuneFieldSI.h:56-75` softened radial `Mu/D`, `D=hypot(R,EpsilonM)`, C2 quintic window
  between `WindowStartM` and `CutoffM`, acceleration `radial*(Offset/R)` m/s^2; `RuneFieldChaos`
  admits bodies within `CutoffM`, budget <=32.
- **Superposition / mutual N-body:** source sum of 1/r³ vector accelerations with
  `G=6.67430e-11 m^3 kg^-1 s^-2` (`PhysicalUnits.h:32`); no production N-body runtime found —
  direct N-body is an offline reference task only, explicitly not claimed as runtime.
- **Tidal:** `GravityWellActor.cpp:313-342` `sigma=4*rho*Mu*R_body^2/dist^3` Pa, clamp
  `dist>=RuneWellTidalMinDistM=0.5 m`, load `MPa*20` (`FractureGC.h:173`); test pin
  `FieldMatrixTests.cpp:605-634`, `UniversalFractureTests.cpp:369-375`.
- **Stellar horizon/capture:** `StellarPhysics.h:58` game `Schwarzschild=0.001 m/kg`,
  `RunePhysicsWorldSubsystem.cpp:239-322` grid claim/capture, `RunePhysicsComponent.cpp:708-709`
  physical `r_s=2GM/c^2`; both formulas reported separately. Relativistic regimes
  **OUT_OF_SCOPE_BLOCKED**. `RuneWellPullMinAccelMs2=12`, `RuneWellPullMinRadiusCm=4000`,
  `RuneWellTidalMinDistM=0.5` are existing gameplay floors/guards, documented not rewritten.

## 2. Oracles and accuracy method

Representations on CPU: `FP64`, `FP32`, `FP16_emulated` (F16C conversion + round after every op),
`FIXED_Q32_MIXED` (checked int64 Q32.32 mul/add, long-double sqrt/reciprocal — mixed
transcendental declared), `MIXED_FP32FORCE_FP64STATE`, `LOCAL_FRAME_FP32` (FP32 local offset +
separate FP64 origin). Independent oracles: Python `int`/`Decimal`/`mpmath` (`tools/oracle.py`)
— analytic constant-field free fall/ballistic and fall event time, circular orbit phase/radius,
Kepler 100-period pericenter, two-body invariants, direct mpmath 16/256-source superposition and
cancellation, well-pull/tidal/RuneFieldSI formulas, game vs physical horizon. `GRAVITY-ACCURACY.csv`
adds `error_class`: `arithmetic_precision` (candidate vs FP64 same integrator / law / overflow),
`model_integration` (FP64 reference itself exceeds strict budget — model error separated and
shown to converge), `stability_model_issue`, `reference_or_law`.

Key evidence (all in CSV):
- **FP64:** 0 arithmetic-precision failures, 0 nonfinite/overflow; all law oracles pass.
- **Model error convergence (FP64):** circular phase error 0.05167 -> 0.003230 rad for dt/4
  (ratio 16.0, order ~2); Kepler energy drift 3.037e-2 -> 3.146e-4 for dt/10 (ratio 96.5);
  circular energy drift 4.21e-8 -> 1.51e-14 at 160k steps.
- **Free fall 10000 steps:** FP64 position error ~1e-11 m PASS; FP32 x/y/z error ~0.05 m
  FAIL 1e-4 m budget; fixed Q32 passes (1.9e-6 m); mixed fails pz by 5.8e-3 m due FP32 constant
  `9.81`; FP16 fails/nonfinite. Fall-time event: FP64 exact 4.515233993 s; FP32 4.51523359
  (4e-7 s); fixed 4.51523401; FP16 fail.
- **Orbits 100 periods:** FP64 passes reference budgets; FP32 fails phase/position/precision
  vs FP64 on circular/Kepler (e.g., 100-period 20k position drift vs FP64); FP16/fixed/mixed
  fail precision; Kepler pericenter oracle error 52.2 m coarse 20k vs 7.38 m high-res 200k
  (documented model error, not hidden).
- **Two-body:** FP64/F32/MIXED energy drift rel 0/ -3.72e-6/0, P and angular deltas 0 at
  printed precision, COM 0; fixed fails (r diff 0.06 m, energy drift 6e-4, momentum nonzero).
- **N-body 8-body cluster 1000 steps:** energy drift and momentum/COM budgets reported;
  FP64 reference passes energy; absolute momentum/COM budgets for the random cluster are
  flagged `stability_model_issue` where pair-summation rounding dominates (not suppressed).
- **Superposition 16/256 sources & cancellation:** FP64 passes all; FP64 cancellation residual
  `0.266972...` matches mpmath; FP32/MIXED fail cancellation relative error >1e-5 (epsilon
  0.001 at d=100); fixed passes cancellation but fails horizon/two-body; FP16 overflows/fails.
- **Well pull / tidal / RuneFieldSI / horizon:** FP64 passes all relative budgets (1e-5/1e-4):
  `a(1)=800`, `a(3)=88.8889`, `a(10)=a(100)=12`; tidal sigma 80000 Pa at d=3 and 17.28e6 Pa
  at d=0.5; RuneFieldSI r=10/r=40 potential/accel; game horizon 1.0 m; physical r_s
  1.4849e-24 m. Fixed quantizes physical r_s to 0 -> fail; FP16 fails horizon/runefield;
  `LOCAL_FRAME_FP32` fixes large-coordinate world loss: FP32 world x=2e6 m loses +50 m
  displacement (error >1 m), local frame error 4.8e-4 m (still >1e-4 strict budget — honest).
- **rsqrt bit-hack + 2 Newton:** max relative error `4.61e-6` over [1e-3, 1e6] (worst x~2643),
  PASS the 1e-5 probe; use only with error guard/fallback.

## 3. Benchmarks (raw `GRAVITY-BENCHMARKS.csv`, 30 samples, base forced-scalar unless noted)

| Kernel | FP64 p50 | FP32 p50 | AVX2 FP32 8-lane p50 | Notes |
|---|---:|---:|---:|---|
| central bodies step, N=64 | 582,750 ns (22.76 ns/body) | 953,950 ns (37.26) | 23,900 ns (0.934) | scalar FP32 0.61x FP64 -> FAIL_SPEED |
| central bodies step, N=512 | 1,310,500 (25.60) | 1,632,450 (31.88) | 50,900 (0.994) | scalar FP32 0.80x -> FAIL_SPEED |
| central bodies step, N=2048 | 1,640,350 (26.70) | 1,842,900 (30.00) | 44,750 (0.728) | scalar FP32 0.89x -> FAIL_SPEED |
| source sum 1 src, 2048 bodies | 621,850 (18.98) | 665,450 (20.31) | — | FP32 0.93x parity |
| source sum 16 src, 64 bodies | 256,750 (250.7) | 216,200 (211.1) | — | FP32 1.19x in this row; 16x2048 0.71x |
| source sum 256 src, 2048 bodies | 4,961,900 (2422.8) | 7,192,100 (3511.8) | — | FP32 0.69x FAIL_SPEED |
| direct N-body pairs N=64 | 368,850 (9.15/pair) | 424,700 (10.53) | — | FP32 0.87x FAIL_SPEED |
| direct N-body pairs N=512 | 1,195,850 (9.14/pair) | 1,376,950 (10.53) | — | FP32 0.87x FAIL_SPEED |

Full table includes all 5 reps × N/source combinations, latency micro-rows, FIXED/FP16/MIXED.
Performance verdicts vs FP64 scalar (`performance_vs_FP64`): FP32 scalar FAIL_SPEED on
central/source/N-body (0.61-0.93x), FP16 0.14-0.71x, FIXED 0.18-0.55x, MIXED parity
0.94-1.11 (one FAIL_SPEED); no integer/float-width speed win. Vectorization is the measured
win: explicit 8-lane AVX2 FMA + rsqrt+Newton is 32-41x faster than forced-scalar FP32
(24-41x vs FP64 scalar) on central-body steps; vec-build auto-vectorization vs forced-scalar
base gives 1.77-2.67x. These are offline loops: no UE actor/component/Chaos/allocator overhead;
no FPS/Amdahl claim; production compiler auto-vectorization may already capture part of it.
GPU: **NOT_RUN** (no exclusive slot/dispatch/timestamps; no FPS prediction).
Mutual arithmetic vs algorithmic: Barnes-Hut **NOT_IMPLEMENTED**, no algorithmic speedup mixed
with arithmetic results.

## 4. Mutations (real paths, `tests/test_package.py` + `evidence/mutations-summary.json`)

11/11 detected, clean paths pass: `overflow_silent_wrap` (wrapped != Python bigint),
`dropped_rescale`, `lost_remainder` (FP32 naive 1.9537 vs residual 2.0), `optimized_away_benchmark`
(guarded 40.5 ms/checksum nonzero vs DCE 0 ns/checksum 0), `wrong_unit_cm_m` (4.905 vs 490.5 m),
`wrong_fma_rounding` (trunc vs round + fma diff 5.96e-8), `gravity_wrong_sign`,
`gravity_missing_distance_power`, `gravity_lost_small_contribution` (FP32 residual lost 1000 of
1e12), `gravity_r2_overflow` (Q12 r^2 > int32), `gravity_broken_pair_symmetry` (sum 6.67e21 vs 0).
No silent saturation/NaN on FP64 valid paths; fixed overflow counts emitted.

## 5. Four separate verdicts

| Representation | Arithmetic | Stability | Physical correctness | Performance |
|---|---|---|---|---|
| FP64 | PASS_SCOPED | PASS_SCOPED (model error documented/converges) | PASS_SCOPED | baseline |
| FP32 | FAIL_ACCURACY (33 arithmetic fails) | FAIL_ACCURACY | FAIL_ACCURACY (cancellation) | FAIL_SPEED scalar (0.61-0.93x); vectorization gain: explicit AVX2 32-41x vs forced-scalar FP32, vec build 1.77-2.67x vs base |
| FP16_emulated | FAIL_ACCURACY (76, 26 nonfinite/overflow) | FAIL_ACCURACY | FAIL_ACCURACY (13 law) | FAIL_SPEED (0.14-0.71x) |
| FIXED_Q32_MIXED | FAIL_ACCURACY (20 + overflow; dynamic range) | FAIL_ACCURACY | FAIL_ACCURACY (horizon/separation) | FAIL_SPEED (0.18-0.55x) |
| MIXED_FP32FORCE_FP64STATE | FAIL_ACCURACY (10; cancellation/long precision) | FAIL_ACCURACY | FAIL_ACCURACY (cancellation) | PARITY/FAIL_SPEED (~0.94-1.11x) |
| LOCAL_FRAME_FP32 | FAIL_ACCURACY (3 strict 1e-4 m accumulation) | PASS_SCOPED | PASS (no law fail) | fixes world coord loss (>1 m -> 4.8e-4 m) |
| FP32_NEWTON2 rsqrt probe | PASS_SCOPED (4.61e-6 <=1e-5) | n/a | n/a | candidate only with guard/fallback |

Recommendation: keep **FP64** for gravity state/accumulators/ledgers and the 1/r² law;
no fixed/FP16/INT acceleration of gravity is justified by this gate. Local-frame origin and
SIMD batching are the only measured-useful directions (see `PRECISION-RECOMMENDATIONS.md`
section 4); conditions/fallback/rollback documented there. GPU/UE/relativistic/Barnes-Hut
statuses stay `NOT_RUN`/`OUT_OF_SCOPE_BLOCKED`/`NOT_IMPLEMENTED_SEPARATE_FROM_ARITHMETIC`.
`REVIEW_PENDING`; independent review of exact final SHA is required.
