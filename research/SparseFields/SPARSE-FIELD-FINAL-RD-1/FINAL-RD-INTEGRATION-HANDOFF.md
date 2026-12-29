# FINAL-RD-INTEGRATION-HANDOFF — Adaptive Matter / TerraLab R&D cycle

**Scope:** unified handoff for Codex over the completed cycle (SPH optimization,
adaptive time, sparse fields/adaptive resolution/solvers, plus prior structural/
matter/world/RD packages). This is a **handoff and evidence index**, not an
integration permission. Production `Game/Source/Game` on base
`edf378e7f6949f5e3a51b5ea863ffaf34461367d` was not modified by this package.
No merge/push. No new R&D packages are requested for remaining questions; keep
them in `OPEN-BLOCKERS.json`/backlog.

## 1. Provenance and review status

| Package | Provenance commit / path | Review / integration status |
|---|---|---|
| SPARSE-FIELD-FINAL-RD-1 (this) | branch `terralab/sparse-field-final-rd-1`; package `Game/docs/R&D/SPARSE-FIELD-FINAL-RD-1/` (atomic commit SHA in final report/git log) | CPU RD PASS_WITH_CONDITIONS; UE/GPU NOT_RUN; production PARTIAL; review BLOCKED_REVIEW |
| SIMULATION-OPTIMIZATION-RD-2 | `ab4f3497`; `Game-SimulationOptimizationRD2/Game/docs/R&D/SIMULATION-OPTIMIZATION-RD-2/` | CPU RD PASS; UE/GPU NOT_RUN; independent review BLOCKED_REVIEW; C1+C2/C3 ADOPT_WITH_CONDITIONS |
| ADAPTIVE-TIME-CROSS-SYSTEM-RD-1 | `1ea59078e705505bae039c16026f05a441c04bf0`; `Game-AdaptiveTimeRD1/Game/docs/R&D/ADAPTIVE-TIME-CROSS-SYSTEM-RD-1/` | CPU RD PASS with recorded negatives; UE/GPU NOT_RUN; review BLOCKED_REVIEW |
| MatterInteraction RD-1 | `becf3ed7`; `Game-MatterInteraction-RD-1/...` | RD_ONLY offline (10/10 tests, 8/8 mutants, active chunk work -27.06x); DEFER production |
| WorldSimulation RD-1 | `f774594c`; `Game-WorldSimulation-RD1/...` | RD_ONLY offline (33/33, 11/11 mutants; 4 steps vs604800); DEFER production |
| Structural Matter RD-1/RD-2/Reference/Remediation | `f9d4885e`, `cd4ef790`, `61db3d35`, `0313e4eb` | Physics FAIL retained: G_f spread 12.8-50%, affine 14.7% fail; adaptive crack growth BLOCKED; DO NOT integrate SMS continuum |
| ARS-02 | `f7a0f533` | RD_ONLY/frozen; visual residency only; no physics actuator |
| WMS-01C-R2 | `d46865db` | RD_ONLY core/local tests; integration BLOCKED; no new WMS |
| WGS | `4da50c0d` | RD_ONLY Python reference; not runtime |
| SAR / SPF | SAR `20b3162`; SPF `f57118e` (observed 2026-12-26) | Standalone contracts/prototypes; not linked; schema/owner pending |
| Water RD-3 / SPH adaptive RD-1 | `b51c5ea7` / `1d30178d` | RD_ONLY offline proxy; SPH physics blockers remain; production SPH stepping OFF |

All prior packages remain unmerged from master unless owner/Codex explicitly
integrates a gated step below. Prior statuses are **not upgraded** by this
package; independent review is BLOCKED_REVIEW for all.

## 2. Candidate table (source-bound, evidence-bound)

