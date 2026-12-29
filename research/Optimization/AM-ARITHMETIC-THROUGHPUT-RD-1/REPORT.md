# REPORT — AM-ARITHMETIC-THROUGHPUT-RD-1 (revision 2, gravity gate)

Verdict: **OFFLINE CPU-ONLY RESEARCH PACKAGE COMPLETE; `REVIEW_PENDING`**. Not production
acceptance, not contract ratification, not UE/UBT/RHI/GPU verification. Production source,
Config, Content and foreign worktrees were not modified; no merge/push. Base
`edf378e7f6949f5e3a51b5ea863ffaf34461367d`, frozen SPEC rev 2 commit
`501db42b480ed4dea483046dd055874ef0b1bbc0`. CPU-only clang++ 23.1.1 on i5-10200H; GPU `NOT_RUN`.

## 1. What was checked

- **Isolation/pins:** baseline + frozen references `b9582e2b` (unified matter core) and
  `1d30178d` (SPH adaptive water RD-1) verified present with baseline as ancestor
  (`evidence/pins.json`); AM-ADAPTIVE-PRECISION `9fcdf7ca` read-only not duplicated; no
  production/Config/Content diff vs baseline (check in pins evidence).
- **Microbenchmarks A/B/C:** 5-multiplier chains (int/exact wide/normalized fixed scales
  10/100/1000/2^10/FP64/FP32/FP16/BF16), ops add/mul/FMA/div/reciprocal/sqrt/rsqrt/poly/clamp/
  dot/cross/convert/rescale, latency vs throughput, scalar vs explicit AVX2 vs auto-vectorized
  builds, FTZ/fast-math separate, runtime inputs, checksum guard, 30 samples, assembly excerpts.
  Raw: `evidence/arith_{base,vec,fast}_raw.json`; CSV `ARITHMETIC-BENCHMARKS.csv`.
- **Physical kernels:** thermal enthalpy/50 freeze-thaw/weak heat/partial phases, rune
  Fehu/Isa/Raidho chains AB/BA/grouping/weak repeats, SPH offline Poly6+Tait+forces+CFL with
  pinned known B2/B4 FAIL preservation, structural reference 1D bar/damage (SMS BLOCKED,
  strength NOT_MODELED), coordinate-scale/local-frame effects.
  CSV `SOLVER-BENCHMARKS.csv`, `ACCURACY-MATRIX.csv`, evidence `solver-summary.json`,
  `known-fails.json`.
- **Mandatory gravity gate 6A:** unified field law, central/softened radial, superposition
  1/16/256 sources, direct N-body, tidal gradient, horizons; independent analytic/mpmath/Decimal
  oracles, 50/1000/10000 steps, 100-period orbits, three dt, convergence, energy/momentum/COM,
  CPU latency/throughput, mutations. Files `GRAVITY-BENCHMARKS.csv`, `GRAVITY-ACCURACY.csv`,
  `GRAVITY-HANDOFF.md`.
- **Mutation suite:** 11/11 detected on real paths (overflow, dropped rescale, lost remainder,
  optimized-away benchmark, wrong unit, wrong FMA/rounding, gravity wrong sign/missing power/
  lost small contribution/r² overflow/broken pair symmetry); clean paths pass.
- **Artifacts:** raw timings, hardware/ISA/compiler metadata, asm excerpts, build commands,
  raw/LF SHA-256 + git blob IDs (`manifest.json`), `SOURCE-MAP.md`, `REPRODUCE.md`,
  `CODEX-HANDOFF.md`, `OPEN-BLOCKERS.json`.

## 2. Key results

### Arithmetic
- Writing more decimal digits does not cost speed: FP64 1 vs 16 decimals ratio 0.999; FP32
  negative control 1 vs 16 decimals ratio 1.000 (0.5707 ns both).
- Scalar chain of five 5-digit multipliers: FP64 6.035 ns, FP32 6.034 ns (parity, 1.000x),
  FIXED Q=1000 13.006 ns (0.46x -> **FAIL_SPEED**), FP16 emulated 25.285 ns (0.24x).
  `INT128_exact` 1.465 ns is flagged as a possible loop-invariant optimization anomaly (not
  used for recommendation); assembly excerpts saved.
- `-ffast-math` produced implausible speedups (e.g., 965x chain, 112x div) from reassociation/
  optimization and is not admissible for gated paths; subnormal probe checksum was unchanged
  (no FTZ observed in this probe; semantic change declared separately).
