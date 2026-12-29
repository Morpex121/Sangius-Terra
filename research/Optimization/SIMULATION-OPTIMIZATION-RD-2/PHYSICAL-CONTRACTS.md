# PHYSICAL-CONTRACTS — SIMULATION-OPTIMIZATION-RD-2

This RD changes **no** physics equations, parameters, tolerances, canon runes, caps,
or game rules. The only question is how neighbor candidates are enumerated and
reused. The contract is stricter than numerical closeness: the optimized prototype
must produce **bitwise-identical state** to the base-SHA WaterSph baseline replica.

## Contract list

| ID | Invariant | Baseline anchor | Verification in this package | Tolerance |
|---|---|---|---|---|
| PC-1 | Density support is directed: particle `i` receives `m_j * Poly6W(|x_i-x_j|, 2*r_j)` when `d < 2*r_j`; self term `m_i*Poly6W(0,2*r_i)` included | `WaterSphCore.cpp:263-278` `ComputeDensityPressure` | Golden brute vs baseline bitwise; static/dynamic parity; mutation `wrong_kernel_H` detected | **0 ULP** (exact float/double fields) |
| PC-2 | Pressure/viscosity pair support is union: `KINDA_SMALL_NUMBER < d < 2*max(r_i,r_j)`, each unordered pair contributes once at `i<j`, both accelerations updated | `WaterSphCore.cpp:300-366` `StepForces` | Golden brute vs baseline bitwise; mutations `drop_every_17th_pair`, `duplicate_density_pair`, `swapped_force_sign` detected | **0 ULP** |
| PC-3 | Deterministic ascending neighbor index order and per-target accumulation order are preserved | `FNeighborGrid::Row` sorts ascending; `StepForces` loops `i` ascending, `j` ascending, skips `j<=i` | All 10 static layouts + 9 dynamic scenarios bitwise parity; mutation `reverse_pair_order` detected | **0 ULP** |
| PC-4 | Density summation order per target `t`: contributions from `k<t` arrive in ascending `k`, then `k>t` in ascending `k` (same as baseline `Row(t)` ascending) | `ComputeDensityPressure` order | Symmetric half-pair accumulation proven order-equivalent and bitwise-tested | **0 ULP** |
| PC-5 | One grid build per unchanged `(count, Pos, RadiusCm)` state; invalidated on any particle mutation, add/remove, merge/split, radius change, wake/freeze, and force validation fallback | `FNeighborGrid` is rebuilt per call in baseline (`WaterSphNeighbors.h`) | C2/C3 parity across 9 dynamic multi-frame `Step` scenarios (3–10 frames each, CFL substeps 1-9/frame); mutation `radius_change_ignored`, `no_displacement_invalidation` detected | exact state equality |
| PC-6 | Verlet C3 candidate guarantee: at list build, include every pair with `d_b <= max(H_i,H_j) + 1.01*skin` (cell width `maxH + skin`, 27 cells). Reuse only while every particle displacement from its build reference is `<= 0.48*skin`. Then new separation `d >= d_b - 0.96*skin > max(H_i,H_j)` for omitted pairs, so no support pair can be missed. Extra retained pairs outside support are filtered using the exact baseline condition (density contributes +0, forces skip); they do not alter nonzero accumulation order | Derived from PC-1/2/3; `sph_verlet.hpp` | Mutation `too_small_skin_misses_new_support` and `no_displacement_invalidation` both detected (frames 1/1); bitwise parity on all dynamic scenarios including slow/fast drift | exact state equality |
| PC-7 | Full/fallback semantics: non-finite/zero-width/overflow-coordinate inputs route to the same all-sequential behavior as baseline (`Full`); no cache is kept for fallback if Probe fallback counters/traces must match | `FNeighborGrid::Build` returns false -> `Row` sequential | Prototype passes fallback-like tests in parity suite; production handoff requires fallback bypass of cache | exact |
| PC-8 | CFL substep count, gravity/signed-zero handling, boundary restitution/wake impact rule, energy integration and Caps are unchanged | `WaterSphCore.cpp` `CflSubstepCount`, `ResolveBoundary`, `Step` | Dynamic parity includes `Step` with CFL, boundary; gravity=0 signed-zero case should be routed through baseline trace path when Probe active (handoff) | **0 ULP** |
| PC-9 | No mass/energy/enthalpy/ledger change; there is no new state carried into save/load or hash `HashState()` | `WaterSphCore.h` `FVolume`, `HashState` | Prototype only adds runtime neighbor cache; final `HashState()` and `FirstStateDiff` identical to baseline in every tested run | exact |
| PC-10 | Existing automation tests are not weakened: Probe.Trace/Count/Pairs semantics (`Pairs[0]` directed density, `Pairs[1]` directed pressure, `Pairs[2]` half viscosity) stay baseline-ordered; `SubstepRebuild` build-count expectation is an instrumentation contract that must be updated explicitly with owner review if C2 changes build counts | `WaterSphNeighborTests.cpp`, `WaterPressureFormTests.cpp` | Handoff identifies `Pairs` and `Builds` assertions; integration requires golden-path routing for Probe.Count/Trace and explicit reviewed update for Builds | contract |

## Negative results (kept, not hidden)

- In dense layouts (all particles in one cell / same point), skin adds pair memory
  and build cost without reducing support-pair work: static `dense_128` speedup
  `0.927x`, `dense_512` `0.967x` for skin 0.25; C2 still wins `1.108x`/`1.116x`.
  C3 must therefore auto-disable/fallback to C2 when pair list exceeds a cap or
  when density is extreme.
- Larger skin is not always better: in pressure-driven/expanding water and fast
  drift, `skin=0.10` is equal or faster than `0.25/0.50`; in `pressure_N2048`
  `0.25` was marginally best (`6.484x` vs `6.346x`), a small tradeoff. Do not hardcode
  a single large skin; choose small skin or adaptive with hysteresis and
  rebuild-frequency telemetry.
- The optimized code is exact only when the retained state/pair order matches;
  dropping the final sort or using reverse loops breaks bitwise parity even where
  the physics would be numerically close. The contract is exact, so ordering is
  not an implementation detail.

## Physical acceptance criteria for integration

1. All existing `Game.Water.*` tests at base SHA keep the same pass/fail set, except
   an explicitly reviewed and documented update to `SubstepRebuild` build-count
   instrumentation (and only if the owner approves the new count semantics).
2. New parity tests run both baseline (`NeighborMode=0`) and optimized modes
   (`Mode=1` C2, `Mode=2` C3) over: `PairSetParity`, `BitwiseParity` (120 frames,
   merge/split/wake, gravity=0 signed zero), `DenseWorstCase`, `MutableInput`,
   `FrozenCells`, and variable radii/mixed tiers; `Same()` bitwise check passes
   every frame.
3. Known-red REST tests (`LakeSleepReturnsMass`, `SphLedgerThawLatticeStep`,
   `SphSleepFullPath`) remain known-red; no tolerance or criterion change.
4. UE benchmark evidence records `FrameCost`/`LayoutCost` NBR lines with the same
   Hash/Hits when probe count/trace mode routes to baseline; speedup is judged
   after parity, never instead of parity.

## What is NOT claimed

- No claim that the prototype is production-ready or UE-integrated.
- No claim of GPU/VRAM peak (NOT_RUN); only process working set of the offline
  harness was measured (`BENCHMARKS.json.meta.process_peak_working_set_bytes`).
- No claim that SPH physics defects (SPH-PRESSURE-SI-1, B1..B5, REST known-red)
  are fixed; optimization does not mask them.
