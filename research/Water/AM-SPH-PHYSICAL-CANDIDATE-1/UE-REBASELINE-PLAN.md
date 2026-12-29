# Exact UE re-baseline plan (execution requires separate exclusive slot)

Status: **NOT_RUN / LEASE_BLOCKED**. No GameEditor build, automation, RHI or Monolith was run in
this gate. This plan is for Codex/owner after separate slot approval; production SPH stepping
remains OFF until explicit owner acceptance.

## 0. Preconditions and lease gate

1. Work in an isolated worktree/branch forked from the accepted candidate commit; never edit the
   main `Game` worktree/foreign worktrees. Record base/candidate SHA, `git status` clean.
2. **Exclusive slot**: verify no `UnrealEditor.exe`, `UnrealEditor-Cmd.exe`,
   `LiveCodingConsole.exe`, active `cl.exe`, `MSBuild`/`dotnet` compile or cook owned by another
   agent. Do not kill foreign processes; if conflict, record LEASE_BLOCKED and stop heavy step.
3. Record hardware/RAM/disk/GPU and exact UE 5.8 toolchain; heavy runs only inside the granted
   slot. Keep all logs under `C:/Temp/ue-runs/` and repo evidence paths; no binaries in git.
4. Predeclare the UE test matrix/tolerances before implementation (candidate `SPEC.json` SHA-256
   already frozen; any change is an explicit amendment with owner approval).

## 1. Port map candidate → Game (proposed, default-OFF)

| Candidate (`candidate/sph_candidate.*`, SI double) | Game location (cm/float today) | Port rule |
|---|---|---|
| `Poly6W/Poly6Grad`, Tait EOS, `SpecificInternalEnergy` | `Runes/WaterSphCore.{h,cpp}` | Keep exact math; candidate is SI double, Game stores cm/float. Port with explicit unit constants (no magic 1e-8/1e-2 paths); verify against SI oracle and existing D2 `100^5` chain. |
| C1 density `rho_i=m_iW(0,H_i)+Σm_jW(r_ij,max(H_i,H_j))` and C1 force `F_i=-Σm_i m_j(P_i/rho_i²+P_j/rho_j²)gradW(maxH)` | `ComputeDensityPressure`, `StepForces` | Add candidate path behind a default-OFF runtime flag/param (`bUsePhysicalCandidate=false`); legacy R0 path remains byte-identical by default until owner switches. Pair computed once with opposite sign. |
| C2 policy `MIXED_RESOLUTION_UNSUPPORTED`, `SEPARATE_RESOLUTIONS_NO_OVERLAP`, near-coincident/invalid/density-domain refusals | New guard before density/force/state publication in `ComputeDensityPressure`/`StepForces`/`Step`; facade result/refusal telemetry | Refusal must be atomic (no density/pressure/velocity/ledger change); expose explicit status/conflict list; no silent fallback/mixed physics. `SEPARATE` noninteracting classes allowed only at gap `d>=max(H)`. |
| Local CFL per-substep `H_min,c_max,v_max,a_max,nu`, safety 0.8, post acoustic check, work budget `CFL_WORK_EXHAUSTED` | `Step`, `CflSubstepCount`/new local loop | Keep explicit kick-drift Euler (integrator change NOT authorized). Recompute limits per substep; no fixed HMax/N-once; budget refusal does not change dt limits or silently complete. |
| Explicit transitions SPLIT/MERGE with resulting-config policy + M/P/L invariant + Uc/pressure report, compensation 0 | Candidate transition API; do not wire to automatic `CoarsenOnce`/`EnforceCaps`/sleep/wake | Production automatic coarsening remains legacy/disabled; mixed-neighbor coarsening must refuse until owner policy gate. No automatic adaptation. |
| REST/sleep/wake | `StepSleep`, facade `DrainSphOnFreeze`/`UndrainSphOnThaw` | Candidate v1 does NOT include sleep/coarsening/viscosity. Do not alter criteria/clamps; known-red REST tests stay expected red pending owner dissipation decision (REST-TOPOLOGY-RESEARCH.md). |

Known harness re-baseline implications (owner approval required before changing expected values;
**do not weaken asserts**):
- `Game.Water.PressureSI.Scenarios` uses mixed-resolution `Block(2,4,...)` (`E-mixed`, `E-world`)
  — C2 policy will intentionally return `MIXED_RESOLUTION_UNSUPPORTED`; split into uniform-only
  candidate cases + explicit mixed-refusal assertions rather than deleting coverage.