- Explicit AVX2/SIMD and vec auto-vectorization rows are in the CSV; integer widening and
  integer division are not free wins (int32 widen vec ~2.5x vs forced-scalar base, fixed
  rescale remains division-bound).

### Solvers
- Thermal: FP64, FIXED_INT64_uJ and MIXED_FP32_FP64RES PASS all declared budgets;
  **FP32 FAILS weak heat accumulation** (0.037 K x 10000 same-sign drift -0.1269 K > 1e-3 K)
  and FP16_kJ/INT32_mJ fail (cycle drift 403 J/kg; weak heat -369.9 K; overflow).
- Runes: FP64 and FIXED_INT64_s1000 PASS all solo/pair/triple/AB/BA/grouping (chain [F,F]
  T=543.15 K vs separate 493.15 K, delta 250 vs 200 field); **FP32 FAILS 10000 weak repeats**
  (100293.1484375 vs oracle 100293.15, err 1.56e-3 K > 1e-4 K). Fixed is 0.37x speed.
- SPH: B2 resting bath (vmax 11.451 cm/s; pressure error 87.6%) and B4 dam break (front error
  75.5%) remain **FAIL** across FP64/FP32_STORAGE/MIXED_FP32RES (known-fail preservation true);
  FP16 H^9 range overflow; FP32 speed 1.06-1.09x < 1.10 threshold -> no speed win; production
  SPH stepping stays OFF.
- Structural: reference 1D bar FP64 exact, FP32 rel 2.5e-8, FIXED_Q32 rel 1.70e-6 > 1e-6;
  crossing step 100 exact; status **BLOCKED** (SMS solver not selected, strength NOT_MODELED).

### Gravity (four separate verdicts in GRAVITY-HANDOFF.md)
- FP64: arithmetic/stability/physical correctness `PASS_SCOPED` (0 arithmetic failures, 0
  overflow; all law oracles pass; model error converges: phase ratio 16.0 at dt/4, Kepler
  energy 96.5 at dt/10).
- FP32/MIXED/FIXED/FP16: `FAIL_ACCURACY` on gravity (33/10/20/76 arithmetic failures,
  FP16 26 nonfinite/overflow; cancellation, long orbits, large scale; fixed Q32 dynamic-range
  underflow). LOCAL_FRAME_FP32 fixes large-coordinate loss (>1 m -> 4.8e-4 m) but still misses
  strict 1e-4 m accumulation budget.
- Performance: no scalar integer/fixed/FP16 speed win; FP32 scalar 0.61-0.93x, FIXED 0.18-0.55x,
  FP16 0.14-0.71x, MIXED parity ~0.94-1.11x -> FAIL_SPEED/PARITY. Vectorization is the measured
  gain: explicit 8-lane AVX2 FMA+rsqrt+Newton 32-41x vs forced-scalar FP32 (24-41x vs FP64
  scalar) on central-body steps; vec auto-vectorization 1.77-2.67x vs base. rsqrt+2 Newton max
  rel error 4.61e-6 <=1e-5. GPU/N-body Barnes-Hut/relativistic: `NOT_RUN`/not implemented/out of
  scope as declared.

## 3. Recommendation summary

Keep FP64 for authoritative physics state, accumulators, gravity, thermal/rune ledgers and
exact integer field/order classification. Fixed-point is only a narrow-scale candidate
(thermal µJ / rune Q1000 pass accuracy but are slower and FAIL_SPEED; not valid for gravity
dynamic range). FP32 is not a blanket replacement (weak heat, weak rune repeats, long gravity
orbits/cancellation fail). The measured-useful directions are local-frame world coordinates
(with FP64 origin/residual) and SIMD/AVX2 batching of bulk central gravity with FP64 state and
error guards; all default-OFF, atomic, with fallback/rollback per `PRECISION-RECOMMENDATIONS.md`.
No game FPS or Amdahl extrapolation is claimed.

## 4. Limitations / open blockers

UE/UBT/Editor/Monolith/RHI/GPU runs: **NOT_RUN**. Offline kernels are transcriptions, not
compiled production runtime; SPH C++ uses direct pairs rather than neighbor grid; no hardware
perf counters/thermal sensor; fast-math and INT128 anomalies documented; SMS solver/strength
remains blocked; SPH model/CFL/REST blockers unchanged; property source split from preflight
remains open. Independent review of exact final commit and owner decisions are required;
status `REVIEW_PENDING`, no self-acceptance.
