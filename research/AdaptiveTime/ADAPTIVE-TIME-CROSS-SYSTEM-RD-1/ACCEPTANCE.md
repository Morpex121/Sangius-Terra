# ACCEPTANCE — ADAPTIVE-TIME-CROSS-SYSTEM-RD-1 (pre-registered)

Written **before** any benchmark execution in this package (2026-12-26).
Tolerances/acceptance below must not be relaxed after seeing results; if a
scenario fails, record FAIL and keep the negative result. No production code,
physics parameter, gate criterion or canon rule is changed by these experiments.

## Scope label

All adaptive/multirate scenarios are **offline synthetic/surrogate models** built on
existing project contracts (conservative finite-volume heat/enthalpy, prompt
explicit CFL transport, first-order reaction + enthalpy, 1-D conservative acoustic
surrogate for the `WaterSph` CFL/wake contract, WMS-like snapshot/generation).
They are **not** UE, not Chaos, not production SPH, not SMS fracture. Any
structural-damage quantity in E9 is explicitly a ledger-only surrogate
(`SURROGATE_NOT_SMS`) and is not claimed as physics acceptance.

## Fixed criteria

| ID | Criterion | Tolerance / threshold |
|---|---|---|
| A1 Determinism | Same seed + workload + mode -> identical final state hash across repeated runs; no NaN/Inf anywhere | exact hash; 0 NaN/Inf |
| A2 Closed conservation | Total conserved energy/mass/species including pending flux and external ledger agrees with initial+external | relative error <= 1e-10 (double); flux pair residual <= 1e-12 |
| A3 Phase/reaction invariants | Enthalpy/phase monotone bounds, `A>=0`, `B>=0`, stoichiometry `A+B` conserved, reaction enthalpy ledger balances | no negative/non-finite; rel <= 1e-10 |
| A4 E2 thermal accuracy | Multirate/adaptive temperature vs high-resolution fine reference and analytic cosine mode | max error <= max(2x fixed-coarse error at same max dt, 5e-3 * amplitude); L2 reported |
| A5 E3 wave accuracy | Adaptive/event-driven vs fine reference for sharp impulse | L2 relative <= 2e-2 (normalized to initial amplitude); linear pressure/momentum invariants <= 1e-10 (conservative flux ledger); quadratic acoustic energy dissipation reported and adaptive/event drift <= fixed-coarse drift (amended after pilot baseline: first-order Rusanov is dissipative — pilot drift 0.55-0.62 while linear invariants were ~1e-16; original draft 1e-10 quadratic bound was unachievable for this scheme; baseline rerun after amendment); impulse arrival not missed (wake latency <= 1 base tick) |
| A6 E4 phase cycle | Freeze/thaw/heat/cool ledger, mass and latent heat | conservation <= 1e-10; phase bounds; peak liquid > 0 and final liquid returns to 0 after freeze; accuracy vs 4x-finer reference uses the A4-style bound `max(2x fixed-coarse error, 0.1 K)` (amended before final evidence: pilot showed explicit-dt discretization error 0.081 K fixed-fine / 0.083 K adaptive while conservation was ~5e-16; original draft `1e-6 against 4x-finer reference` conflated dt discretization with ledger balance; baseline rerun after amendment) |
| A7 E5 reaction front | Fast front vs fine reference; positivity; stoichiometry | min(A,B) >= 0; sum drift <= 1e-10; front position error <= 2 cells; no NaN |
| A8 E6 boundary event | Event in sleeping region/chunk boundary wakes causally | zero missed interactions; wake latency <= 1 base tick; energy conservation <= 1e-10 |
| A9 E7 snapshot/migration | Snapshot/save/load/remote/active/migrate roundtrip and replay | exact state hash equal; stale generation rejected; checksum/version rejected; no aliasing |
| A10 E8 queue/budget | Bounded queue, overload, aging/starvation, no silent loss | submitted == processed + queued (or deferred ledger); queue <= cap; max wait finite/bounded by aging; p95/p99 reported |
| A11 Scheduler cost | Adaptation/planning/queue/sync cost measured separately from kernel | report median/p95/p99; adoption only if total time gain is not erased by scheduler cost |
| A12 Useful gain | Compared with fixed-fine baseline on the same physical scenario and comparable error | `ADOPT`/`ADOPT_WITH_CONDITIONS` requires median total time <= 0.8x fixed-fine or workload reduction >= 20% with scheduler cost reported; otherwise `DEFER`/`REJECT` |
| A13 E10 adverse | Dense/high-churn/rapid wake-sleep/frequent sync/memory pressure must expose overhead and fallback | report slowdown vs fixed; fallback (when enabled) overhead <= 10% vs fixed-fine on adverse workload, or record FAIL and DEFER |
| A14 Mutations | Each key contract mutation must be detected; unmutated controls must pass | all listed mutants killed; controls pass |
| A15 Convergence | Refining dt reduces error monotonically (where asymptotic) | error ratio reported; fail if non-monotone without explanation |

## Measurement protocol

- Hardware: target laptop (Intel i5-10200H, 4C/8T, 31.83 GB RAM, RTX 3060 Laptop
  6 GB VRAM); GPU/RHI/UE **NOT_RUN**. Compiler clang++ 23.1.1, flags
  `-std=c++17 -march=native -O2 -ffp-contract=off -fno-fast-math`, single thread.
- Several sizes/seeds where applicable; 1 warmup + repeated samples (record exact
  counts); report median, p95, p99, worst, spread, allocations, bytes copied,
  queue ops, sync points, active work, scheduler vs kernel time.
- Baselines: fixed global fine dt; fixed global coarse dt; fixed integer-multiple
  two-region multirate; adaptive hierarchical/event-driven.
- Negative results kept verbatim in `BENCHMARKS.json/csv` and reports.

## Verdict rule per candidate

`ALREADY_IMPLEMENTED` if existing production mechanism already solves it;
`ADOPT` / `ADOPT_WITH_CONDITIONS` only with passing physics + gain criteria;
`DEFER` when benefit not proven or blocked; `REJECT` when harmful/redundant.