- `Game.Water.PressureForm.*` mixed-radius pair (`Pair(8)`) tests expect R0 force values; retain as
  legacy R0 regression or re-baseline to C1 with explicit owner-approved expectation change.
- `Game.Water.SphResolutionBoundaryContinuity` / any test relying on mixed-H interactions needs
  explicit refusal expectation under C2.
- `Game.Water.Sph*` uniform-lattice tests: expected C1 values change force/EOS numbers slightly;
  compare against candidate SI oracle via float-safe tolerance (predeclare, no silent relax).
- Known-red `Game.Terrain.LakeSleepReturnsMass`, `Game.Water.SphLedgerThawLatticeStep`,
  `Game.Water.SphSleepFullPath` remain expected red unless owner approves dissipation model.
- Legacy R0 path stays default; all existing historical tests must pass with candidate flag OFF
  (backward regression proof).

## 2. Proposed UE test matrix (exact names to add under WITH_DEV_AUTOMATION_TESTS)

`Game.Water.Candidate.PolicyRefusals` (T1 mixed/gap/boundary/invalid/near-coincident, state hash
unchanged), `.KernelEosParity` (T2/T3 vs SI oracle, density/pressure/force within float tolerance),
`.ConservationMomentum` (T4 mass exact, P/L drift thresholds), `.DiscreteWork` (T5 power residual/FD),
`.EnergyConvergence` (T6 dt ladder; retain explicit Euler first-order expectation or owner-approved
integrator decision), `.LocalCfl` (T7 start/post ratios, legacy reproducer retained as failing
legacy control), `.WorkBudgetRefusal` (atomic CFL_WORK_EXHAUSTED, budget equals CFL),
`.Determinism` (T8 bitwise/hash), `.TransitionsInvariants` (T9/T11 M/P/L, mixed-neighbor refusal,
moving merge refusal, compensation=0).

Heavy commands (only under slot; exact test names, no wildcard):
```powershell
powershell -ExecutionPolicy Bypass -File tools\ue\build_ue.ps1
powershell -ExecutionPolicy Bypass -File tools\ue\build_ue.ps1 -Tests "Game.Water.Candidate.PolicyRefusals+Game.Water.Candidate.KernelEosParity+Game.Water.Candidate.ConservationMomentum+Game.Water.Candidate.DiscreteWork+Game.Water.Candidate.EnergyConvergence+Game.Water.Candidate.LocalCfl+Game.Water.Candidate.WorkBudgetRefusal+Game.Water.Candidate.Determinism+Game.Water.Candidate.TransitionsInvariants"
# then legacy regression exact names from AM-03-ENERGY-1/SPH-PRESSURE-SI-1/PENDING-PROGRESS-1 lists
```
Record logs/report `C:/Temp/ue-runs/build-<timestamp>.log`, `Game/Saved/Logs/Tests-*.log`,
`Game/Saved/Automation/run-*/index.json`; compare fullTestPath set to historical baseline. RHI/perf
separate under slot (NullRHI diagnostics not FPS/RHI evidence); record stage us/hits/pair visits and
memory; no FPS claim from NullRHI.

## 3. UE acceptance criteria (predeclared; no silent loosening)

1. Candidate flag OFF: existing R0 legacy suite matches historical baseline except already-declared
   known-red REST; no new red.
2. Candidate flag ON (diagnostic only; stepping still OFF): T1–T9 UE tests match candidate native/
   oracle values within predeclared float tolerance; C2 refusal atomic; local CFL ratios satisfy
   0.8/1.0; budget refusal explicit; determinism hash stable.
3. Known-red REST remains red unless owner separately approves physical dissipation model and
   re-baselines expectations; artificial zeroing/damping/clamps forbidden.
4. No production stepping enabled until owner acceptance; no foreign worktree/save changes.
5. Fresh independent exact-pin review after UE evidence; final clean tree and candidate SHA frozen.

## 4. Rollback

- Keep candidate flag default OFF; disabling flag restores legacy R0 path byte-for-byte.
- Revert candidate branch/worktree changes atomically; no production save migration until material
  catalog contract is owner-approved; never auto-rollback WMS durable state over newer revision or
  resurrect tombstone.
