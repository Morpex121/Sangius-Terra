# REPORT — AM-VECTORIZED-PHYSICS-KERNELS-RD-2

**Status: OFFLINE CPU-ONLY RESEARCH COMPLETE; `REVIEW_PENDING`.** Not production acceptance,
not contract ratification, not UE/RHI/GPU-verified. No merge/push; production/Config/Content
and foreign worktrees untouched. Baseline RD1 handoff `c00b302de2224acecd61588c2a16800b48f67149`;
SPEC freeze `cbb031f9572399eb7964bdb7e00893e073dd047c` (only SPEC files; no post-freeze
criteria changes). Hardware: i5-10200H 4c/8t 2.4 GHz, 32 GB, RTX3060 Laptop 6 GB (GPU NOT_RUN),
clang++ 23.1.1. Content/manifest/handoff SHAs in `HANDOFF-COMMIT.txt` / `manifest.json`.

## 1. Gate A — reproduction and honest baseline (`BASELINE-AUDIT.md`, `vec-summary.json`)
- RD1 real objects/manifest verified: 47 files re-hashed from committed blobs at `c00b302d`,
  0 mismatches; ancestry/pins checked; production diff empty.
- Corrected chain (runtime-varying normalized multipliers, seeded row order, 30 samples/5 warmup,
  p50/p95/p99, checksum guard): FP64 **5.03 ns/chain**, FP32 **5.03 ns** (scalar parity), fixed
  Q1000 **36.99 ns** (RD1 13 ns explained: RD1 divided by compile-time constant and operands
  decayed to zero; power-of-two Q1024 shift path **6.29 ns**), FP16 emulated **21.20 ns**;
  1 vs 16 decimal digits ratio **1.0015** (no speed effect). BF16 normalized error 0.39-1.57%
  across seeds -> strict 5e-3 PASS/FAIL varies by seed and is reported honestly; no candidate budget asserted.
  fast-math also broke Kahan compensation (error 4.5e-12 vs <1e-12 in base/O3) -> further reason fast-math is separate/non-admissible.
- RD1 anomalies resolved: **INT128** 1.47 ns was loop-invariant integer algebra; with varying
  runtime multipliers it is **5.29 ns/chain** (no unexplained 4x win). UINT64 modular 1.51 ns is
  valid modular reassociation (separate modular-not-exact task). **fast-math** 965x not
  reproduced: max chain speedup **6.67x**, still a semantic/optimization change and never an
  accuracy reference.
- Explicit SIMD is the real gain: chain arrays AVX2 vs scalar **7.2x FP64 / 14.3x FP32**;
  AVX2 ops rsqrt+2 Newton **5.45x**, poly5 4.09x, mul/fma/div ~2.6x; gravity central
  **7.2-19.7x**, N-body pairs **3.6-4.3x**, e2e gravity **10.5-12.8x** vs scalar. O3 autovec
  alone vs forced scalar is mostly PARITY (26 parity/2 pass/3 fail gravity rows; e2e holdout
  0.99-1.05x) -> no autovec speed claim.
- **Negative result:** forced-scalar 4096-body central update is faster in **AoS (8.90 ns/body)
  than SoA (12.87) or AoSoA8 (9.03)** — cache-line stream locality; SoA/vectorization only wins
  in explicit SIMD kernels. Kahan/Neumaier/pairwise accurate (<1e-12 error on 1e6 cancellation
  set); rsqrt Newton 0/1/2 max rel 3.43e-2/1.75e-3/4.61e-6; unguarded bit-hack fails 4-5/6
  specials (0/negative/inf/NaN) -> guard wrapper required and tested.

## 2. Gate B — budgets (`ERROR-BUDGET-CANDIDATE.md`)
Strict RD1 budgets kept unchanged and reported separately; candidate game budgets proposed
(NOT ratified, NOT canon) for temperature/phase/enthalpy/rune/gravity/structural and evaluated
independently (`ACCURACY-MATRIX.csv` has `status_strict` and `status_candidate`). No strict FAIL
promoted by candidate. Scale-dependent failures documented (e.g., local-frame x 0.477 mm vs 3D
norm 2.73 mm; Q32 LSB relative 4.66e-6; BF16).

