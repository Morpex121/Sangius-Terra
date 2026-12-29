# 00 · AM-SPH-INTEGRATION-PREFLIGHT-1 · Preflight

Date: 2026-12-18. Mandate: preparation-only preflight for Codex; production SPH stepping OFF.

## Repository / worktree facts

- Worktree: `C:/Users/Hasee/Desktop/projekt/Game` (main checkout, branch `master`), base HEAD
  `9058f15d63cf09731f010c7a13bc63494ad06069` (`auto: 2026-12-16 03:30:33`). No checkout/reset to
  historical SHAs; no merge/push; no foreign worktree touched.
- Dirty state at preflight (left untouched): tracked `Saved/Logs/MonolithCalls.jsonl` and 64 untracked
  foreign paths (`.orch/`, `.qwen/tmp/`, `Game/Plugins/Source`, root `docs/`, `TERRALAB-*.txt`,
  `opencode.json`, `tools/ue/tmp` family excluded by mandate). Our files live only under
  `Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/`; commits stage only that directory.
- Foreign active heavy processes observed at preflight and during session: `cl.exe`, `MSBuild.exe`,
  `dotnet.exe` (observed in the session shell; PIDs are not claimed to be stored in committed
  evidence). No exclusive UE/UBT/RHI/Monolith slot was granted for this session -> **LEASE_BLOCKED**
  for all UE runs.

## Historical evidence / ancestry (all are ancestors of base HEAD)

| Gate | Commit | State per water-gates.json / docs |
|---|---|---|
| AM-03-ENERGY-1 | `634e9c88` | pass (owner accepted, LOG-51, 48/48 run-20261214-164507) |
| SPH-NEIGHBOR-2 | `8f985624` | pass (owner accepted, 56/56 run-20261214-171656) |
| PENDING-PROGRESS-1 | `4becca28` | pass (owner accepted, 65/65 run-20261214-172909) |
| SPH-PRESSURE-FORM-1 | `24ac777e` | pass (owner accepted, LOG-52, 77/77 run-20261214-175225) |
| SPH-PRESSURE-SI-1 | `38ceba62` | **blocked** (93b7b037 SI units + LOG-52 scope only; 75/79 run-20261215-173338, 13/13 repeat run-20261215-173818) |
| AM-03B | `d294a83c`,`ec67b1d3` | blocked (diagnostic opt-in only) |

`git diff --name-only 38ceba62 HEAD -- <7 SPH source paths>` is empty: the SPH core/facade code at
base HEAD is byte-identical to the blocked SPH-PRESSURE-SI-1 tip. `SPH-PRESSURE-SI-1` therefore
remains BLOCKED on the base code; no later change resolved it.

Known-red REST tests recorded in `water-gates.json` / `SPH-PRESSURE-SI-1.md`:
`Game.Terrain.LakeSleepReturnsMass`, `Game.Water.SphLedgerThawLatticeStep`,
`Game.Water.SphSleepFullPath`.

## External direction pins (read-only)

- **SPF** `C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework`: HEAD
  `d737d47a310926d629fcc4bb116c65addcd1e052`; working tree dirty by another agent (104 dirty paths
  at Gate D audit, EM pack; external work continues) -> only committed blobs read via
  `git show HEAD:<path>` and an isolated `git archive` export in temp. SPH reference commits:
  `9d61d19` (pressure-energy reference), `09c25ba` (mixed-resolution), `b5b0c35` (uniform patch
  policy). SPF-SAR-2.1 contract pin `433341086bc3736dafd903958c085bda9c60a774` (tag
  `spf-sar-contract-v2.1`, resolves exact in SPF at audit).
- **SAR** `C:/Users/Hasee/Desktop/projekt/SangiusAdaptiveRuntime`: HEAD
  `20b3162ca1ce0ee64bca16523cc376f42d8fab24` (`main`, clean); contract-only, no runtime bridge/actuator.
- **WMS** worktree `Game-WMS-01C-R2` HEAD observed at Gate D audit `905aec26` (docs/evidence; external
  head moved during session; accepted core pin R2 `89026028328ef287a6b189b829c6162c6d2096b6`,
  candidate `ca098220` blocked).
- **ARS** worktree `Game-ARS-02` HEAD `7b42032c`; ARS-02 committed header; ARS-03..08 sources and
  `Game/docs/ars/ARS-INTEGRATION-READY/` are uncommitted working-tree files at observed HEAD; no
  runtime activation.
- **WGS** worktree `Game-WGS` HEAD observed at Gate D audit `4da50c0d` (readiness handoff, blocked;
  external head moved during session).

## Local evidence read

`AGENTS.md`, `Game/docs/CANON.md` §15 + LOG-50/51/52, `NEXT.md`, `STATUS.md`,
`ADAPTIVE-MATTER-REVIEW-20261213.md`, `AM-03A.md`, `AM-03B.md`, `AM-03-ENERGY-1.md`,
`PENDING-PROGRESS-1.md`, `SPH-PRESSURE-FORM-1.md`, `SPH-PRESSURE-SI-1.md/.csv`, `SPH-NEIGHBOR-2.md/.csv`,
`Runes/water-gates.json`, `Runes/WaterSphCore.{h,cpp}`, `WaterSphCoarsen.cpp`, `WaterSphNeighbors.h`,
`WaterIceMotion.cpp`, `RuneShallowWaterSubsystem.{h,cpp}`, `Terrain/StTerrainLake{Patch,Volume}.cpp`,
SPH test sources, SPF SPH docs/evidence (committed blobs), WMS/ARS/SAR integration handoff docs.

## Environment

Python `3.14.7`, NumPy `2.5.2`, jsonschema `4.26.0`; Windows x64, UE 5.8 project. Offline runs only;
no UE build, no UnrealEditor-Cmd automation, no Monolith, no RHI. All UE test evidence in this
package is historical only and explicitly labelled; fresh UE re-verification requires an owner-granted
exclusive slot.

## Status vocabulary used here

`OFFLINE_MODEL_ONLY` = independent Python mirror/harness run in this session (not UE binary).
`HISTORICAL_UE_EVIDENCE` = run from another commit/session, not re-run. `LEASE_BLOCKED` = UE run
deferred due to shared-machine conflict/no slot. `OWNER_DECISION_REQUIRED` = changing EOS, force
formulation, integrator/CFL, tolerances or production stepping needs an explicit owner decision.
