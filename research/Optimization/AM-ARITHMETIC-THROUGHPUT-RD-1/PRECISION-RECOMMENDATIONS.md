# PRECISION-RECOMMENDATIONS — AM-ARITHMETIC-THROUGHPUT-RD-1

Status: **offline CPU research only, `REVIEW_PENDING`**. Not production acceptance, not a
contract ratification, not UE/RHI/GPU verification. Numbers below come from
`evidence/arithmetic-summary.json`, `evidence/gravity-summary.json`,
`evidence/solver-summary.json`, `evidence/mutations-summary.json` and the CSV artifacts.

## 1. Answer to the owner hypothesis (measured, not assumed)

Harness: clang++ 23.1.1, i5-10200H, base build `-O2 -ffp-contract=off -fno-fast-math
-fno-vectorize -fno-slp-vectorize -march=native` (AVX2/FMA/F16C enabled for conversion only);
30 samples after 3 warmups; runtime-perturbed inputs; checksum outside timer.

| Chain of 5 multipliers (latency, ns per 5-op chain) | measured |
|---|---:|
| FP64, 16-decimal literals | 6.035 |
| FP64, 1-decimal literals | 6.032 (ratio 0.999 -> no speed difference) |
| FP32, 5-digit inputs | 6.034 (scalar parity with FP64, ratio 1.000) |
| FIXED Q=1000 normalized chain | 13.006 (0.46x FP64 -> FAIL_SPEED) |
| FP16 emulated (round after every op) | 25.285 (0.24x FP64 -> FAIL_SPEED) |
| INT128 exact wide microbenchmark | 1.465 (see anomaly note) |

- Writing more decimal digits does NOT cost more: FP32 1-decimal vs 16-decimal negative
  control ratio = 1.000; FP64 1 vs 16 decimal ratio = 0.999. Digits are a representation
  property, not a hardware speed property.
- Fixed-point integer arithmetic was **slower** in the direct chain (every rescale `mul+div`
  or shift/round and overflow checking costs), slower for rune chain (37.3 vs 14.0 ns), slower
  for thermal (8.2 vs 4.3 ns/cell), and slower for gravity fixed Q32 (0.20-0.55x FP64). The
  blanket hypothesis "integers are faster" is **not proven** and on this hardware is false
  for the tested fixed/int paths.
- `INT128_exact` measured 4.12x faster per chain in this micro-harness; because the operation
  is loop-invariant and integer algebra allows transformation, this anomaly is **flagged and
  not used as a production claim** (assembly excerpts are saved; the exact product is still
  required to be verified against Python bigint, which it is). Treat integer microbenchmarks
  as requiring assembly review (mutation `optimized_away_benchmark` is in the suite).
- `-ffast-math` build produced implausible speedups (e.g., 965x chain, 111x div) and changes
  semantics/optimization; it is reported separately and **not admissible** for accuracy-gated
  paths. The subnormal checksum probe did not differ between base and fast builds in this run
  (`semantics_changed_by_fast_math_ftz=false`); no FTZ claim is made beyond the declared
  compiler semantic change. Explicit SIMD AVX2 rows and vec-vs-base speedups are in
  `ARITHMETIC-BENCHMARKS.csv` / `arithmetic-summary.json` (widening/int32 SIMD is not a free
  win: widening mul32x32->64 measured ~2.5x faster in vec build vs forced-scalar base, while
  fixed rescale remains integer division bound).

## 2. Kernel verdicts (accuracy and speed separately)

