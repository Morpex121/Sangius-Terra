# ACCEPTANCE — SPARSE-FIELD-FINAL-RD-1 (pre-registered)

Written before benchmark execution (2026-12-26). Criteria are fixed; after final
evidence a failure is recorded as FAIL/PARTIAL, never masked. All models are
**offline synthetic/surrogate prototypes** (`SYNTHETIC_REFERENCE` where a
production kernel cannot be extracted), not UE/Chaos/TerraLab runtime.

## Scope and units

- 2-D cell-centered finite-volume sparse tiled grid (`SparseField2D`) compared
  with dense SoA/AoS grids for explicit heat/enthalpy-phase/reaction fields;
  1-D adaptive 2:1 refinement prototype for conservative restriction/prolongation;
  2-D matrix-free elliptic solver (Jacobi, CG, geometric multigrid) for SPD
  Poisson/variable-coefficient/Neumann tests; prior time contracts (exact tick,
  remainder, pending flux, event queue, snapshot) reused from RD-1 commit
  `1ea59078` by small self-contained headers with provenance comments.
- Physical constants for phase surrogate: `Tm=273.15 K`, `Latent=350016 J/kg`,
  `CpSolid=2090`, `CpLiquid=4217` (catalog Water values; surrogate, not production
  MaterialProfile acceptance). Units SI where a physical model is used; grid
  spacing declared per scenario.
- Hardware: i5-10200H 4C/8T, 31.83 GB RAM, Windows 10; compiler clang++ 23.1.1,
  `-std=c++17 -O2 -march=native -ffp-contract=off -fno-fast-math`; single
  thread. GPU/VRAM/RHI/UE NOT_RUN; VRAM only byte estimates and clearly marked
  estimates elsewhere.

## Acceptance thresholds

| ID | Criterion | Threshold |
|---|---|---|
| S1 | Determinism/replay | same seed/workload/mode -> identical state hash; no NaN/Inf |
| S2 | Sparse-vs-dense numerical equivalence (same BC/initial/source/horizon/step) | relative L2 error <= 1e-10 and deterministic; exact conservation in both; if arithmetic order differs, tolerance applies (no false bitwise claim) |
| S3 | Conservative closed energy/mass/species including pending flux and external/sink ledger | relative error <= 1e-10; flux pair residual <= 1e-12 |
| S4 | Sparse memory/time gain & dense crossover | report bytes/cell, metadata overhead, active blocks; adoption requires >=20% memory or runtime gain at sparse fill; dense fallback when occupancy above threshold; adverse fallback overhead <=10% |
| S5 | Adaptive refinement/coarsening | constant field exact <=1e-14; mass/energy conservation <=1e-10 over repeated refine/coarsen; positivity maintained; nonlinear averaging closure error measured and not silently used |
| S6 | Elliptic SPD solver | CG only on SPD operator; relative residual <=1e-10; solution error checked, not only residual; manufactured-solution convergence order >=1.7 for 5-point Poisson; MG/preconditioned gain >=20% time/iterations vs Jacobi/CG reference for adoption; setup vs re-solve reported |
| S7 | Complex boundary/contrast/Neumann | contrast 1e-3..1e3 SPD residual <=1e-10 and flux balance; pure Neumann compatible RHS (zero mean) constant nullspace preserved; incompatible RHS rejected/detected; no CG on non-SPD (guard or mutation detected) |
| S8 | Joint fields/phase/snapshot/time | shared blocks independent lifetimes, dirty masks/generation no stale/alias; phase/enthalpy conservation <=1e-10; snapshot contains remainder, pending flux, event tail OR explicitly rejects unsupported snapshot; stale generation/alias/missing tail mutations detected |
| S9 | Remote sleeping event/wake/replay | event in sleeping remote block wakes causally; pending exchange conserved; snapshot/reload/replay (with pending events) exact hash; no lost event/pending/time |
| S10 | Solar/long-run/E11 accumulation | repeated refine/coarsen cycles: conservation <=1e-10, error vs fine reference <=2e-2 relative L2, no unbounded drift |
| S11 | E12 combined offline budget | bounded budget respected (no overrun without counted fallback), conservation/positivity, deterministic; explicitly offline surrogate not UE/TerraLab runtime |
| S12 | Mutations/controls | >=12 meaningful mutants (halo loss, sign, coarsening, coefficient, stale gen, alias, pending/event tail, nullspace, false residual convergence, memory cap, thrash, order, positivity) all detected; positive controls pass |
| S13 | Package integrity | one atomic commit, production `Game/Source` diff empty, package <=20 MB, manifest hashes verified on real bytes, self-check PASS |

## Verdict rule

`ALREADY_IMPLEMENTED` for existing production mechanisms; `ADOPT` /
`ADOPT_WITH_CONDITIONS` only with passing thresholds and >=20% target gain;
`DEFER` when benefit not proven/blocked; `REJECT` when harmful/redundant;
`READY_FOR_REVIEW` / `BLOCKED_REVIEW` for review status. Negative results kept
verbatim in `BENCHMARKS.json/csv`.
