# AM-ARITHMETIC-THROUGHPUT-RD-1 — FROZEN SPEC (revision 2, gravity gate included)

Status: `SPEC_FROZEN_PRE_IMPLEMENTATION`
Base: `master` @ `edf378e7f6949f5e3a51b5ea863ffaf34461367d`
Worktree: `C:/Users/Hasee/Desktop/projekt/Game-ArithmeticThroughput`
Branch: `terralab/am-arithmetic-throughput-rd-1`
Freeze rule: this revision is written and committed BEFORE any experiment code is run. Any
post-result criterion change is forbidden without a separate protocol preserving the old
results. No branch of this gate existed before this worktree (`terralab/am-arithmetic-throughput-rd-1`
is new); revision 2 adds the mandatory gravity gate (section 6A) before first experiment.
No production, Config, Content, foreign worktree, Codex work, or tree fragment ID is modified.
No UE/UBT/Editor/RHI/Monolith/GPU runs (no exclusive slot requested). No merge/push.
CPU-only offline harness; GPU is `NOT_RUN`, never predicted. Status `REVIEW_PENDING`.

## 0. Purpose and hypothesis

Owner hypothesis to TEST, not assume: a chain of five 5-digit integers can be processed faster
than a chain of five numbers with 16 decimal digits. Distinguish decimal digits, significant
digits, hardware type (FP64/FP32/FP16/INT16/32/64/fixed) and result accuracy. Priority is
compute throughput of physical kernels, not save size or RAM alone; physical laws unchanged;
a justified negligible numerical error is allowed. Target laptop: RTX 3060 Laptop 6 GB /
Intel i5-10200H, stable 30 FPS goal. The arithmetic RD does not duplicate precision-policy
RD (AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1); it measures throughput, algebraic forms and
gravity kernels end-to-end.

## 1. Isolation and pinned references (read-only)

- Baseline exact SHA: `edf378e7f6949f5e3a51b5ea863ffaf34461367d`.
- Frozen research results checked present and descendants of baseline (ancestry exit 0):
  - Unified matter core `b9582e2bd83840fd21ba852cd843882cf9cf3415` (content `5ae0b88e`,
    package `Game/docs/R&D/SPF-AM-UNIFIED-MATTER-CORE-1/`), read-only via `git show`.
  - SPH-ADAPTIVE-WORLD-WATER-RD-1 `1d30178d4d621edb0cf54ff137e4eed317d905ba`
    (package `Game/docs/SPH-ADAPTIVE-WORLD-WATER-RD-1/`, known FAIL B2/B4 preserved).
- AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1 `9fcdf7ca79c18d6fd2c2a53ea40949c949285d05` is a
  separate worktree/branch, read-only; not duplicated.
- Runtime gravity source pins (baseline): `Game/Source/Game/Runes/GravityWellActor.{h,cpp}`,
  `RuneFieldSI.h`, `RuneFieldChaos.{h,cpp}`, `RunePhysicsComponent.cpp`,
  `RunePhysicsWorldSubsystem.cpp`, `Physics/StellarPhysics.{h,cpp}`, `Physics/PhysicalUnits.h`,
  `Runes/FieldState.h`, `Runes/RuneEffects.h`, `Runes/RuneMatrix.cpp`.
- Other kernel pins (baseline): `Runes/WaterSphCore.{h,cpp}`, `Runes/WaterSphNeighbors.h`,
  `Runes/RuneEffectSolver.cpp`, `Runes/RuneMatrix.cpp`, `Runes/RuneEffects.h`,
  `Runes/FieldState.h`, `Materials/MaterialProfile.{h,cpp}`, `docs/data/materials.csv`
  (Water row logical record 3400: rho 1000, cp_s 2217, cp_l 4217, cp_g 2067, Tm 273,
  Tb 373, Lf 350016, Lv 2350080, kth 0.6; raw CSV SHA kept in evidence).
- Offline reference honest labelling: C++ kernels are transcribed offline copies of the
  pinned hot-loop formulas (`SOURCE-MAP.md` gives file:line). They are NOT the compiled UE
  runtime; UE profiling is NOT_RUN. SMS solver is not selected, strength NOT_MODELED:
  structural work is reference-only 1D elastic/uniaxial model, production fracture BLOCKED.

## 2. Representations (all CPU)

FP64_REF (IEEE binary64), FP32 (binary32), FP16 emulated/rounded per op via hardware F16C
convert (hardware acceleration not claimed for arithmetic), BF16 emulated, INT16/INT32/INT64
exact or fixed-point with declared scale (10, 100, 1000, 2^k), MIXED_FP32_FP64RES (FP32
stored + FP64 residual accumulator), LOCAL_FRAME (FP64/FP32 local offsets). Rules: no UB,
no silent wrap/saturation; overflow/out-of-range is counted and reported; fixed rescale uses
round-to-nearest-explicit rule (or truncation only when named); no hidden clamps.