| Kernel / representation | Accuracy | Speed / verdict | Recommendation |
|---|---|---|---|
| Thermal FP64 | PASS 50 cycles (drift 0), partial phases, weak heat | baseline 4.30 ns/cell | **KEEP FP64** for enthalpy/energy ledger |
| Thermal FIXED_INT64_uJ | PASS all tested budgets | 8.20 ns/cell (0.52x) | Valid narrow-scale ledger candidate, not a speed win; scale must stay per-quantity |
| Thermal MIXED FP32+FP64RES | PASS | 8.20 ns/cell (0.52x) | Acceptable fallback when residual storage is needed; not faster |
| Thermal FP32 | FAIL: weak same-sign 0.037 K x 10000 drift **-0.1269 K** (budget 1e-3 K); 50 cycles/partial pass | 5.27 ns/cell | **FAIL_ACCURACY** for weak accumulation; do not replace FP64 ledger with FP32 |
| Thermal FP16_kJ / INT32_mJ | FAIL: FP16 cycle drift 403 J/kg, weak heat -369.9 K; INT32_mJ partial vaporization overflow | slower/overflow | **FAIL_ACCURACY** |
| Rune FP64 | PASS all Fehu/Isa/Raidho solo/pair/triple, AB/BA, grouping | 13.99 ns/chain | **KEEP FP64**; integer field constants/order remain exact |
| Rune FIXED_INT64_s1000 | PASS all chains + grouping + 10000 weak repeats | 37.32 ns/chain (0.37x) | Exact enough at Q=1000, but **FAIL_SPEED**; no reason to switch from FP64 |
| Rune FP32 | PASS chains, **FAIL** weak repeat 10000 x Fehu 0.1: T=100293.1484375 vs oracle 100293.15 (err 1.56e-3 K > 1e-4 K) | 14.89 ns/chain | **FAIL_ACCURACY** for accumulation; threshold/order-sensitive paths stay FP64/exact |
| SPH FP64 / FP32 | Known B2 resting bath FAIL (vmax 11.451 cm/s; pressure err 87.6%) and B4 dam break FAIL (front err 75.5%) **preserved** under FP64/FP32_STORAGE/MIXED_FP32RES; FP16 Poly6 H^9=262144 overflows binary16 range | FP64 2008 ns/particle-step at N=512; FP32 1887 (1.06x, <1.10 threshold -> FAIL_SPEED/parity) | **Do not enable** precision-driven SPH rewrite; production SPH stepping OFF; model/CFL/REST blockers unchanged |
| Structural reference (1D bar) | FP64 exact, FP32 rel 2.5e-8 pass; FIXED_Q32 rel 1.70e-6 > 1e-6 budget; damage crossing step exact | reference-loop only | **BLOCKED** (SMS solver not selected, strength NOT_MODELED); no fracture/SMS claim |
| Fixed-point generic | Q32 range/dynamic-range failures: gravity coupling ~6.7e-15 underflows Q32 (Nbody fixed zero forces / overflow flags), physical r_s~1.5e-24 quantized to 0, elastic bar exceeds budget | slower than FP64 | **Not recommended** as general world/physics format; choose per-field fixed only after explicit scale + overflow tests |

## 3. Gravity gate — four separate verdicts (no predeclared winner)

Full evidence: `GRAVITY-ACCURACY.csv`, `GRAVITY-BENCHMARKS.csv`, `evidence/gravity-summary.json`,
`GRAVITY-HANDOFF.md`.

1. **Arithmetic:** FP64 reference `PASS_SCOPED` (0 arithmetic-precision failures, 0
   nonfinite/overflow). FP32 `FAIL_ACCURACY` (33 arithmetic-precision failures: long orbits,
   1000/10000-step free fall, large-scale world x=2e6 m, cancellation, two-body/N-body).
   `MIXED_FP32FORCE_FP64STATE` `FAIL_ACCURACY` (10 failures: cancellation, long central/Kepler
   precision, 10000-step uniform free fall due FP32 constant 9.81). `FIXED_Q32_MIXED`
   `FAIL_ACCURACY` (20 + overflow; Q32 underflow/quantization; physical horizon 0).
   `FP16_emulated` `FAIL_ACCURACY` (76; 26 nonfinite/overflow). `LOCAL_FRAME_FP32` fixes the
   large-coordinate loss (>1 m world error -> 4.8e-4 m local after 1000 steps) but still exceeds
   the strict 1e-4 m budget; local frame is necessary, not sufficient without residual/FP64 state.
2. **Stability:** FP64 `PASS_SCOPED`; documented integrator model error converges with dt
   (circular phase ratio 16.0 at dt/4; Kepler energy drift ratio 96.5 at dt/10; circular energy
   drift ratio 2.8e6). FP32, FIXED, FP16, MIXED fail long-run precision/stability budgets.
   Isolated two-body FP64/F32/MIXED momentum and angular deltas are 0 at emitted precision;
   N-body random cluster momentum/COM absolute budgets are stress-limited and reported in the
   `stability_model_issue` column, not hidden.
