# INTEGRATION_HANDOFF — Gate H/I

Status legend: `SOURCE_READY` (source-only candidate + CPU evidence, no runtime dependency), `NEEDS_REVIEW`
(contract/decision needed), `BLOCKED_PHYSICS` (physical model/calibration), `BLOCKED_CONTRACT` (schema/provider
missing), `BLOCKED_RUNTIME` (runtime activation not allowed / not ready).

## 1. Proposed Codex patch points (future, separate owner-approved sessions; nothing edited now)

| Item | Files / symbols | Action | Status |
|---|---|---|---|
| Operation DTO + ledger | new proposed files under future package or `Materials/` zone; align with `Materials/MaterialProfile.h` without duplicating authority | add PROPOSED SI-double state view + transaction store adapter; default OFF cvar/feature flag | NEEDS_REVIEW |
| Enthalpy double path | `Materials/MaterialProfile.cpp:120,156,222` (float) and `World/ZoneSaveGame.h` double fields | decide single authoritative double ledger; float view at boundary; no duplicate thermal path | BLOCKED_CONTRACT (float/double duplication) |
| Composition/species | `FMaterialProfile` single `MaterialName`; new optional composition field in save DTO schema v2 | add PROPOSED composition DTO + migration; keep old saves | NEEDS_REVIEW |
| Slice/removal | `Runes/SliceRouter.cpp:399`, `Levels/MaterialLabSliceBody.cpp:207-588`, `Levels/SliceContinuation.cpp:73`, `Levels/ZoneBodyPersistence.cpp:154` | wrap existing convex cut in proposed operation transaction (snapshot/receipt) rather than rewrite; keep E3 blocked behavior | SOURCE_READY (reuse) / BLOCKED_RUNTIME for general restore |
| J2 forming | new module next to proposed contracts; no production build edit in RD-1 | add behind flag; tests later via `build_ue.ps1 -Tests "Game.CraftRD1.*"` only after owner approval & Build.cs decision | BLOCKED_RUNTIME |
| Joining/interface | SMS branch `6f23e8ea…` port; `JoiningContract`; `Playable/PlayableYardJoint.cpp:24-75` demo only | define SMS port DTO, rigid assembly fallback; fracture energy blocked | BLOCKED_PHYSICS (E3) |
| Tool properties | `Combat/SwordComponent.h:6-24` hardcoded Damage | bridge Character/SMS to query product properties; do not add damage multiplier in crafting layer | NEEDS_REVIEW (foreign zone) |
| WMS provider | `WMS/WmsCopperRuntime.*` copper-only; `WmsCopperBridge.h` | do not activate; design general structural provider later | BLOCKED_CONTRACT |
| ARS/SAR budget | `ARS/ArsContracts.h` shadow only; `World/SimLoadGovernor.h` | reuse schema negotiation / budget proposal shape; keep actuator denied | SOURCE_READY / NEEDS_REVIEW |
| Rune integration | `Runes/RuneCasterComponent.cpp:365`, `Casting/CastDispatcher.*`, `Runes/RuneTypes.h:7-52` | map rune physical effects to shared operation params; keep 44 rune enum, note DT_Runes.csv 10-row mismatch | NEEDS_REVIEW |
| WorldSim | separate branch `acce7359…`; not in baseline | accept causal trace + aggregate estimates; never owner of active matter | NEEDS_REVIEW |

## 2. Compact contract for CROSS-SYSTEM-COUPLING-NATIVE-1 (no dependency on unfrozen code)

- Ref UNAVAILABLE locally; provide purely additive message shapes:
  - `OperationRequest { tx_id, entity_id, generation, kind, region, params_SI, provenance }`
  - `OperationReceipt { tx_id, status, committed_generation, ledger_residuals, state_hash }`
  - `BudgetProposal { kind, magnitude, sample_id, shadow_only=true }` (ARS actuator denied).
- All fields optional/versioned; no shared mutable state; no new singleton; caller owns execution thread;
  receiver rejects stale generation/unknown schema and never activates hidden actuators.
- C++ headers in `src/cpp/` are self-contained (`CoreMinimal.h` only) and can be ported without depending on
  this package's Python or on unfrozen branch code.

## 3. Migration / rollback / gates

- Default OFF: feature flag/cvar for every proposed path; no Build.cs changes now.
- Rollback: remove proposed adapter/flag; existing `SliceRouter`/`MaterialStateComponent`/`WMS copper` behavior
  untouched; save schema v1 preserved (new fields optional, version bumped only when adopted).
- Future build/test gates (not run): add C++ package to module build only by owner decision; run UE automation
  `Game.CraftRD1.*` via `tools/ue/build_ue.ps1 -Tests "Game.CraftRD1.<exact>"`; exact names to be registered after
  compile; RHI visual gate not applicable to pure ledger core; performance gate under RHI on target laptop.
- DO NOT activate SAR actuator, SPH stepping, or WMS providers as part of integration.

## 4. Qwen review brief (compact; review NOT executed here — INDEPENDENT_REVIEW_PENDING)

- Baseline SHA `7abb51be6d543091abc9835c6a63f0f2b225ccae`; branch `terralab/physical-crafting-and-manufacturing-rd-1`.
- CPU replay commands (from package root):
  - `python tests/run_all.py --out raw/results.json`
  - `python tests/run_mutations.py --out raw/mutations.json`
  - `python scripts/verify_manifest.py`
- Riskiest 7 assertions to review:
  1. E02 J2 dissipation/work formula (`dλ·q` vs closed form `σy0α+0.5Hα²`) and rotation objectivity tolerance.
  2. E01 convex clip cap orientation and mass-properties tetra integration; cylinder/voxel oracle independence.
  3. E03 enthalpy plateau segment + conduction CN agreement and explicit Euler tolerance 1e-2 K.
  4. E04 casting mass ledger and reference-state enthalpy (superheat + latent).
  5. E06/E08 parallel-axis / composite inertia oracle accuracy and cohesive Gc dimensions (J/m²).
  6. E10 transaction idempotency/rollback/stale-generation conflict model vs real WMS; no provider claimed.
  7. E11 coarse/fine history preservation and coarse-op fail-closed; E3 open not hidden.
- Raw evidence: `raw/results.json`, `raw/mutations.json`, `raw/runs.json`, `raw/environment.json`.
- Open FAIL/OPEN: E06_MESH_OBJECTIVITY OPEN (E3-linked); system blockers listed in `OPEN_BLOCKERS.json`.
- License boundaries: no copied code; AGPL DAMASK forbidden; libigl/CGAL per-file ambiguity; see matrices.
- Scope boundaries: no UE/UBT/C++ compile/GPU runtime; C++ NOT_RUN.