## 3. Arithmetic microbenchmark matrix (A/B/C/D)

A. Chain of 5 multipliers: integers (5-digit inputs; exact wide 128-bit product because
   99999^5 exceeds INT64), range-normalized fixed chain with proven scale, fixed-point with
   rescale at scales 10/100/1000/2^k, FP64, FP32, FP16, BF16, mixed. Compare same mathematical
   task only; modular wrap never claimed exact.
B. Ops: add, mul, fma/mul-add, div, reciprocal, sqrt, rsqrt, dot, cross, polynomial, clamp,
   conversion, rescale. Dependent-chain latency vs independent throughput; scalar vs SIMD
   (SSE2/AVX2 intrinsics plus auto-vectorized); widening/shift cost; FP32 negative control
   with many/few fractional digits; subnormal/FTZ and fast-math as separate builds whose
   semantic change is declared.
C. Toolchain: clang++ 23.1.1 `-std=c++17 -O2` optimized release; identical base flags for
   all variants in a build; separate `base` (no fast-math, fp-contract=off), `vec`
   (`-O3 -march=native -ffp-contract=off`) and `fast` (`-O2 -march=native -ffast-math`)
   binaries. Runtime-seeded inputs, checksum outside timed region, no constant folding,
   assembly excerpts saved. Warmup, >=25 measured batches; p50/p95 ns/op, ops/s, spread;
   CPU model/frequency/thermal caveat recorded. L1 working set and large arrays separately;
   identical work; input generation/I/O outside timer.
D. GPU: `NOT_RUN` (no exclusive slot; no GPU timestamps, no FPS claim).
Mutation tests: overflow/silent wrap, dropped rescale, lost remainder, optimized-away
benchmark, wrong unit (cm/m), wrong FMA/rounding. Each must be detected by declared tests.

## 4. Real physical kernels (same inputs, dt, elements, quality criteria)

Offline transcription of pinned hot loops; alternatives compared individually and combined:
algebraic simplification (precomputed constants, no repeated ops, bounded lookup/interp,
reciprocal for division only within error budget, squared distance only where equivalent,
SIMD batching). No law changes for speed.
- Thermal: enthalpy, phase change, 50 freeze/thaw cycles, weak heat accumulation 0.037 K
  x 10^2/10^3/10^4 steps, contact/diffusion.
- Runes: Fehu/Isa/Raidho AB/BA, pair/triple grouping chain vs separate casts, weak repeats,
  residual accumulation, threshold (fire/fracture) classification.
- SPH: density/pressure Poly6+Tait, pair pressure/viscosity forces, contact/CFL substeps;
  known B2 resting bath and B4 dam break remain FAIL, precision must not promote them.
- Structural: reference 1D elastic bar/uniaxial damage only; SMS strength NOT_MODELED and
  production fracture BLOCKED; no SMS PASS claim.
- Coordinates/velocities: large scale 1-2 km, fast motion, thin boundary, small effects,
  extreme temperatures.

## 5. Accuracy budgets (declared BEFORE measurement; not canon)

Compared against independent oracles (Python bigint/Decimal/mpmath/analytic, FP64 reference
for non-analytic), not only baseline agreement. Model error vs numeric error separated.
- Integer chain exact: wide product equals Python bigint exactly; fixed error <= 0.5 LSB
  per rounded op, rescale recovery error declared; FP64 16 decimal digits not assumed for
  arbitrary magnitude; FP32 rel <= 2e-6 per chain, FP16 rel <= 5e-3 (else FAIL_ACCURACY).
- Gravity (section 6A): acceleration/force relative <= 1e-5; local position <= 1e-2 cm
  (1e-4 m); fall time <= 1e-4 s; orbit phase after 100 periods <= 1e-3 rad; pericenter
  relative <= 1e-4; tidal gradient relative <= 1e-4; contact event time <= 1 dt; energy
  drift rel <= 1e-5 for FP64/reference over declared step counts; momentum/angular abs
  <= 1e-9 units for reference-scale isolated two-body and rel drift <= 1e-5; COM <= 1e-6 m.
  Any NaN/inf/silent overflow on claimed-valid path FAILS that representation.
- Thermal: T abs <= 1e-3 K, phase fraction <= 1e-4, phase label/transition step exact,
  H drift <= 1e-2 J per kg trajectory/cycle, latent transfer <= 1e-3 J, mass <= 1e-6 kg.
- Runes: field deltas exact within tolerance (integer classification exact), cast-mapped T
  <= 1e-4 K, thresholds must not flip; resonance cost sum(M^1.2) rel <= 1e-6.
