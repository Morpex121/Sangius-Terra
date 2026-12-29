# UE re-baseline commands (future separately authorized slot; NOT run in freeze gate)

Freeze verdict `AM_SPH_FROZEN_FOR_CENTRAL_INTEGRATION_WITH_OPEN_BLOCKERS`. Production SPH stepping
OFF. Current freeze gate: no UE/UBT/RHI/Monolith runs, no merge/push, no production edits.
Detailed port/re-baseline plan: candidate `UE-REBASELINE-PLAN.md` @ `37700454` (also copied logic
below). Do not rerun completed offline checks unless checking exact baseline; if rerun, write
outputs outside repo or new evidence paths, never overwrite frozen evidence.

## 1. Lease preflight (must precede heavy phase)

```powershell
# Read-only checks; do NOT kill foreign processes.
Get-Process | Where-Object { $_.ProcessName -match "UnrealEditor|LiveCoding|MSBuild|^cl$|dotnet" } |
  Select-Object ProcessName,Id,StartTime
git -C <integration-worktree> rev-parse HEAD; git -C <integration-worktree> status --short --branch
```
- Require clean integration worktree, no foreign active UnrealEditor/UnrealEditor-Cmd/
  LiveCodingConsole/active cl/MSBuild/dotnet compile or cook; if conflict, record `LEASE_BLOCKED`
  and stop heavy phase.
- Record hardware/RAM/disk/GPU and UE 5.8 toolchain; heavy runs only in granted exclusive slot.
- Frozen candidate baseline: approved `377004545ea54cff1089f810b3b72f3162b5c713`, evidence
  `309547a2caaa01a210ac3a8f41757da8e7ddf495`, SPEC sha256
  `975058c6bf45386e31ac59c577ba26de32186c2aae41f1aa732afb68b7afcf6a`.

## 2. Offline baseline (already passed at freeze; optional verification only)

```powershell
$g = "Game/docs/AM-SPH-PHYSICAL-CANDIDATE-1"
powershell -ExecutionPolicy Bypass -File "$g/tools/build_native.ps1" -BuildDir <temp> -LogPath <temp>/build.log
$tmp = "<temp>"
& "$tmp\candidate_tests.exe" --out "$tmp/native-tests.json"
& "$tmp\candidate_tests.exe" --emit-fixtures "$tmp/candidate-fixtures.json"
& "$tmp\research_runner.exe" --out "$tmp/rest-research.json"
python -B "$g/tools/oracle.py" --fixtures "$tmp/candidate-fixtures.json" --out "$tmp/oracle-parity.json"
python -B "$g/tools/spf_parity.py" --fixtures "$tmp/candidate-fixtures.json" --native-results "$tmp/native-tests.json" --out "$tmp/spf-parity.json"
python -B "$g/tools/legacy_cfl_compare.py" --out "$tmp/legacy-cfl-reproducer.json"
python -B "$g/tools/rest_research_compare.py" --rest-research "$tmp/rest-research.json" --out "$tmp/rest-research-comparison.json"
python -B "$g/tools/material_migration.py" --out "$tmp/material-migration.json"
python -B "$g/tools/wms_contract_check.py" --out "$tmp/wms-contract.json"
python -B "$g/tools/ars_contract_check.py" --out "$tmp/ars-contract.json"
python -B "$g/tools/sar_contract_check.py" --out "$tmp/sar-contract.json"
```
Expected: all exit 0; 9 native tests pass; oracle/SPF parity pass; contracts 14/14, 21/21, 19/19,
15/15; legacy CFL violator >1; REST candidate values ~0.95/1.02 m/s with gravity.

## 3. UE build + exact automation tests (only after slot grant)

```powershell
# In integration worktree (port candidate behind default-OFF flag first; production stepping stays OFF)
powershell -ExecutionPolicy Bypass -File tools\ue\build_ue.ps1
powershell -ExecutionPolicy Bypass -File tools\ue\build_ue.ps1 -Tests "Game.Water.Candidate.PolicyRefusals+Game.Water.Candidate.KernelEosParity+Game.Water.Candidate.ConservationMomentum+Game.Water.Candidate.DiscreteWork+Game.Water.Candidate.EnergyConvergence+Game.Water.Candidate.LocalCfl+Game.Water.Candidate.WorkBudgetRefusal+Game.Water.Candidate.Determinism+Game.Water.Candidate.TransitionsInvariants"
```
- Proposed new UE test names (must exist before run): `Game.Water.Candidate.{PolicyRefusals,
  KernelEosParity,ConservationMomentum,DiscreteWork,EnergyConvergence,LocalCfl,WorkBudgetRefusal,
  Determinism,TransitionsInvariants}` mapped to T1–T9/T11; T3 parity via oracle/SPF fixture compare.
- Legacy regression exact names: all SPH-energy/rest/coupling/neighbor/pending/search/caps/terrain
  lists from `AM-03-ENERGY-1.md`, `SPH-PRESSURE-SI-1.md`, `SPH-NEIGHBOR-2.md`,
  `PENDING-PROGRESS-1.md`, `PENDING-PROGRESS-1`; known-red baseline preserved:
  `Game.Terrain.LakeSleepReturnsMass`, `Game.Water.SphLedgerThawLatticeStep`,
  `Game.Water.SphSleepFullPath` (do not zero/damp/weaken).
- Evidence capture paths: `C:/Temp/ue-runs/build-<timestamp>.log`,
  `Game/Saved/Logs/Tests-<timestamp>.log`, `Game/Saved/Automation/run-<timestamp>/index.json`;
  compare `fullTestPath` set to historical baseline; record exit codes and environment.
- RHI/perf measurements only under separate RHI grant; NullRHI diagnostics not FPS/RHI evidence.

## 4. UE exit criteria (predeclared, no silent loosening)

1. Default-OFF candidate flag: legacy R0 suite matches historical baseline except declared known-red
   REST; no new red.
2. Candidate flag ON diagnostic: UE candidate tests match frozen candidate native/oracle values
   within predeclared cm/float conversion tolerance; C2 mid-step refusal atomic and state unchanged;
   local CFL ratios ≤0.8 start / ≤1.0 post; `CFL_WORK_EXHAUSTED` atomic; determinism hash stable.
3. Existing mixed-H tests deliberately re-baselined only with owner-approved expected refusal /
   uniform-only split (see `UE-REBASELINE-PLAN.md` §1); do not delete coverage.
4. Known-red REST stays expected red until separate OPT-R2 dissipation gate decision.
5. Production stepping remains OFF; no foreign edits; fresh independent review; owner acceptance
   separate.