| Candidate | Provenance SHA | Production target (current base) | Status | Contract / evidence | Required tests before any adoption |
|---|---|---|---|---|---|
| Exact time remainder in existing accumulators via `RunePhysicsStepTime::FLedger` | RD-1 `1ea59078`; RD-Final reference `TemporalClock`/time bridge | `Runes/RunePhysicsWorldSubsystem.cpp` `FixedAccumulator`, `RadiationElapsed`; `Runes/RunePhysicsComponent.cpp` `MediumThermalAccum`; `Runes/RuneWindSubsystem.cpp` `FireSpreadAccumulator`; `Terrain/StTerrainLabGameMode.cpp` `FocusAccumulatorSeconds`; reuse `RunePhysicsStepTime.h` `FLedger` | **ADOPT_WITH_CONDITIONS** (minimal handoff candidate; production untouched) | RD-1 TemporalClock: 60x1/60 s frames no loss vs 0.04 s loss mutation; `DroppedSteps`/backlog policy must remain explicit (do not silently undo overload policy) | `Game.Runes.Physics.StepTime.ExactPartition`, `TimeRatePairClock`, `Game.Runes.SimLod*`, `Game.SimLoad.Gov*` (12), existing terrain/lake support tests, fixed-schedule determinism hashes; new unit test for remainder; keep overload counters |
| SPH C1+C2 CSR cell rows + symmetric half-pairs | RD-2 `ab4f3497` | `Runes/WaterSphNeighbors.h` (`FNeighborGrid`), `Runes/WaterSphCore.h/.cpp` (`ComputeDensityPressure`, `StepForces`), `Runes/WaterSphNeighborCost.cpp`, `WaterSphNeighborTests.cpp` | **ADOPT_WITH_CONDITIONS** (flag default OFF; owner/Codex gate) | RD-2 bitwise parity 19/19, 14/14 mutants; single-call 1.4-2.7x, multi-step 2.0-5.2x offline; Probe.Trace/Count baseline routing required; `SubstepRebuild` build-count expectation needs explicit reviewed decision | Build `GameEditor`; exact `Game.Water.SphNeighbor.*` + `Game.Water.*` matrix; keep known-red baseline zero NEW; no production SPH stepping auto-enable |
| SPH C3 Verlet skin | RD-2 `ab4f3497` | Same `WaterSphNeighbors.h/Core` behind flag | **ADOPT_WITH_CONDITIONS** (pair-list memory cap ~1M entries/~8 MB, dense fallback to C2, thrash guard; default Mode 1 first) | RD-2 parity 19/19; dense negative 0.93x/0.97x; 14/14 mutants; cap/auto-disable policy in RD-2 handoff | Mode 0/1/2 bitwise matrix, dense worst case, radius-change, UE benchmark FrameCost/LayoutCost; no SPH stepping change |
| Bounded event queue + additive coalescing + generation/snapshot/event-tail/pending | RD-1 `1ea59078`; RD-Final `sparse_snapshot.hpp`/E9/E12 | Pattern for future seams; existing `World/ZoneDisk.cpp` version/checksum/Footer/quarantine and WMS contract; no current production queue target | **ADOPT_WITH_CONDITIONS** (pattern/prototype); production **DEFER** | E8 coalescing residual0, cap32/deferred598/dropped0, aging bg wait156→60 but 2.9x queue overhead; E9 snapshot4548 B rejects missing pending/tail/remainder/stale; E12 33916 B offline; no processed-history serialization (limitation) | Add event-tail serialization+version bump+generation tests; WMS/ZoneDisk compatibility; no new central manager; UE tests if target added |
| Conditional multirate fixed integer multiple | RD-1 `1ea59078`; RD-Final sparse time bridge | No production SPH stepping; only after owner unfreezes a real field/time seam | **ADOPT_WITH_CONDITIONS / DEFER production** | RD-1 E2 multirate_1_4 1.268x, conservation4.7e-16, accuracy pass; E4 matching; fixed multirate exact | UE profile, integration flag, no production SPH stepping, compare dense/direct |
| Adaptive sleep/wake + hysteresis + fallback | RD-1 `1ea59078`; RD-Final `controllers`/E12 | No generic production target; WaterSph REST blocked; SIM-LOAD already has hysteresis | **ADOPT_WITH_CONDITIONS** only with fallback/controller-cost budget; **DEFER** universal auto adaptation | RD-1 E1 3.18x, E4 1.25x, E5 1.42x, E6 1.23x, E9 1.05x; negatives E2 adaptive 0.984x, E10 churn 1.13x slower, fallback overhead3.25% (<10% final batch); E3 energy FAIL preserved | UE profile + real target + tests; do not apply E3 energy/E2/E10 failing modes |
| Sparse tiled fields (compact blocks/occupancy/halos/sleeping/pending) | RD-Final package | No production general field grid; `RuneRoomSparseVoxel` is different fracture target; `FieldResolution` unwired; `RuneFieldChaos` point callback | **ADOPT_WITH_CONDITIONS / DEFER** (no target) | Sparse low-fill 3.5 vs16.07 B/cell, 2.97x at4/64 fill; crossover >6-25% fill; full sparse 0.197x dense; E2/E3/E4/E8/E12 sparse-dense error0; conservation<=1.85e-14; cap rejects8/active4; mutation20/20 | Create no new manager; if real target appears, implement dense fallback/hysteresis, halo/boundary tests, profile UE; otherwise keep prototype |
| Adaptive 2:1 refinement/coarsening | RD-Final `adaptive1d` | No production AMR target | **DEFER speed/production** (invariants pass) | E5 constant0, conservation3.46e-16, positivity; E11 conservation0, L2 4.44e-3, 46 refine/14 coarsen; adaptive slower than fixed fine; nonlinear closure0.1166 warning; mutants detected | No production integration; retain as verified conservative reference/backlog |
| Elliptic solver CG/Jacobi/MG/MGPCG | RD-Final `elliptic` | No production elliptic grid solver target | **ADOPT_WITH_CONDITIONS (CG reference) / DEFER production** | E6 order1.974, residual<=1e-10, solution error3.4e-4; E7 contrast residual5.08e-11/error3.07e-13; Neumann residual8.04e-11/error9.61e-10; incompatible/non-SPD rejected; MGPCG 8 vs15 iter(-47%) but1.67 vs0.94 ms (no wall gain); MG standalone2.28 ms; false residual/nullspace/coeff mutants killed | Add real target/profile first; respect SPD guard and Neumann compatibility; do not claim universal multigrid speedup |
| SIM-LOAD / SimLoadShard / ZoneState/ZoneDisk / ThermalPropagation / WaterSph existing | base `edf378e7` | Existing master subsystems | **ALREADY_IMPLEMENTED** | SIM-LOAD 12/12 Gov, Shard tests; ZoneDisk checksum/version/quarantine copper-only AM-02; Thermal enthalpy/contact FI1-3; WaterSph core tests (stepping OFF) | No rewrite; keep existing gates; only separate gated delta above |
| RefreshContacts stamp-dedup / SimLoadGovernor p95 scratch / MatterInteraction CVG production | prior RD-2/RD-1; MatterInteraction `becf3ed7` | Runes/RunePhysicsWorldSubsystem.cpp; World/SimLoadGovernor.cpp; no CVG target | **DEFER** | No new UE profile/bottleneck proof in RD-1/RD-Final; R3A p95 ~199 ms at182 bodies is prior evidence only | Revisit only after target-laptop profile; no speculative micro-opt |
| SMS continuum / structural adaptive solver | Structural packages above | Production cut path `Runes/SliceGeometry.*`/`SliceField.*`; no SMS solver | **REJECT/DEFER until physics gates pass** | G_f spread 12.8-50% FAIL, affine 14.7% fail, crack growth BLOCKED; E8/E12 surrogates NOT SMS | Do not integrate; do not treat surrogate as evidence; keep SLICE |
| GPU/RHI/sparse residency/matrix-free FMM/AMR library integrations | RD-Final screening only | none | **NOT_RUN / DEFER** | No GPU run; VRAM estimates only; NanoVDB/OpenVDB/PETSc/HYPRE not dependencies; target 6GB VRAM unmeasured | No GPU code; only estimate bytes; require real RHI/GPU run before any claim |
| New central time/field manager or parallel architecture | none | none | **REJECT** | Existing owners (SIM-LOAD, WaterSph, ZoneState, ThermalPropagation, RuneFieldChaos, GameTime, physics subsystem) + local contracts sufficient; mandate forbids parallel engine | Do not create |