3. **Physical correctness:** FP64 passes every law oracle (well pull floor, tidal sigma,
   RuneFieldSI softened/windowed radial, 16/256-source superposition, cancellation, horizon
   game vs physical, fall-time event, two-body separation). FP32/MIXED fail the cancellation
   oracle (eps=0.001 at d=100: FP32 residual ~0.4% error); fixed fails horizon/separation; FP16
   fails 13 law metrics. No gravity law was replaced; 1/r² kept; game floors/softening/cutoff
   documented. Relativistic regimes `OUT_OF_SCOPE_BLOCKED`; Barnes-Hut not implemented and not
   mixed with arithmetic gains.
4. **Performance:** scalar candidate arithmetic does **not** beat scalar FP64 in the core
   gravity kernels: FP32 scalar 0.61-0.93x, FP16 0.14-0.71x, FIXED 0.18-0.55x, MIXED ~0.94-1.11
   (mostly parity, some FAIL_SPEED) -> FAIL_SPEED for integer/FP16; FP32 scalar FAIL_SPEED on
   this wrapper. Vectorization is the real measured gain: `vec` auto-vectorization vs forced-scalar
   base gives 1.77-2.67x on central-body steps; explicit 8-lane AVX2 FMA + rsqrt+Newton gives
   32-41x over forced-scalar FP32 (24-41x over FP64 scalar) on central-body steps (36 PASS_SPEED
   rows, 45 PARITY in the same-build table).
   rsqrt bit-hack + 2 Newton: max relative error 4.6e-6 over [1e-3, 1e6], passes the 1e-5 probe;
   use only with FP64/local state and error guard, fallback to `std::sqrt`.
   GPU `NOT_RUN` (no exclusive slot, no GPU timestamps/FPS claimed).

## 4. Minimal measured-useful changes for Codex (proposals only, NOT applied)

1. **Local-frame world coordinates** (`LOCAL_FRAME`: FP64 origin + local offsets). Evidence:
   large-scale x=2e6 m loses +50 m displacement in FP32 world, local frame recovers it.
   Conditions: world coordinates >~1e3 m; keep accumulator/state in FP64 residual if long
   integration must meet 1e-4 m. Fallback: current FP64 world state. Rollback: remove adapter,
   keep old path behind default-OFF flag.
2. **AVX2/FMA batching for bulk central gravity** with FP64 state (or FP64 residual) and
   precomputed GM; rsqrt+Newton with relative-error guard <=1e-5; pair symmetry and compensated
   accumulation for N-body. Evidence: 1.48-2.7x central-body throughput vs forced-scalar base;
   scalar candidates FAIL_SPEED. Conditions: bulk ordered bodies, no exact integer ledger path;
   fallback scalar FP64; rollback default-OFF dispatch. Do not use FP32 force for cancellation-
   dominated superposition without compensation (MIXED failed cancellation).
3. **Keep FP64** for thermal enthalpy ledger, gravity state/accumulators, momentum/angular/COM,
   rune accumulation thresholds. Use fixed µJ/Q1000 only where narrow scale and overflow checks
   are enumerated; measured fixed is 0.37-0.52x speed and FAIL_SPEED.
4. **Do not switch SPH/SMS/structural precision** in this gate: SPH B2/B4 known FAIL preserved;
   production SPH stepping OFF; SMS solver not selected / strength NOT_MODELED / BLOCKED.
   SPH FP32 speedup 1.06-1.09x is below 1.10 and accuracy path is model-blocked.
5. **Do not accept fast-math** for gated paths (semantic/optimization anomaly documented);
   keep separate build and never mix with integer/exact budgets.

## 5. Amdahl / limitations / rollback

- No UE profiling/FPS measurement was performed; Amdahl extrapolation to game FPS is NOT claimed.
  A microbenchmark speedup is only a candidate for its measured kernel share.
- All proposals are default-OFF, atomic, isolated from Config/Content/foreign worktrees; this
  package is docs/tools/tests/evidence only and can be removed by deleting
  `Game/docs/R&D/AM-ARITHMETIC-THROUGHPUT-RD-1/` (baseline `edf378e7` remains).
- Independent review of the exact final commit is required; status remains `REVIEW_PENDING`.
