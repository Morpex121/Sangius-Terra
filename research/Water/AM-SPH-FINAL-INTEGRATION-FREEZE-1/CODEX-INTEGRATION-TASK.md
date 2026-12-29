# CODEX INTEGRATION TASK — AM-SPH frozen candidate

You are starting the central integration of the bounded AM-SPH candidate. This document is
self-contained; no prior session history is needed. **Verdict:**
`AM_SPH_FROZEN_FOR_CENTRAL_INTEGRATION_WITH_OPEN_BLOCKERS`. This freeze is **not production
acceptance**; production SPH stepping and automatic actuator are **OFF**.

## 1. Exact lineage (verify read-only before changes)

- Repository/worktree: `C:/Users/Hasee/Desktop/projekt/Game-AM-SPH-CANDIDATE`
- Branch: `terralab/am-sph-physical-candidate-1`
- Base commit: `edf378e7f6949f5e3a51b5ea863ffaf34461367d`
- Approved offline/reference candidate: `377004545ea54cff1089f810b3b72f3162b5c713`
- Candidate evidence/docs commit: `309547a2caaa01a210ac3a8f41757da8e7ddf495`
- Freeze docs commit: docs-only HEAD on top of `309547a2` (exact SHA recorded in owner handoff
  message; freeze artifacts live in `Game/docs/AM-SPH-FINAL-INTEGRATION-FREEZE-1/`).
- Immutable SPEC: candidate `SPEC.json`, introduced at
  `77879ebc3889f16bc2ae305d4e4f9e42d20a27e2`, SHA-256
  `975058c6bf45386e31ac59c577ba26de32186c2aae41f1aa732afb68b7afcf6a`; byte-identical frozen copy
  `Game/docs/AM-SPH-FINAL-INTEGRATION-FREEZE-1/FROZEN-SPEC.json`. Do not edit SPEC/model/tolerances
  silently; any change is a new owner-approved amendment.
- Independent review: `37700454` verdict `INDEPENDENT_REVIEW_ACCEPT_WITH_NOTES` (no HIGH/MED;
  round-1 `69bcf67e` BLOCKED_REVIEW remediated). Record at
  `Game/docs/AM-SPH-PHYSICAL-CANDIDATE-1/evidence/independent-review.md`.
- Current freeze gate is **docs-only**; no production edits, no UE/UBT/RHI/Monolith runs, no
  merge/push, no foreign worktree edits.

## 2. Owner decisions already in force

1. `37700454` accepted as offline/reference basis for future UE-port (not production acceptance).
2. Scope approved: C1 symmetric pair-support force inside uniform patch + C2 uniform-patch policy
   (mixed interactions explicitly `MIXED_RESOLUTION_UNSUPPORTED`) + local CFL. Mixed-resolution
   interactions remain unsupported.
3. OPT-R2 (physical dissipation + thermal ledger) approved as direction of a **separate future
   gate**; implementation does NOT start now.
4. Merge/split Uc jump: diagnostic report with `compensation=0` allowed; automatic transitions
   violating energy invariants forbidden.
5. SPF material catalog is target property authority; migration must be explicit, versioned and
   preserve historical-state compatibility (implementation separate).
6. WMS water provider / ARS visual port / SAR telemetry-budget accepted as **architecture
   proposals** for central integration; not finally ratified until current candidates of all sides
   are verified.
7. Production SPH stepping OFF; automatic actuator OFF; UE-port, heavy runs, merge/push and new
   production edits NOT allowed in the current freeze gate.

## 3. What is frozen and reusable (details in SOURCE-MAP.md)

- Standalone C++17 reference core (SI double): `candidate/sph_candidate.{h,cpp}` — Poly6/Tait/u,
  C1 density/force, C2 policy with per-substep tentative re-check and atomic refusal, local CFL
  per-substep limits/safety 0.8/post-acoustic check/budget refusal, explicit SPLIT/MERGE proposal
  invariants and Uc/pressure report (`compensation=0`), diagnostics/power/hash.
- Native tests + fixtures: `candidate/candidate_tests.cpp` (9 tests T1,T2,T4,T5,T6,T7,T8,T9,T11).
- Research/tools: `candidate/research_runner.cpp`, `tools/{oracle.py,spf_parity.py,
  legacy_cfl_compare.py,rest_research_compare.py,material_migration.py,wms_contract_check.py,
  ars_contract_check.py,sar_contract_check.py,summarize.py,build_native.ps1}`.