## 3. Integration order (current-code aware; permission NOT implied)

**0. Preflight gate** — Codex/orchestrator checks current HEAD, branch/worktree
ownership, free disk, production `Game/Source` diff baseline, UE build/test
baseline, and independent review availability. If HEAD moved from
`edf378e7`, re-pin symbols/packages and re-evaluate conflicts before touching
anything. Do not merge/push; no UE/UBT/GPU without an agreed lease/resources.
Review status starts BLOCKED_REVIEW; do not mark PASS from self-check.

**1. Exact remainder in existing accumulators** (minimal, low-risk candidate) —
owner approves protected Runes/World/Terrain files. Reuse
`RunePhysicsStepTime::FLedger`; preserve `DroppedSteps`/backlog overload policy
and intentional reset semantics (do not silently cancel overload policy).
Targets/symbols in table row 1. Tests: `Game.Runes.Physics.StepTime.ExactPartition`,
`TimeRatePairClock`, SimLod/Gov/terrain tests, new remainder unit test,
determinism hashes. Flag/rollback: behavior delta behind owner-approved small
change or config; revert arithmetic to rollback. No serialization change.

**2. SPH C1+C2 with bitwise parity and flag; C3 only with cap/fallback** —
owner decides landing behind `NeighborMode=0` default. Keep baseline golden
path for Probe.Trace/Count and explicit reviewed build-count decision; add UE
parity matrix; no production SPH stepping enabled automatically; run exact
`Game.Water.*` and known-red baseline zero NEW. C3 cap ~1,048,576 pair entries
(~8 MB), dense/thrash fallback; rollback one flag to Mode 0. See RD-2
`INTEGRATION-HANDOFF.md` for exact symbols/Probe/SubstepRebuild notes.

