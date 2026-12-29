# BASELINE-AUDIT — AM-VECTORIZED-PHYSICS-KERNELS-RD-2 (Gate A)

Status: offline CPU audit, not production acceptance. Environment: Intel Core i5-10200H
(4 cores / 8 logical, nominal 2.4 GHz), 32 GB RAM, NVIDIA RTX 3060 Laptop 6 GB (GPU NOT_RUN),
clang++ 23.1.1, Python 3.14.7, Windows; power scheme/thermal zone attempts in
`evidence/hardware.json` (ACPI thermal zone absent/unavailable -> NOT_RUN for temperature;
no hardware perf counters). Single-thread main; controlled 4-thread rows separate.
Row order randomized with fixed seed 20261221; 30 samples (20 e2e), 5 warmup; runtime-changing
inputs; checksums observed outside timer; no volatile only in one variant. Builds:
forced scalar `-O3 -fno-vectorize -fno-slp-vectorize -ffp-contract=off -fno-fast-math`;
O3 autovec `-O3 -ffp-contract=off -fno-fast-math`; fast-math `-O3 -ffast-math` separate only.
`march=native -mfma -mf16c` same for all.

## 1. Real git objects / RD1 manifest verification
- Base `c00b302de2224acecd61588c2a16800b48f67149` is descendant of original `edf378e7`;
  RD1 SPEC `501db42b`, content `45785f31`, manifest commit `797b3ca2`, handoff `c00b302d` all
  exist (`evidence/pins.json`).
- RD1 `manifest.json` 47 files re-hashed from committed git blobs at `c00b302d`: **0 mismatches**
  (LF-SHA-256 and git blob SHA-1), content SHA matches `45785f31`; status `REVIEW_PENDING`.
- Production/Config/Content diff vs baseline: empty. Unified `b9582e2b` and water `1d30178d`
  objects exist and are descendants of original base.
- Frozen references read-only; RD1 package files unchanged by this gate.

## 2. Unit audit and RD1 reproduction (corrected methodology)
All timings say what is counted: `ns per 5-op chain`, `ns per element`, `ns per body/step`, or
`ns per pair interaction`; `interactions/s = 1e9/ns_per_interaction` with pairs counted once.

| Quantity | RD1 reported | RD2 corrected measurement | Difference / cause |
|---|---:|---:|---|
| FP64 five-multiplier chain latency | ~6.03 ns/chain | **5.03 ns/chain** | same order; RD2 normalizes row factors to product=1 (varying runtime multipliers, no decay/overflow) |
| FP32 five-multiplier chain latency | ~6.03 ns/chain | **5.03 ns/chain** | scalar FP32 == FP64 parity confirmed |
| 1 vs 16 decimal digits (FP64/FP32) | ratio ~1 | ratio **1.0015** | digits are not a speed cost |
| FIXED Q1000 chain | ~13 ns/chain | **36.99 ns/chain** | RD1 divided by compile-time 100000 (magic-mul optimize) and operands decayed to zero; RD2 uses runtime-scaled row factors with `idiv`-bound division. Power-of-two Q1024 shift path = **6.29 ns** -> cost is integer divide/rescale, not fixed-point per se |
| FP16 emulated chain | ~25.3 ns/chain | **21.20 ns/chain** | round after each op, F16C convert+software round |
| INT128 exact wide | 1.47 ns suspicious | **5.29 ns/chain** | anomaly resolved: RD1 loop-invariant multipliers allowed integer algebraic/loop optimization; with runtime-varying multipliers exact 5x128-bit mul is ~5.3 ns |
| UINT64 modular wrap | — | **1.51 ns/chain** | modular multiplication is associative: compiler can combine the 5 multipliers/period rows; documented as modular-not-exact separate task |
| fast-math max chain speedup | 965x suspicious | **6.67x** (FP32 chain), ~6.4x FP64 | 965x not reproduced; fast-math still semantic change (reassociation/contraction) and is NOT an accuracy reference |
| AVX2 vs forced scalar | 32-41x gravity central | **7.2-19.7x gravity central** (explicit 8-lane FP32 vs scalar), **10.5-12.8x e2e gravity**, N-body pairs **3.6-4.3x**, chain arrays **7.2x FP64 / 14.3x FP32** | same order of magnitude; RD1 had double API scaffold splitting; RD2 measures real pair/body interactions; no peak-width claim |
| BF16 normalized chain | — | rel 0.39-1.57% across seeds | 8-bit significand; strict 5e-3 PASS/FAIL varies by seed and is reported honestly; no candidate budget asserted |

Accuracy: exact wide product matches Python bigint; normalized FP64/FP32/FP16/BF16 match
Decimal/numpy-half oracles within budgets (BF16 strict fail); fixed Q10/Q100/Q1000 integer chains
match Python oracle exactly; reduction `1.0 + 999999*1e-6` exact 1.999999: naive 1.9999989999177
(error 8.2e-11), Kahan/Neumaier ~exact (<1e-12), pairwise ~exact.
rsqrt bit-hack+Newton max rel error: 0 iters 3.43e-2, 1 iter 1.75e-3, 2 iters 4.61e-6 (RD1
grid), extreme range [1e-30,1e30]: 3.39e-2 / 1.74e-3 / 4.54e-6. Unguarded special inputs
(0, negative, ±inf, NaN) fail 4-5 of 6 specials -> **range/sign/zero/NaN guard required**
(`rsqrt_guarded_scalar`; guarded tests PASS).

## 3. Compiler/ISA evidence
- `evidence/vectorization_reports.txt` (clang `-Rpass=loop-vectorize/-missed/-analysis`) and
  `evidence/asm/*_excerpts.txt` (Intel asm excerpts: vfmadd/vmulps/mulpd/vcvtph/vrsqrt/idiv/
  imul/shifts present) saved for vec, gravity, e2e builds.
- `evidence/sanitizer.json`: ASan kernel tests compiled and **PASS** (396 checks, 0 failures,
  tails N=0,1,7,8,9 unaligned with canaries, deterministic 3 repeats).
- Compiler flags/commands in `evidence/build_commands.txt`; hardware metadata
  `evidence/hardware.json`; CPU TSC cycles/op and first/second-half medians in raw JSON rows.

## 4. Findings / negative results
1. "More decimal digits slower" is false in FP32/FP64 hardware; fixed integer chain is slower
   due to rescale/divide and scalar overhead, not faster.
2. RD1 INT128 1.47 ns and fast-math 965x were methodology artifacts; corrected values are 5.29 ns
   and 6.67x. Still fast-math changes semantics and is not used for accuracy.
3. On 4096-body forced-scalar central update, **AoS = 8.90 ns/body is faster than SoA = 12.87
   ns/body and AoSoA8 = 9.03 ns/body** (cache-line stream locality); SoA/vectorization only wins
   in explicit SIMD kernels (AVX2 central 7-20x).
4. O3 autovec vs forced scalar in gravity harness is mostly PARITY (26 parity, 2 pass, 3 fail of
   31 throughput rows); the large speedups come from explicit AVX2/FMA/rsqrt kernels, not
   compiler autovec of the scaffolded scalar loops.
5. All verdicts are computed from raw evidence; no FAIL was turned into PASS by changing strict
   thresholds.
