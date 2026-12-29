# REPORT — SPARSE-FIELD-FINAL-RD-1

Date: 2026-12-26. Master base `edf378e7f6949f5e3a51b5ea863ffaf34461367d`;
branch `terralab/sparse-field-final-rd-1`; sparse worktree
`C:/Users/Hasee/Desktop/projekt/Game-SparseFieldFinalRD1`; package
`Game/docs/R&D/SPARSE-FIELD-FINAL-RD-1/`. Production `Game/Source/Game` is
unchanged. This is the cycle's final package: unified handoff in
`FINAL-RD-INTEGRATION-HANDOFF.md`, Codex prompt in
`CODEX-INTEGRATION-PROMPT.txt`.

## Already existing (audit, not duplicated)

Production master has `RuneRoomSparseVoxel` (16³ room-fracture chunks, 32+32 MiB
budgets), SIM-LOAD (`SimLoadGovernor` ladder/hysteresis/p95/census,
`SimLoadShard` lab hook), `ZoneState/ZoneDisk` (SchemaVersion, FNV footer,
quarantine, copper-only AM-02), `WaterSphCore/Neighbors/Coarsen` (production
stepping OFF, SPH-PRESSURE-SI-1 BLOCKED, known-red REST3), thermal propagation/
enthalpy/contact, `RuneFieldChaos` point force callback, `FieldResolution`
coverage math with zero non-test callers, eight independent time domains, and
`RunePhysicsStepTime::FLedger` (no production callers). Prior RD-only packages:
ARS-02 `f7a0f533` frozen, WMS-01C-R2 `d46865db` integration BLOCKED, WGS
`4da50c0d` Python-only, SAR `20b3162`, SPF `f57118e`, MatterInteraction RD-1
`becf3ed7`, WorldSimulation RD-1 `f774594c`, Structural RD-1/2/Reference/
Remediation `f9d4885e/cd4ef790/61db3d35/0313e4eb` (G_f/affine FAIL,
crack growth BLOCKED), Water RD-3 `b51c5ea7`, SPH adaptive `1d30178d`.
Prior cycle packages verified: RD-2 `ab4f3497` (C1+C2/C3 ADOPT_WITH_CONDITIONS,
19 parity, 14 mutants, dense negative) and RD-1 `1ea59078e705505bae039c16026f05a441c04bf0`
(multirate/remainder/queue/snapshot; E3 energy FAIL, E2/E10 negatives, 18
mutants). No prior status is upgraded.

## Real improvements in this package (offline SYNTHETIC_REFERENCE)

- **Sparse tiled 2-D field** (`tools/sparse2d.hpp`): compact B×B blocks,
  occupancy, direct halo/face ownership, block sleep/coarse, pending conservative
  flux; dense SoA/AoS reference. Sparse-vs-dense error 0 (E2/E3/E4/E8/E12),
  max conservation `1.85e-14`, flux pair residual0. At 4/64 blocks: **3.50 vs
  16.07 B/cell (−78%)** and **2.97×** faster dense (1.009 vs2.977 ms); at full
  fill **0.197×** (dense faster); measured crossover 6.25%..25% fill; memory cap
  rejects8/active4; dense fallback after2 ticks overhead **3.25%** (12.000 vs
  11.622 ms) vs no-fallback 52.97 ms. SoA 2.502 vs AoS 2.748 ms (minor).
- **Adaptive 2:1 refinement** (`tools/adaptive1d.hpp`): conservative
  restriction/prolongation; E5 constant error0, conservation `3.46e-16`,
  positivity1.0003, 46 refine/6 coarsen; E11 conservation0, L2 `4.44e-3`,
  46 refine/14 coarsen, max content drift `0.0133`; nonlinear averaging closure
  diagnostic `0.1166` reported. **Negative:** adaptive is slower than fixed fine
  (0.723 vs0.174 ms E5; 1.366 ms E11) due refinement overhead.
- **Elliptic SPD solver** (`tools/elliptic.hpp`): matrix-free 5-point, Jacobi,
  CG, geometric MG V-cycle, MGPCG. E6 manufactured solution order **1.974**,
  residual ≤1e-10, solution error checked (`3.40e-4` at N=63). E7 contrast
  `1e-3..1e3` residual `5.08e-11`, error `3.07e-13`; Neumann variable-k residual
  `8.04e-11`, error `9.61e-10`, nullspace metric ~0; incompatible RHS/non-SPD
  rejected; false-residual mutation killed. **MGPCG** 8 vs15 iterations (−47%)
  but 1.67 vs0.94 ms wall (no time gain at N=63); MG standalone 2.28 ms; weighted
  Jacobi 5735 iter/117 ms (N=31).
- **Joint fields/phase/snapshot/time**: E8 conservation `1.54e-14`, min species
  `5.67e-12`, peak liquid `0.456 kg`, external200000 J, error0 vs dense. E9
  snapshot 4548 B includes tick/remainder/pending/event tail/version/generation/
  checksum; replay parity true, wake1/event1; missing pending/event tail/remainder
  and stale generation rejected (statuses 5/6/7/3). E12 offline combined:
  conservation `1.85e-14`, positivity `5.04e-13`, error0 vs dense, 25 events,
  snapshot33916 B, budget `92160/300000` updates — explicitly offline surrogate,
  not UE/TerraLab runtime.

