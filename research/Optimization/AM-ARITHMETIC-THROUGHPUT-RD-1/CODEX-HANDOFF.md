# CODEX-HANDOFF — AM-ARITHMETIC-THROUGHPUT-RD-1

Status: **`OFFLINE CPU-ONLY RESEARCH COMPLETE / REVIEW_PENDING`**. Not production acceptance,
not contract ratification, not UE-verified, not GPU-verified. No merge/push. Package:
`Game/docs/R&D/AM-ARITHMETIC-THROUGHPUT-RD-1/` in worktree
`C:/Users/Hasee/Desktop/projekt/Game-ArithmeticThroughput`, branch
`terralab/am-arithmetic-throughput-rd-1`, base `edf378e7f6949f5e3a51b5ea863ffaf34461367d`,
SPEC freeze rev 2 `501db42b480ed4dea483046dd055874ef0b1bbc0` (only SPEC files changed there).
Final content/manifest/final HEAD SHAs are recorded in `manifest.json` / `HANDOFF-COMMIT.txt`.

## Read first
1. `REPORT.md` — owner summary and key numbers.
2. `SPEC.md` / `SPEC.json` / `SPEC.sha256` — frozen rev 2 contract incl. gravity gate.
3. `GRAVITY-HANDOFF.md`, `GRAVITY-ACCURACY.csv`, `GRAVITY-BENCHMARKS.csv`.
4. `PRECISION-RECOMMENDATIONS.md` — per-kernel verdicts and minimal proposals.
5. `ARITHMETIC-BENCHMARKS.csv`, `SOLVER-BENCHMARKS.csv`, `ACCURACY-MATRIX.csv`.
6. `OPEN-BLOCKERS.json`, `REPRODUCE.md`, `manifest.json`, `evidence/*`.

## Measured-useful changes for Codex (proposals ONLY; nothing applied here)
1. **Local-frame world coordinates (FP64 origin + local offsets).** Measured: at x=2e6 m FP32
   world loses the +50 m displacement (error >1 m); local frame error 4.8e-4 m after 1000 steps
   (fixes coordinate cancellation; still misses strict 1e-4 m accumulation budget, so pair with
   FP64 state or residual where long integration needs it). Conditions: world scale >~1e3 m.
   Fallback: current FP64 world state. Rollback: remove adapter / keep behind default-OFF flag.
2. **AVX2/SIMD batching for bulk central gravity with FP64 state (or FP64 residual).**
   Measured: explicit 8-lane AVX2 FMA + rsqrt+Newton gives 32-41x over forced-scalar FP32
   (24-41x over FP64 scalar) on central-body steps; vec auto-vectorization 1.77-2.67x vs base.
   rsqrt bit-hack + 2 Newton max rel err 4.61e-6 <=1e-5 probe; add relative-error guard and
   `std::sqrt` fallback. Keep 1/r² law unchanged; keep pair symmetry/compensated accumulation
   for N-body; scalar candidates FAIL_SPEED. Conditions: bulk ordered bodies, not exact
   integer ledger path. Rollback: default-OFF dispatch, scalar FP64 path.
3. **Keep FP64 for authoritative physics**: gravity state/accumulators, thermal enthalpy
   ledger, momentum/angular/COM, rune accumulation thresholds. FP32 fails weak heat (-0.1269 K
   at 10k steps) and rune weak repeats (1.56e-3 K > 1e-4 K). Fixed µJ/Q1000 pass narrow budgets
   but are slower (FAIL_SPEED 0.37-0.52x) and fixed Q32 fails gravity dynamic range (underflow
   of ~1e-18 coefficients, physical r_s 1e-24 -> 0).
4. **Do not switch SPH/SMS/structural precision** in this gate: SPH B2/B4 known FAIL preserved
   under FP64/FP32/MIXED; FP32 speed 1.06-1.09x < 1.10; production SPH stepping OFF; SMS solver
   not selected, strength NOT_MODELED, structural BLOCKED.
5. **Do not accept fast-math for gated paths**: separate build reported; implausible speedups
   (965x chain) from reassociation/optimization; fast-math semantic change declared. INT128
   exact microbenchmark 4x faster is flagged as possible loop-invariant optimization anomaly
   (assembly review); not a production claim.
6. **Gravity winner:** no predeclared winner; keep FP64 for physics, use SIMD/local-frame as
   layout/vectorization improvements only. GPU `NOT_RUN`; Barnes-Hut not implemented separately
   from arithmetic; relativistic `OUT_OF_SCOPE_BLOCKED`.

## Conditions / rollback
All future changes: default OFF, atomic, isolated from Config/Content/foreign worktrees, with
scalar FP64 fallback; package can be rolled back by deleting
`Game/docs/R&D/AM-ARITHMETIC-THROUGHPUT-RD-1/` (baseline `edf378e7` unchanged). Never roll back
WMS durable state over newer revision/tombstone. Independent review of the exact final commit
is required; owner acceptance is a separate act; status `REVIEW_PENDING`.