- Contracts/schemas/fixtures: `contracts/` (material migration, WMS provider, ARS visual port, SAR
  telemetry/budget). Evidence: `evidence/` including `offline-summary.json` and
  `independent-review.md`.
- Baseline offline numbers: oracle parity max rel `1.45e-16`; SPF C1 parity `6.07e-16..1.38e-15`;
  SPF C2 policy 5/5 and transition ΔU `−0.407124104 J` / pressure `+20.59121333 Pa` match;
  power residual 0 (R0 legacy normalized `4.277e-3`); energy order `0.959/0.980`, finest
  `6.83e-4 J`; determinism hash equal; contracts 14/14, 21/21, 19/19, 15/15; all offline checks
  pass at freeze.

## 4. Hard constraints for your next work

- Do **not** enable production SPH stepping or automatic actuator. Do not change EOS, integrator
  (explicit kick-drift Euler retained; changing it needs owner decision), viscosity/sleep/caps,
  REST thresholds, or tolerances silently.
- Mixed-resolution interactions must stay explicitly rejected (`MIXED_RESOLUTION_UNSUPPORTED`);
  do not implement mixed-resolution physics or expand scope.
- Do not zero/damp/clamp velocity/energy/pressure or weaken tests to turn known-red REST tests
  green. Known-red REST (`Game.Terrain.LakeSleepReturnsMass`, `Game.Water.SphLedgerThawLatticeStep`,
  `Game.Water.SphSleepFullPath`) remain expected red until separate OPT-R2 gate decision.
- Do not edit foreign worktrees (`SangiusPhysicsFramework`, `SangiusAdaptiveRuntime`, `Game-WMS-*`,
  `Game-ARS-*`, `Game-WGS`) or merge/push without explicit owner/central grant.
- No heavy UE/UBT/RHI/Monolith run until a separate exclusive slot is granted; verify no foreign
  active UnrealEditor/LiveCoding/UBT/cl/MSBuild compile; never kill foreign processes; record
  `LEASE_BLOCKED` if conflict.
- Current freeze gate is over after commit; wait for central integration authorization before
  any UE port work. Do not rerun completed offline checks unnecessarily.

## 5. First authorized integration work (after separate slot/grant)

1. Read `manifest.json`, `SOURCE-MAP.md`, `DEPENDENCY-MAP.json`, `ACCEPTANCE-MATRIX.json`,
   `OPEN-BLOCKERS.md`, `REBASELINE-COMMANDS.md`, `ROLLBACK.md`, and candidate `UE-REBASELINE-PLAN.md`
   at `37700454`; re-verify pin hashes read-only (external heads may move; frozen artifacts are
   baseline).
2. Fork an isolated integration worktree/branch; keep main/foreign trees untouched.
3. Port candidate into `Game/Source/Game/Runes/WaterSphCore.{h,cpp}` behind default-OFF flag
   `bUsePhysicalCandidate=false`; preserve legacy R0 path byte-identical default; convert SI double
   to Game cm/float with explicit unit constants and predeclared float-safe parity tolerance; keep
   C2 per-substep atomic policy, local CFL/post-check/budget refusal, explicit transitions only.
4. Add proposed UE automation tests `Game.Water.Candidate.*` per `UE-REBASELINE-PLAN.md` /
   `REBASELINE-COMMANDS.md`; map T1–T11; re-baseline affected mixed-H tests only with owner-approved
   expected refusals/uniform split; preserve legacy coverage.
5. Build `GameEditor` and run exact candidate tests + legacy regression under slot; capture logs/
   paths; RHI/perf only under separate RHI grant; no FPS claim from NullRHI.
6. Produce UE evidence, comparison vs frozen candidate, remaining blockers, clean tree + SHA, and
   request fresh independent review; owner acceptance is separate. Production stepping stays OFF.

## 6. Mandatory next-gate deliverables / stop conditions

Deliverables: code port behind default-OFF flag; UE test mapping/evidence; parity report vs frozen
`37700454`; legacy regression matrix incl. known-red preservation; performance/work counters if
slot permits; updated dependency map/blockers/rollback; clean tree and exact SHA; independent
review request.

Stop immediately and request owner decision if: fundamental model/integrator/EOS change is needed;
mixed-resolution work is needed; a physical dissipation/thermal ledger (OPT-R2) implementation is
needed; material migration would silently replace parameters; any foreign contract/ownership
conflict or lease conflict appears; or any request would enable production stepping/automatic
actuator/merge. Do not expand functionality.
