# PRECISION-DISPATCH-CANDIDATE — AM-VECTORIZED-PHYSICS-KERNELS-RD-2

Status: **PROPOSED CANDIDATE / NOT RATIFIED / NOT PRODUCTION ACCEPTANCE**. Do not select a
production solver or ratify budgets from this package. All proposals are default OFF, atomic,
with scalar FP64 fallback and clean rollback.

## 1. What kernels really exist vs proposed
**Exist (offline CPU R&D, compiled C++17 in this package):**
- `vp_simd.hpp`: explicit AVX2 8-lane float / 4-lane double add/mul/FMA/div/sqrt/rsqrt+Newton 0/1/2,
  polynomial5, clamp, tail-safe scalar fallback, range/sign/zero/NaN/Inf guarded rsqrt wrapper;
  Kahan/Neumaier/pairwise reductions.
- `vec_bench.cpp`: corrected microbenchmarks with runtime-varying inputs, seeded order, p50/p95/p99.
- `gravity_rd2.cpp`: uniform/central/Kepler/two-body/N-body direct/tidal/dynamic-source/coupling
  kernels, local-frame + FP64 origin + rebase tests, proposed Barnes-Hut monopole (NOT production).
- `loads_rd2.cpp`: thermal enthalpy/contact/diffusion, rune chain/cast/thresholds, SPH grid/direct
  + mixed radii, structural reference bar/torque/mixed materials.
- `e2e_bench.cpp`: 3-size end-to-end, stage decomposition, holdout, controlled 4-thread rows.
- `kernel_tests.cpp` + `mutations_rd2.cpp`: tails/unaligned/canary/guarded rsqrt + 12 mutations.

**Proposed API seams (for a future separate Codex/UE gate, not implemented in production):**
- `PrecisionDispatch::{Scalar64, AutoVecO3, Avx2F32FmaRsqrt, Avx2F64, LocalFrame, FixedQ32}`
  selected per field/domain by declared budgets; no global format switch.
- Per-field split (input/storage/arithmetic/accumulator/output):
  - Gravity state/particles: keep FP64 authoritative state/accumulators; optional AVX2 FP32
    force/integration batch with FP64 state or FP64 residual; local frame = FP64 origin + local
    offsets; rebase only coordinates, never velocity (false impulse must be 0); guard rsqrt
    (`x>0` finite) with `std::sqrt` fallback and relative-error threshold 1e-5.
  - Thermal: FP64 enthalpy/energy ledger (or FP64 residual accumulator); temperature display may
    be quantized only in output; do not use FP32 accumulator for weak heat (drift -0.1269 K at
    1e4 steps, -289.8 J/kg enthalpy rounding at 1e4).
  - Runes: keep exact integer/order/threshold semantics and FP64 accumulation; FP32 field
    accumulation fails strict 1e-4 K and 1e5 weak repeats fail even candidate 1e-2 K.
  - SPH: keep pinned solver/known-red; no precision-driven rewrite (B2/B4 FAIL preserved;
    production stepping OFF).
  - Structural/SMS: reference-only bar; SMS strength/fracture BLOCKED; no fixed/fp32 promotion.
- Conversion/packing cost must be included in end-to-end timing (mutation `omitted_packing_cost`
  detects omitted conversion; stage rows in `END-TO-END-BENCHMARKS.csv` separate pack/neighbor/
  kernel/reduction).
- Determinism: fixed reduction order (Kahan/Neumaier/pairwise) or explicitly bounded
  nondeterministic mode; no bitwise parity claim across ISA.

## 2. Measured gain / error / conditions
| Candidate | Measured gain (same work) | Measured accuracy | Condition / fallback |
|---|---|---|---|
| Explicit AVX2 FP32 FMA + rsqrt+Newton (8 lanes) for central gravity | 10.5-12.8x vs scalar in e2e; 7.2-19.7x gravity_rd2; chain arrays 14.3x FP32 | FP32 state fails long orbits/cancellation; use FP64 state or residual; guarded rsqrt specials PASS | only bulk ordered bodies; relative error guard <=1e-5, `std::sqrt` fallback; scalar FP64 path |
| AVX2 FP64 4-lane central/N-body | 7.2-7.9x central; 3.6-4.3x N-body pairs | FP64 accuracy preserved (sqrt/div exact on vector) | pairs counted once; symmetric pair accumulation; fallback scalar FP64 |
| O3 autovec alone | mostly PARITY (26 parity / 2 pass / 3 fail gravity rows; e2e holdout ~0.99-1.05x) | n/a | not a claimed speed win; keep only as default compiler behavior |
| Local-frame FP64 origin + FP32 local | fixes world FP32 loss: x=2e6 m error 50 m -> local x 0.477 mm | local x matches RD1 0.48 mm; 3D norm 2.73 mm vs strict 0.1 mm/candidate 2 mm; rebase false impulse 0; moving origin 10.4 mm | worlds >~1e3 m; use FP64/residual state if strict 0.1 mm required; never rebase velocity |
| Fixed Q32/Q1000 | slower than FP64 (fixed chain 0.46x, Q1024 shift 6.3 ns; gravity fixed FAIL_SPEED; rune fixed RD1 slower) | thermal µJ/rune Q1000 narrow budgets pass in RD1; gravity Q32 dynamic-range fails (underflow ~1e-18, horizon r_s ->0); structural N16 strict fail 1.70e-6 >1e-6, N256 overflow refusal | only per-field narrow scale with explicit overflow counts; not general format |
| FP32 thermal accumulator | not faster (5.27 vs 4.30 ns/cell RD1; RD2 thermal accum slower than FP64) | fails weak heat strict & candidate (-0.1269 K at 1e4; +5.15 K at 1e5) | rejected for ledger; FP64/residual |
| Rune FP32 accumulation | ~same/14.9 ns RD1 | fails strict 1e-4 (1.56e-3 at 1e4), candidate fails at 1e5 (0.025 K) | rejected; FP64/exact |
| FP16/INT32 | slower/overflow | fails budgets/range (H^9 overflow, INT32 mJ overflow, FP16 thermal/gravity) | rejected on valid paths, overflow counted |
| Barnes-Hut monopole theta 0.5 | N=256: 389 nodes/45,614 visits vs 32,640 direct pairs; N=512 781 nodes/122,697 visits vs 130,816; build+traverse not faster than direct at these N | mean rel err 0.33%/0.42%, max 3.2%/16.8% | PROPOSED algorithm only; separate from arithmetic; no production solver selection |

## 3. Enable / rollback / future UE tests
- Enable conditions: measured hot-path share in real UE profile (not measured here), default-OFF
  feature flag, strict+candidate accuracy tests green on holdout, deterministic reductions, no
  known-red promotion, fallback verified on guards.
- Rollback: remove adapter/flag; package itself rolls back by deleting
  `Game/docs/R&D/AM-VECTORIZED-PHYSICS-KERNELS-RD-2/` (baseline `c00b302d` unchanged).
- Future UE tests for separate slot: tail/unaligned buffer tests through actual World tick,
  gravity central AVX2 vs scalar equivalence within strict/candidate, local-frame moving-origin
  rebase no false impulse, thermal weak heat ledger long-run, rune threshold/order parity,
  pinned SPH B2/B4 known-red unchanged, structural SMS BLOCKED marker, determinism 3 repeats,
  no production stepping enabled until owner approval.
