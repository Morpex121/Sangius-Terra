# Source map for future UE port — frozen candidate 37700454

Frozen candidate source root: `Game/docs/AM-SPH-PHYSICAL-CANDIDATE-1/` at commit
`377004545ea54cff1089f810b3b72f3162b5c713` (evidence commit `309547a2`). Nothing below is changed
by this freeze; production Game source is untouched.

| Reusable component (candidate path @37700454) | Role / API | Future UE-port target (proposal, not applied) | Reuse rule |
|---|---|---|---|
| `candidate/sph_candidate.h` | `WaterSphCandidate::{Vec3,Params,Particle,Core,PolicyResult,StepResult,TransitionResult}`; typed `StatusCode` | `Game/Source/Game/Runes/WaterSphCore.h` (candidate mode/API) | Add candidate path behind default-OFF flag/param; preserve legacy R0 path default byte-identical; no silent switch |
| `candidate/sph_candidate.cpp` | Poly6/Tait/`u(rho)`; C1 density/force; C2 `EvaluateState` policy; `Step` local CFL per substep + tentative policy re-check + post-acoustic check + work-budget refusal; explicit `EvaluateTransition`/`ApplyTransition` M/P/L + Uc/pressure report; diagnostics/power/hash | `Game/Source/Game/Runes/WaterSphCore.cpp`; refusal handling in `RuneShallowWaterSubsystem.{h,cpp}` and optionally `RunePhysicsWorldSubsystem.cpp` (diagnostic opt-in stays under tests) | SI double → cm/float conversion with explicit constants (D2 `100^5` etc.); float-safe parity tolerance predeclared; no EOS/integrator change; no viscosity/sleep implementation in candidate; policy per substep atomic |
| `candidate/candidate_tests.cpp` | Native tests T1,T2,T4,T5,T6,T7,T8,T9,T11 + `--emit-fixtures` | New proposed `Game/Source/Game/Runes/WaterSphCandidateTests.cpp` (`WITH_DEV_AUTOMATION_TESTS`) with names `Game.Water.Candidate.*` | Port test oracles/assertions 1:1; keep legacy test suites; do not weaken tolerances |
| `candidate/research_runner.cpp` | REST/gravity research runner (research safety 0.2, no sleep/viscosity) | Not UE runtime; keep in docs/evidence for future OPT-R2 gate | Not part of production build |
| `tools/oracle.py` | Independent Python R0/R1/C1 density/force/accel/power oracle | Cross-check tool only (not linked) | Use for UE parity comparison; independent from UE implementation |
| `tools/spf_parity.py` | Committed SPF C1/C2 parity (isolated archive) | Reference validation tool only | Pin-hardening noted as LOW; compare pinned blob IDs |
| `tools/legacy_cfl_compare.py` | Legacy HMax/N-once CFL violation reproducer | Control evidence / UE legacy-control expectation | Keep as red legacy control, do not mask |
| `tools/rest_research_compare.py` | T10 matrix R0 with/without baseline viscosity vs candidate gravity columns | Research evidence for OPT-R2 decision | No runtime; no tolerance changes |
| `contracts/material_profile_contract.v1.schema.json`, `MATERIAL-CATALOG-MIGRATION.md`, `tools/material_migration.py` | Explicit versioned `water.catalog_v1` / `water.legacy_make_v1` migration contract; provenance/fingerprint/receipt | Future Game Materials owner diff: `Materials/MaterialProfile.h` (`MakeWaterProfile`), `Materials/MaterialData.cpp`/`MaterialStateComponent` save/load | Contract proposal approved direction; implementation separate; no silent parameter replacement; preserve historical replay/migration receipts |
| `contracts/wms_water_provider.snapshot.v1.schema.json`, `WMS-WATER-PROVIDER-CONTRACT.md`, `tools/wms_contract_check.py` | WMS water provider snapshot/ownership/quiescence/admission/restore/rollback/conservation | Future WMS/provider implementation in dedicated owner gate (no WMS worktree edit now) | Architecture proposal accepted, not ratified; no runtime bridge |
| `contracts/ars_water_visual_snapshot.v1.schema.json`, `ARS-WATER-VISUAL-PORT-CONTRACT.md`, `tools/ars_contract_check.py` | Read-only visual snapshot stable identity/version/invalidation/tombstones | Future ARS consumer port (no ARS worktree edit now) | Architecture proposal accepted, not ratified; NoCollision visual only |
| `contracts/sar_am_telemetry_budget.v1.schema.json`, `SAR-AM-TELEMETRY-BUDGET-CONTRACT.md`, `tools/sar_contract_check.py` | Read-only telemetry + MEMORY/MB soft proposal mapped only to SimLoadGovernor levels; CFL override forbidden | Future SAR adapter/telemetry boundary (no runtime bridge now) | Architecture proposal accepted, not ratified; actuator OFF/CFL not overridable |
| `UE-REBASELINE-PLAN.md` | Detailed port map, affected existing tests, acceptance criteria, rollback | Codex runbook for future slot | Authoritative plan referenced by `REBASELINE-COMMANDS.md` |
| `evidence/*` | Offline/native/parity/research/contract evidence + independent review | Evidence baseline for UE comparison; copy hashes into new gates | Do not overwrite historical evidence; new UE runs add new evidence |

## Existing Game files expected to be touched ONLY in future approved UE gate (not now)

`Runes/WaterSphCore.{h,cpp}`, `Runes/RuneShallowWaterSubsystem.{h,cpp}`,
`Runes/WaterSphCandidateTests.cpp` (new proposed), affected legacy tests listed in
`UE-REBASELINE-PLAN.md` §1 (owner-approved re-baseline only), `Materials/MaterialProfile.h` /
`MaterialData.cpp` / `MaterialStateComponent.*` only in a separate material-migration implementation
gate. `RunePhysicsWorldSubsystem.cpp` remains diagnostic `WITH_DEV_AUTOMATION_TESTS` opt-in;
production stepping OFF.