- SPH: known B2 video vmax 11.45 cm/s / pressure err 87.6%, B4 front err 75.5% stay FAIL;
  no precision variant promoted; mass conservation rel <= 1e-12.
- Structural: reference uniaxial displacement/stress rel <= 1e-6 vs analytic; block
  status BLOCKED preserved; damage timing drift <= declared 1e-3 relative.
- Speed decision: speedup = baseline_time / candidate_time on p50; PASS_SPEED if >=1.10
  and p50 difference exceeds spread (p95-p50 non-overlap or > spread threshold); else
  FAIL_SPEED (INT slower than FP32 recorded as FAIL_SPEED, no tuning). Accuracy fail =
  FAIL_ACCURACY. Memory-only win = MEMORY_ONLY. Amdahl only from measured hot-path share.

## 6. Gravity mandatory separate gate (6A)

Find and pin existing runtime implementations with units: uniform field (PhysicalUnits::
StandardGravity 9.81 m/s^2, GravityWellActor Mu/r^2 m/s^2 with floor 12 m/s^2 and min
distance 0.25 m^2, StellarPhysics amplification no new law); central field (GravityWell
Mu/r^2; RuneFieldSI softened radial Mu/D with C2 quintic window/cutoff; epsilon softening);
superposition (sum of 1/16/256 sources); mutual N-body direct G=6.67430e-11 m^3 kg^-1 s^-2;
stellar capture horizon (game Schwarzschild = 0.001 m * Mkg, physical r_s=2GM/c^2; no new
model claimed); tidal stress sigma=4*rho*Mu*R^2/dist^3 (min dist 0.5 m). Uniform, central,
superposition and mutual N-body are separate tasks and never treated as equivalent.
Measure separately: r^2, rsqrt, 1/r^3, vector acceleration, velocity/position integration,
source-contribution sum; FP64/FP32/FP16 (where valid)/INT32/INT64/fixed/mixed; precomputed
GM, SIMD, FMA, rsqrt+Newton, bounded lookup, local coordinates. 1/r^2 law is never replaced.
N-body: direct baseline mandatory; Barnes-Hut only if implemented with error control and
reported separately from arithmetic (algorithmic gain never mixed with arithmetic gain).
Oracles: constant-field free fall/ballistic; circular and elliptic orbit; two-body; field
superposition and cancellation; tidal gradient on extended body. Weak/strong fields,
large distances, small local offsets, close passes, changing direction/magnitude, long
orbits >=100 periods, 50/1000/10000 steps, three dt, convergence. Energy drift incl
potential, linear/angular momentum and COM for isolated mutual gravity; external/changing
field uses external work/impulse, no false closure. Separate errors: force, orbit phase,
pericenter, fall time, tidal gradient, contact events. No artificial gravity/speed/mass
limit; singularity/softening/collision and Newtonian limits documented; relativistic
regimes BLOCKED/OUT_OF_SCOPE. Interaction with water/structural/runes documented within
available offline models; no SMS fracture claim. CPU: latency/throughput and end-to-end for
1/16/256 sources and multiple body counts, same inputs/dt/algorithm/tolerances; include
conversion, scaling, accumulators and out-of-range fallback cost. Mutations: wrong sign,
missing distance power, lost small contribution, r^2 overflow, broken pair symmetry,
wrong unit, wrong rounding. Deliver GRAVITY-BENCHMARKS.csv, GRAVITY-ACCURACY.csv,
GRAVITY-HANDOFF.md with separate verdicts for arithmetic, stability, physical correctness,
performance; no winner predeclared.

## 7. Deliverables and status

`Game/docs/R&D/AM-ARITHMETIC-THROUGHPUT-RD-1/`: SPEC.md/json/sha256, REPORT.md,
SOURCE-MAP.md, ARITHMETIC-BENCHMARKS.csv, SOLVER-BENCHMARKS.csv, ACCURACY-MATRIX.csv,
PRECISION-RECOMMENDATIONS.md, GRAVITY-BENCHMARKS.csv, GRAVITY-ACCURACY.csv,
GRAVITY-HANDOFF.md, OPEN-BLOCKERS.json, CODEX-HANDOFF.md, REPRODUCE.md, tools/, tests/,
evidence/, manifest.json. Raw timings, hardware/ISA/compiler metadata, assembly excerpts,
build commands, raw/LF SHA-256 and git blob IDs. Real mutation tests shown to catch faults.
Verdicts separate CPU/GPU, micro/end-to-end, accuracy/performance. Final clean worktree,
exact base/spec/content/manifest SHA, REVIEW_PENDING. No production acceptance.

## 8. Change history

- v1: initial predeclaration (never committed/started).
- v2: revision 2 adds mandatory gravity gate section 6A, gravity CSVs/HANDOFF, gravity
  tolerances/mutations, before any experiment run. Previous scope preserved.