## 3. Gate C — compute kernels / tails / guards (`kernel_tests.json`, `sanitizer.json`)
- Explicit AVX2 8-lane float / 4-lane double + scalar reference + runtime tails (N=0,1,W-1,W,W+1),
  unaligned buffers with canaries; FP32 and FP64 ops; guarded rsqrt wrapper; deterministic
  reductions; 396 checks **0 failures**, 3 deterministic repeats.
- ASan build and run **PASS** (runtime DLL via LLVM path); vectorization reports and Intel asm
  excerpts saved; hardware/flags metadata saved. No bitwise parity required across ISA.

## 4. Gate D — physical loads (`loads-summary.json`, `ACCURACY-MATRIX.csv`)
- **Thermal:** FP64 and MIXED FP32+FP64RES pass strict; FP32 reproduces RD1 **-0.1269 K** weak
  heat at 1e4 (+5.15 K at 1e5, alternating -6.1e-6 K); energy/enthalpy accumulation is worse:
  FP32 h drift **-289.8 J/kg** at 1e4 and **-2899.55 J/kg** at 1e5 (per-step float rounding of
  156.029 J is the main loss); contact exact finite-time ODE FP64 error 7.7e-5 K; FIXED_INT64
  µJ T/enthalpy exact but contact energy balance -0.0169 J (strict FAIL/PASS candidate); FP16
  fails/overflows; 3 grids x 3 dt diffusion and 50 cycles recorded.
- **Runes:** FP64 exact Fehu/Isa/Raidho chains, AB/BA, grouping (chain [F,F] 543.15 K vs
  separate 493.15 K), shock 80, cast maps for water h=0.5/stone/humidity/resistance/magic and
  373 K threshold; FP32 weak repeat error **1.56e-3 K** at 1e4 (strict FAIL, candidate PASS)
  and **0.025 K** at 1e5 (candidate FAIL); ring semantics unchanged; only three runes verified.
- **SPH:** pair mass-accel residual **0** (FP64 and mixed FP32 radii 2/4 cm), direct vs grid
  maxdiff 3.78e-12; pinned awlib B2/B4 known-red **preserved FAIL** under all variants;
  C++ offline B2-like also FAIL (1637/902 cm/s; differs from pinned awlib 11.45 due boundary/
  grid transcription — both FAIL, not acceptance); FP16 H9 overflow; Tait scaling matches oracle.
- **Structural:** reference bar FP64 exact energy 0.025 J, residual 1.8e-12 N; FP32 N16 rel
  2.5e-8 pass, N256 rel 3.8e-5 fails strict/passes candidate; **Q32 N16 rel 1.6987e-6 is 0.73
  LSB** (LSB rel 4.6566e-6, half 2.3283e-6) explaining RD1 fixed error; Q32 N256 stiffness
  k=5.12e9 exceeds ±2.1e9 range -> explicit `overflow=1` refusal (not silent wrap); torque
  1000 N m exact; damage crossing step 100 all reps; **SMS BLOCKED**, strength NOT_MODELED.
  Mixed-material AoS/SoA packing rows measured (AoS faster on scalar).

## 5. Gate E — gravity (`GRAVITY-BENCHMARKS.csv`, `gravity-summary.json`)
- **RD1 verdicts reproduced:** FP64 strict arithmetic **PASS_SCOPED** (0 failures); FP32 (27),
  FP16 (51), FIXED_Q32 (24), MIXED (15) **FAIL_ACCURACY**; candidate budgets also fail for all
  four. Error classes separate integrator/model (`model_integration`) from force/precision
  (`arithmetic_precision`); energy model error converges ~4x per dt halving (circular 4.21e-8 ->
  1.63e-10 -> 6.50e-13; e=0.714 0.1268 -> 0.0304 -> 0.00757); high-eccentricity position can
  wrap phase (documented, energy used for convergence).
- **Local frame/rebasing:** world FP32 x error **50 m** vs FP64 4.66e-8 m; local-frame x error
  **0.477 mm** matches RD1 0.48 mm within 5%; 3D norm 2.73 mm (z accumulation 2.69 mm) still
  fails strict 0.1 mm and candidate 2 mm; rebase roundtrip 2.80e-5 m, **false impulse 0**;
  moving-origin rebase 10.4 mm over 1000 steps.