## Negative results kept

Sparse dense-fill slowdown (0.197×; crossover 6.25–25%); adaptive1D slower than
fixed fine; MG iteration gain without wall-time gain; E3 energy FAIL/E2 adaptive
FAIL/E10 churn no-fallback/E8 aging overhead from RD-1 preserved; E12 sparse
prototype slower than dense (21.0 vs6.64 ms) despite exact state; SMS physics
blockers remain (E8/E12 are not SMS proof).

## Candidate verdicts

| Candidate | Provenance | Target on master | Verdict |
|---|---|---|---|
| Exact remainder via `FLedger` | RD-1 `1ea59078` / RD-Final bridge | `RunePhysicsWorldSubsystem.cpp`, `RunePhysicsComponent.cpp`, `RuneWindSubsystem.cpp`, `StTerrainLabGameMode.cpp`, `RunePhysicsStepTime.h` | **ADOPT_WITH_CONDITIONS** (minimal step 1) |
| SPH C1+C2 / C3 | RD-2 `ab4f3497` | `WaterSphNeighbors.h`, `WaterSphCore.*` | **ADOPT_WITH_CONDITIONS** (Mode default OFF; C3 cap/fallback) |
| Bounded queue/coalescing/generation/snapshot/event-tail | RD-1 + RD-Final | pattern for future ZoneDisk/WMS seam; no current queue target | **ADOPT_WITH_CONDITIONS** pattern / production **DEFER** |
| Multirate/sleep-wake | RD-1 | no production SPH stepping/field target | **ADOPT_WITH_CONDITIONS/DEFER** (no E3/E2/E10 failing modes) |
| Sparse tiled fields | RD-Final | no production general field target | **ADOPT_WITH_CONDITIONS/DEFER** |
| Adaptive 2:1 refinement | RD-Final | no AMR target; slower prototype | **DEFER** |
| Elliptic CG/Jacobi/MG | RD-Final | no elliptic target | **ADOPT_WITH_CONDITIONS** CG reference / **DEFER** production MG |
| Existing SIM-LOAD/ZoneDisk/Thermal/WaterSph | base `edf378e7` | existing | **ALREADY_IMPLEMENTED** |
| RefreshContacts/SimLoadGovernor p95/CVG | prior DEFER | existing/absent | **DEFER** (no new UE profile) |
| SMS continuum / GPU-RHI / new central manager | prior/absent | — | **REJECT/DEFER/NOT_RUN** |

## Unified handoff and order

`FINAL-RD-INTEGRATION-HANDOFF.md` gives provenance SHA, production target files/
symbols, dependencies/conflicts, review status, physical contracts, tests,
feature flags, rollback, cost/evidence, limitations. Order 0–7: (0) preflight
HEAD/disk/UE baseline/review; (1) exact remainder with `FLedger` preserving
DroppedSteps/backlog/reset policy; (2) SPH C1+C2 with parity flag, C3 cap/
fallback, no stepping enablement; (3) bounded queue/generation/snapshot/event
tail/pending only at a real target with WMS/ZoneDisk compatibility; (4)
conditional multirate/sleep-wake after UE profile; (5) sparse/adaptive/solver
only with passed Gate D/E and real integration point; (6) Matter/World/other
prior contracts by dependency, SMS continuum not to be integrated until physics
blockers (G_f/affine/crack growth) are fixed; (7) joint UE TerraLab validation
(Win64 Dev, RHI 6GB, save/load/replay, long run, degradation) — **NOT_RUN**.
`CODEX-INTEGRATION-PROMPT.txt` lists tasks, prohibitions and acceptance gates;
no requirement to land all in one commit. See handoff and `OPEN-BLOCKERS.json`
for "do not integrate" and open blockers.

## Artifacts/status

Artifacts: `REPORT-RU.md`, `REPORT.md`, `ALGORITHM-MATRIX.md`, `REFERENCE-MAP.md`,
`BASELINE.md`, `ACCEPTANCE.md`, `PHYSICAL-CONTRACTS.md`, `MUTATION-RESULTS.md`,
`OPEN-BLOCKERS.json`, `INTEGRATION-HANDOFF.md`, `FINAL-RD-INTEGRATION-HANDOFF.md`,
`CODEX-INTEGRATION-PROMPT.txt`, `BENCHMARKS.json/csv`, `manifest.json`, `tools/`,
`tests/test_package.py`. Commands in `BASELINE.md`/`REPRODUCE.md`; expected 58
results, 20/20 mutants, 18/18 controls, self-check PASS. Package commit SHA is
recorded by `git log -1` on `terralab/sparse-field-final-rd-1` and final answer;
base `edf378e7...`; production diff 0 files; one atomic package commit; package
and worktree sizes in manifest/final answer (within 20 MB).

**Status:** CPU RD **PASS_WITH_CONDITIONS_AND_RECORDED_NEGATIVES**; UE
integration **NOT_RUN**; GPU/RHI **NOT_RUN**; production readiness **PARTIAL**
(handoff only, production unchanged); independent review **BLOCKED_REVIEW**.
Unverified: UE/RHI/GPU/VRAM profile, real production targets for sparse/adaptive/
solver, full snapshot event-history, SMS physics, ARS/WMS/WGS/SAR/SPF runtime.
