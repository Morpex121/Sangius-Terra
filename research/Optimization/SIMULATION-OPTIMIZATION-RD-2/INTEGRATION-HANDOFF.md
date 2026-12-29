# INTEGRATION-HANDOFF — SIMULATION-OPTIMIZATION-RD-2 (for Codex)

## Status

- Base: `edf378e7f6949f5e3a51b5ea863ffaf34461367d`; branch
  `terralab/simulation-optimization-rd-2`; package path
  `Game/docs/R&D/SIMULATION-OPTIMIZATION-RD-2/`.
- **Production source is untouched.** Prototypes are stand-alone under `tools/`
  (`sph_*.hpp`, `sph_opt_bench.cpp`, `sph_mutations.cpp`); offline evidence is
  `PASS`, UE/UBT/RHI/GPU are `NOT_RUN`.
- Do not call this production-ready. Integrate behind a flag only after owner
  approval of the protected-zone rule (`NEXT.md` currently says preserve SPH
  neighbor search/CFL/REST while production stepping is OFF/blocked).

## Target files, symbols and dependencies

1. `Game/Source/Game/Runes/WaterSphNeighbors.h`
   - Keep existing `WaterSph::FNeighborGrid` (`Build`, `Row`, `PressureRow`) as the
     golden baseline path (and for `WITH_DEV_AUTOMATION_TESTS` Probe.Trace/Count
     parity, see below).
   - Add an optimized grid (reference algorithm in `tools/sph_csr.hpp::CsrGrid` and
     `tools/sph_verlet.hpp::VerletCore`):
     * one sorted candidate row per occupied cell, stored in CSR arrays
       (`RowOffset`, `RowItems`, `RowSequential`, `RowOfParticle`) with persistent
       reusable buffers;
     * a half-pair list (`i<j`) in lexicographic `(i,j)` order for pressure/viscosity
       and symmetric density accumulation;
     * optional Verlet skin list with displacement/radius/count invalidation.
2. `Game/Source/Game/Runes/WaterSphCore.h` / `WaterSphCore.cpp`
   - `FCore::ComputeDensityPressure()` and `FCore::StepForces(float DtS)` consume the
     optimized grid through a private cache owned by `FCore`.
   - Cache key: particle count + exact `Pos` and `RadiusCm` of every particle
     (plus force validation `DensityKgM3>0 && IsFinite(PressurePa)`); no pointer
     or mutable `TArray&` retained (same discipline as existing `FSearchState`).
   - Do not cache fallback/Full grids (`Fallbacks`, coordinate fallback tests); route
     invalid/zero-width/NaN cases through the existing baseline path.
   - `FCore::Step` ordering must remain exactly: density pass -> CFL substeps
     (`StepForces`, `ResolveBoundary`, density between substeps) -> `StepSleep`.
3. `Game/Source/Game/Runes/WaterSphNeighborCost.cpp` / `WaterSphNeighborTests.cpp`
   - Reuse existing `LayoutCost` / `FrameCost` as acceptance benchmarks, and add
     mode-matrix parity coverage. No physics gate thresholds changed.
4. `Game/Source/Game/Runes/RuneShallowWaterSubsystem.*`, `RunePhysicsWorldSubsystem.*`,
   `World/SimLoadGovernor.*`: **no changes required** for C1/C2/C3. Do not wire
   SimLoadShard or a new manager as part of this handoff.

## Feature flags (recommended)

- Add a bounded enum/int in `FCoreParams` (pure math, no UObject/UWorld needed):
  - `NeighborMode = 0` baseline (default for first integration, exact parity);
  - `NeighborMode = 1` C2 CSR single-build + symmetric half-pair exact (recommended
    first on-switch);
  - `NeighborMode = 2` C2 + Verlet skin (e.g. `SkinFactor = 0.10 * maxH`) with
    runtime guards.
- Optional console/test override can live in existing cost tests; do not add a
  global singleton or central subsystem.
- C3 runtime guards (must be implemented before enabling Mode 2):
  - memory cap: if pair list entries would exceed a fixed cap (proposal:
    `MaxPairListEntries = 1,048,576` ~8 MB at 8 bytes/pair; or relative cap vs
    `HardParticleLimit=4096`), fall back to C2 for that rebuild and disable C3 for
    the next N rebuilds;
  - thrash guard: if rebuilds inside a rolling window exceed e.g. 50% of calls,
    increase skin one step or fall back to C2 with hysteresis;
  - dense guard: if max cell occupancy / pair count exceeds budget, use C2;
  - invalidate on count change, radius change, non-finite, Full fallback, wake/merge/split.
- Rollback: set `NeighborMode=0` (or revert the single enum branch); delete cache
  members; no serialized data, save/load schema, gate JSON, or physics parameter
  changes are involved.

## Existing test contracts that need explicit care

