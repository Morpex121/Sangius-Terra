# CODEX-HANDOFF — AM-VECTORIZED-PHYSICS-KERNELS-RD-2

Status: **`OFFLINE CPU-ONLY RESEARCH COMPLETE / REVIEW_PENDING`**. Not production acceptance,
not contract ratification, not UE/GPU-verified. No merge/push. Worktree
`C:/Users/Hasee/Desktop/projekt/Game-VectorizedPhysics`, branch
`terralab/am-vectorized-physics-kernels-rd-2`, baseline RD1 handoff
`c00b302de2224acecd61588c2a16800b48f67149`, SPEC freeze
`cbb031f9572399eb7964bdb7e00893e073dd047c` (only SPEC files). Content/manifest/handoff SHAs are
in `HANDOFF-COMMIT.txt` and `manifest.json`; final HEAD SHA reported in final message (commit
cannot contain its own hash).

## Read first
`REPORT.md`, `SPEC.md`/`SPEC.json`/`SPEC-CHANGES.md`, `BASELINE-AUDIT.md`,
`ERROR-BUDGET-CANDIDATE.md`, `SOURCE-MAP.md`, `PRECISION-DISPATCH-CANDIDATE.md`,
`OPEN-BLOCKERS.json`, `REPRODUCE.md`, `KERNEL-BENCHMARKS.csv`, `GRAVITY-BENCHMARKS.csv`,
`ACCURACY-MATRIX.csv`, `END-TO-END-BENCHMARKS.csv`, `GPU-BENCHMARK-PLAN.md`, `evidence/`.

## Kernels that really exist (offline R&D, not integrated)
`tools/vp_simd.hpp`, `vp_common.hpp`, `vec_bench.cpp`, `gravity_rd2.cpp`, `loads_rd2.cpp`,
`e2e_bench.cpp`, `kernel_tests.cpp`, `mutations_rd2.cpp`, `run_known_fails.py`,
`oracle_rd2.py`, `analyze_rd2.py`, `run_all.py`, `make_manifest.py`.

## Minimal measured-useful changes for a future Codex/UE gate (NOT applied)
1. **Explicit AVX2/SoA gravity central & N-body batch with FP64 state** (or FP64 residual).
   Measured 10.5-12.8x e2e gravity central vs scalar FP32, 7.2-19.7x in gravity harness,
   3.6-4.3x N-body pairs (pairs counted once); O3 autovec alone mostly PARITY (holdout
   ~0.99-1.05x). Conditions: bulk ordered bodies, guarded rsqrt (`x>0` finite, relative guard
   <=1e-5, `std::sqrt` fallback), symmetric pair accumulation/reductions; fallback scalar FP64.
2. **Local-frame world coordinates** (FP64 origin + local offsets). Fixes FP32 world x=2e6 m loss
   (error 50 m -> local x 0.477 mm, matches RD1 0.48 mm). Conditions: world >~1e3 m; rebase
   only coordinates, never velocity (false impulse 0 verified); use FP64/residual state where
   strict 0.1 mm or candidate 2 mm 3D norm is required (z accumulation 2.69 mm remains).
3. **Keep FP64 accumulators** for thermal enthalpy, rune accumulation, gravity state/energy/
   momentum/angular; FP32 thermal fails weak heat (-0.1269 K at 1e4, +5.15 K at 1e5) and
   enthalpy rounding (-289.8 J/kg at 1e4); rune FP32 fails strict 1e-4 (1.56e-3 at 1e4) and
   candidate 1e-2 at 1e5 (0.025 K). Fixed µJ/Q1000 only narrow-scale; fixed Q32 fails gravity
   dynamic range and N=256 structural stiffness range (explicit overflow refusal).
4. **Do not change SPH/SMS**: pinned B2/B4 known-red preserved; production SPH stepping OFF;
   SPH AoS/SoA layout result negative (AoS 8.90 < SoA 12.87 ns/body scalar); SMS strength/
   fracture BLOCKED, reference bar only.
5. **Do not accept fast-math** for gated paths (corrected chain speedup 6.67x, semantic
   change; 965x RD1 anomaly not reproduced). INT128 1.47 ns anomaly resolved to 5.29 ns with
   runtime-varying inputs. BF16 strict budget FAIL (7.75e-3) reported.

## Conditions / rollback
All future changes default OFF, atomic, isolated from Config/Content/foreign worktrees, with
scalar FP64 fallback and deterministic fixed-order reductions; package rollback removes
`Game/docs/R&D/AM-VECTORIZED-PHYSICS-KERNELS-RD-2/` only. Do not change SPF/AM/SMS/WMS/WGS/
ARS/SAR contracts; SAR MEMORY/MB observe-only; independent review of exact final commit and
owner acceptance are separate (status `REVIEW_PENDING`).
