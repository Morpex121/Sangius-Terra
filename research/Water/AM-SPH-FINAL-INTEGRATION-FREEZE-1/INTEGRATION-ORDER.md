# Integration order — frozen AM-SPH candidate

Verdict: `AM_SPH_FROZEN_FOR_CENTRAL_INTEGRATION_WITH_OPEN_BLOCKERS`. Frozen candidate
`37700454`; evidence `309547a2`; immutable SPEC sha256 `975058c6...`. No production stepping.

## Phase 0 — this freeze (done, docs-only)

- Read `CODEX-INTEGRATION-TASK.md`, `manifest.json`, `FROZEN-SPEC.json`, `SOURCE-MAP.md`,
  `DEPENDENCY-MAP.json`, `ACCEPTANCE-MATRIX.json`, `OPEN-BLOCKERS.md`, `REBASELINE-COMMANDS.md`,
  `ROLLBACK.md`; candidate evidence at `Game/docs/AM-SPH-PHYSICAL-CANDIDATE-1/` @37700454/309547a2.
- No heavy runs in this gate; no production edits; no merge/push; stop after freeze commit and wait
  for central integration.

## Phase 1 — Codex preflight for UE re-baseline (separate authorized gate)

1. Fork an integration worktree/branch from the accepted freeze/aсcepted candidate (do not work in
   the main `Game` worktree or foreign worktrees); record exact SHAs; verify tree clean.
2. Re-verify pins in `DEPENDENCY-MAP.json` read-only; note external heads may move; use frozen
   candidate artifacts as baseline; do not modify SPF/WMS/ARS/SAR repos.
3. Confirm owner grant/exclusive slot (no foreign UnrealEditor/UBT/cl/MSBuild/dotnet compile);
   if conflict, record `LEASE_BLOCKED` and stop heavy phase without killing processes.
4. Predeclare any UE test tolerance conversion (SI double candidate -> Game cm/float) and affected
   legacy test re-baseline list; no silent tolerance weakening.

## Phase 2 — UE port behind default-OFF flag (only after slot)

- Port candidate C1/C2/local CFL into `Runes/WaterSphCore.{h,cpp}` behind a default-OFF flag/param
  (`bUsePhysicalCandidate=false`); legacy R0 path must remain byte-identical by default.
- Keep C2 policy re-check per substep before post density/force/EOS publication; mid-step mixed
  closure must rollback atomically and return `MIXED_RESOLUTION_UNSUPPORTED` with conflicts.
- Keep local CFL limits, post-acoustic check, atomic `CFL_WORK_EXHAUSTED`; do not change EOS,
  integrator (explicit kick-drift Euler retained), viscosity/sleep, caps thresholds.
- Add UE tests `Game.Water.Candidate.*` per `REBASELINE-COMMANDS.md`; retain legacy tests according
  to owner-approved mapping; known-red REST tests remain expected red (no masking).

## Phase 3 — UE re-baseline evidence and review (separate slot)

- Build GameEditor, run exact candidate tests + full legacy SPH regression; capture logs/report
  paths; compare against frozen evidence; RHI/perf only under separate slot grant; no FPS claim
  from NullRHI.
- Fresh independent exact-pin review of UE evidence; owner acceptance separate; production
  stepping remains OFF until explicit separate owner decision.

## Phase 4 — separate contract/owner tracks (not this gate)

- Material catalog migration implementation (SPF catalog target authority approved; explicit
  versioned migration/provenance/receipts/historical replay) in Game Materials owner scope.
- WMS water provider, ARS visual port, SAR telemetry/budget: verify current candidate versions of
  all sides and ratify separately; no runtime bridge/actuator; SAR remains advisory-only.
- OPT-R2 physical dissipation + thermal ledger: future separate gate (approved direction only,
  implementation not started); must include UE re-baseline of known-red REST tests.
- Merge/split Uc jump: diagnostic report with `compensation=0` allowed; automatic transitions that
  violate energy invariants forbidden; any physical cutting/resolution law requires owner decision.

## Hard stops / escalation

- Fundamental model change beyond approved C1/C2 uniform-patch + local CFL -> stop, request owner
  decision; do not implement silently.
- Mixed-resolution interactions remain unsupported; do not expand scope.
- Any foreign conflict/lease conflict/ambiguous pin -> record blocker and stop that phase.
- No production stepping, no automatic actuator, no merge/push without explicit central/owner gate.