- **rsqrt:** RD1 grid max rel **4.61467e-6** reproduces RD1 4.61e-6 within 2%; extreme range
  4.54e-6; specials fail unguarded (5/4/4) -> guard required.
- **AVX2/performance:** explicit AVX2 central 7.2-19.7x, N-body pairs 3.6-4.3x; O3 autovec vs
  base mostly parity (26 parity/2 pass/3 fail). Interactions/s and p99 in CSV; pairs counted once.
- **Proposed Barnes-Hut** (separate from arithmetic, not solver selection): N=256 389 nodes,
  45,614 visits vs 32,640 direct pairs, mean rel err 0.335% max 3.23%; N=512 781 nodes, 122,697
  visits vs 130,816 pairs, mean 0.418% max 16.75%; build+traverse not faster at these N.
- **Coupling/scope:** cosmic-well heat falloff + pull offline probe finite/matches oracle;
  gravity+SPH water coupling BLOCKED; synthetic tidal != SMS fracture; strong fields
  Newtonian-scoped; GR OUT_OF_SCOPE_BLOCKED (no relativistic result claimed).

## 6. Gate F — full-path measurements (`END-TO-END-BENCHMARKS.csv`, `e2e-summary.json`)
- 3 load sizes (small/cache/large) for thermal 256/4096/65536, gravity 64/512/4096, N-body
  64/256/512, SPH 64/216/512, structural 1024/8192/65536; mixed radii, uniform/dense N-body,
  holdout scenarios; 3 repeats with **identical checksums**; p50/p95/p99, ns/interaction,
  interactions/s, holdout; memory bytes secondary.
- Stages separated: neighbor build (e.g., N=512 12.8-27 us), hot kernel (0.48-0.61 ms),
  packing conversion N=8192 ~3.3 ms, Kahan reduction 41 us vs pairwise 4.0 us, combined mixed
  pipeline 6.18 ms. Controlled 4-thread thermal speedup **1.10-1.26x** (thread creation per step
  overhead; single-thread rows reported separately). Explicit AVX2 vs scalar wins 10.5-12.8x
  gravity, 3.9x N-body; O3 autovec holdout ~0.99-1.05x (no robust win).
- Conditional 33.33 ms model (explicit single-thread sequential assumption, NOT frame claim):
  gravity N=4096 one step 0.049 ms + SPH N=512 one step 0.161 ms + thermal N=65536 one substep
  0.286 ms = **0.497 ms** illustrative, 32.83 ms remaining; stages may be parallel/GPU offloaded;
  no game FPS prediction; GPU plan only (`GPU-BENCHMARK-PLAN.md`, NOT_RUN).

## 7. Gate G — checks and mutations (`mutations-summary.json`)
12/12 mutations detected in **all 3 runs** on real executable paths: overflow wrap, underflow,
cancellation, lost remainder, wrong unit, incorrect rsqrt (Newton0 vs Newton2), wrong FMA sign,
missing pair, double pair, bad rebase (false impulse/world), omitted packing cost (real timed
pack+compute), optimized-away benchmark (guarded checksum/time vs `-DMUT_NO_SINK` DCE zero).
Independent oracles re-derive key detections; RD1 regressions/known-red preserved; ASan pass.

## 8. Gate H — delivery / answer
Deliverables listed in `REPRODUCE.md` / `manifest.json`; separate SPEC/content/manifest/handoff
commits; clean worktree; status `REVIEW_PENDING`; no tolerance ratified, no solver selected.

**Answer to the research question:** the measurable gain in correct interactions/time comes
from explicit SIMD batching (AVX2/FMA/rsqrt+Newton with FP64 state/residual and guarded ranges)
and architectural layout changes (local-frame origin/rebase), not from lowering numeric precision
or autovec alone. Precision reduction is justified only in narrow-scale accumulators where
range/equivalent physics is proven (FIXED_INT64 µJ thermal, Q1000 rune field in RD1) and is
slower there; FP32/FP16/fixed Q32 are unjustified for authoritative thermal ledger, rune weak
accumulation or gravity state (cancellation/range/long-orbit failures), and AoS beat SoA on
scalar streaming — a useful negative result. All production/SMS/SPH/GPU decisions remain with the
owner and independent review of the exact final SHA.