1. `WaterSphNeighborTests.cpp::Pairs()` (line ~70) and
   `WaterPressureFormTests.cpp::NeighborCoverage()` (line ~188) compare
   `FNeighborProbe::Pairs[0..2]` in **baseline directed order** (`Pairs[0]`
   `i*4096+j` for every directed density hit, `Pairs[1]` directed pressure hits,
   `Pairs[2]` `j>i` viscosity hits). Recommended: when `Probe.Count` or
   `Probe.Trace` is true route to the baseline ordered loop (test/diagnostic only);
   production path uses optimized loops. Never change expected pair sets.
2. `WaterSphNeighborTests.cpp::SubstepRebuild` (lines ~140-149) asserts
   `A.Probe.Builds == 2*(I+1)` and `8 + 2*A.LastSubstepCount()`: with C1/C2 the
   density pass and force pass at the same state share one physical build. This is
   an instrumentation expectation, not a physics tolerance. Either:
   - keep `Probe.Builds` as a logical `EnsureGrid` call counter and add a separate
     `PhysicalBuilds` flag for assertions; or
   - update the test expectation to the new physical count with explicit owner
     + Codex review (do not silently relax `Same(A,B)` bitwise assertion).
   The mutation work shows missing rebuilds are caught by hashes, not by counts.
3. `WaterSphNeighborTests.cpp::PairSetParity` asserts `Far.Probe.Fallbacks==2` and
   `Zero.Probe.Fallbacks==1`; bypassing the cache on fallback preserves these.
4. Existing known-red REST tests and `SPH-PRESSURE-SI-1` remain unchanged; do not
   "fix" them by touching neighbor/CFL formulas.

## Required new UE tests (negative + parity)

- Add a `NeighborMode` matrix wrapper to existing parity tests (Mode 0 vs 1 vs 2
  must be bitwise `Same()` every frame): variable radii, mixed tiers/metadata,
  signed-zero gravity (`GravityCmS2=0`), 120-frame `BitwiseParity` with merge/split/
  wake, `DenseWorstCase` (512 coincident; note DenseWorstCase is full fallback path,
  must stay O(N²) and exact), `MutableInput` (direct `GetParticlesMutable` edit),
  `FrozenCells`, and radius-change scenario.
- Negative/mutation tests in UE (or run the existing offline mutant harness as
  evidence): drop pair, duplicate pair, wrong kernel H, reverse pair order, swapped
  force sign, omit self density, no radius invalidation, no displacement
  invalidation, too-small skin. Expected: each detects mismatch, controls pass.
- Performance acceptance (record both before/after, same seed/run-id):
  `Game.Water.SphNeighbor.FrameCost` and `LayoutCost` NBR lines, plus
  `Water.Neighbor.PressureSI.TickCost` unchanged within noise (physics path not
  touched); on target RTX 3060 Laptop baseline p95 frame budget remains 33.3 ms.

## Order of integration

1. Freeze this package files (manifest hashes); do not touch production source in
   the RD session.
2. Add UE parity tests + `NeighborMode` enum default 0; build `GameEditor` via
   `powershell -ExecutionPolicy Bypass -File tools/ue/build_ue.ps1`.
3. Run exact tests via `tools/ue/build_ue.ps1 -Tests "Game.Water.SphNeighbor.PairSetParity+..."`;
   record run-id/log path. Confirm baseline Mode 0 unchanged pass set.
4. Implement Mode 1 (C2): CSR cell rows + symmetric half pairs; keep baseline path
   for Probe.Trace/Count and fallback; run full `Game.Water.*` + known-red baseline.
5. Add Mode 2 (C3) behind flag with caps/guards; run bitwise matrix + mutation
   scenarios in UE; benchmark FrameCost/LayoutCost at N=128,512,2048,4096,
   uniform/cluster/variable/dense.
6. Only then consider default Mode 1 (and later Mode 2) after owner acceptance;
   update gate evidence files only through their normal gate process.
7. Optional next seam (separate session, needs UE profile): `RefreshContacts`
   stamp dedup (replace `TSet<uint64> Seen` with per-A stamp vector; precompute
   Lo/Hi once); not part of this handoff's active change. Also `SimLoadGovernor`
   scratch p95 reuse (DEFER).

## Acceptance criteria / rollback

- Bitwise parity: 100% of matrix cases, every compared frame, zero tolerance.
- Physical contracts unchanged: no parameter/canon/ledger/save changes; existing
  known-red set unchanged.
- Performance (offline prototype evidence; UE must confirm): C2 single-call
  uniform/variable 512/2048/4096 1.4-1.6x, multi-step 2.0-5.2x; C3 skin 0.10
  additional up to ~1.5x on kinematic slow; never regress dense beyond C2.
- Memory: C2 ≤ baseline probe bytes order; C3 pair list capped and monitored
  (`FNeighborProbe::Bytes` should include pair list bytes).
- Rollback: one enum switch to Mode 0 restores original `FNeighborGrid` exactly;
  remove cache/optimized class if owner rejects.

## Ownership / blockers

- `Runes/*` is conditionally open per project rule, but `NEXT.md` currently says
  preserve neighbor search and SPH stepping is BLOCKED/OFF; Codex/owner must decide
  whether this lands as diagnostic flag default-off or waits for SPH unfreeze.
- Independent review: **BLOCKED_REVIEW** (not available in this session).