**3. Bounded queue, generation/snapshot, event tail, pending; WMS/ZoneDisk
compatibility** — only if a real production target is approved. Add pending
event-tail serialization + version bump + generation checks to existing
`ZoneDisk`/`ZoneSaveGame`/WMS contract rather than new manager; keep existing
Footer/FNV/SchemaVersion behavior; tests for missing pending/tail/remainder,
stale generation, alias, version/checksum, no silent loss, bounded cap/aging;
rollback feature flag and schema version guard.

**4. Conditional multirate and sleep/wake after UE profile** — pilot only in
owner-approved subsystem behind default-off flag; honor passing RD-1 regimes
(exact ticks/remainder/pending/wake/chunk boundaries; E1/E4/E5/E6/E9 passing
gains) and **do not adopt** E3 wave energy FAIL, E2 adaptive small-N negative,
E10 churn without fallback, or E8 aging overhead blindly. Require
target-laptop profile and fallback ≤10% adverse. Rollback one flag; no
serialized state change without snapshot version bump.

**5. Sparse fields / adaptive resolution / solver candidates only if Gate D/E
passed and real integration point exists** — currently no production target on
master beyond room voxel (different purpose); if future field target approved,
start with low-fill sparse tiled blocks + dense fallback/hysteresis, conservative
adaptive 1D/2D refinement with closure check, CG SPD+error reference before MG;
do not add OpenVDB/NanoVDB/PETSc/HYPRE dependency or new manager; GPU/RHI stays
NOT_RUN until real run. All prototypes remain in package until then.

**6. Matter Interaction / World Simulation and other previously accepted
contracts by dependency** — prior offline packages remain RD_ONLY/DEFER;
integrate only owner-approved contracts in dependency order (SIM-LOAD/thermal/
ZoneDisk existing first; event-driven CVG/WorldSim/CVG only after production
seam/profile). **SMS continuum NOT to be integrated until fracture/affine/
thermal physics blockers are resolved** (G_f spread 12.8-50%, affine 14.7%,
hybrid crack growth BLOCKED); surrogate E8/E12 phase/chem is not SMS evidence.

**7. Joint UE validation TerraLab** — Win64 Dev build; full automation baseline;
real RHI profile on RTX 3060 6GB (p50/p95/p99, frame budget, VRAM peak), save/
load/reset/replay, long run, combined processes, overload degradation, no new
known-red; **all of this is NOT_RUN in this cycle** and must not be reported as
done. Only after this gate can production readiness be reconsidered; independent
review of exact SHA is still required.

## 4. What NOT to integrate

- New central manager/scheduler/parallel engine; new field/AMR/solver subsystem
  without a real target; OpenVDB/NanoVDB/PETSc/HYPRE/AMReX dependency or copied
  GPL/LGPL code; GPU/RHI residency code from estimates.
- Production SPH stepping/CFL/EOS/REST/neighbor physics changes; E3 wave energy
  claim; E2 adaptive small-N controller; E10 churn without fallback.
- SMS continuum or any surrogate E8/E12 damage/phase/chem as SMS proof; changes
  to 44-rune canon, magic equations, pair/triple exceptions; SLICE/FieldResolution
  math rewrites; existing gate/test criterion weakening.
- RefreshContacts/SimLoadGovernor/MatterInteraction CVG speculative optimization
  without UE profile; ARS/WMS/SAR/SPF replacements; automatic fallback without
  occupancy/memory policy; WGS runtime adoption.

## 5. Open blockers / remaining backlog (no new RD packages)

- UE/UBT/editor/RHI/GPU profiling and Win64 validation NOT_RUN; BLOCKED_REVIEW.
- Production absence of sparse-field/adaptive/elliptic targets; sparse dense-fill
  overhead and fallback threshold; adaptive 1D speed overhead; MG wall-time in
  small 2-D; E3 energy FAIL; E2/E10 negatives; E8 aging overhead; snapshot
  event-history limitation.
- Production physics blockers: SPH stepping OFF/SPH-PRESSURE-SI-1 BLOCKED/REST
  known-red 3; SMS G_f/affine/crack growth; WMS integration BLOCKED; ARS frozen;
  WGS/SAR/SPF unlinked; WATER_PROFILE_OPEN; SIMLOAD-RHI/lake contact blocked.
- Keep all remaining questions in backlog; do not create another R&D package for
  completeness.
