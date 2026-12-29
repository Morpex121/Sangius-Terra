# MATTER-INTERACTION-NATIVE-1 — FILE OWNERSHIP (created before first edit)

## Baseline and isolation (preflight, 2026-12-24)

- Baseline/central integration SHA: `7abb51be6d543091abc9835c6a63f0f2b225ccae` (branch
  `codex/central-integration-1`, worktree `C:/Users/Hasee/Desktop/projekt/Game-CentralIntegration`).
  `git rev-list --count edf378e7..7abb51be = 443`; `7abb51be..edf378e7 = 0`; HEAD of
  `terralab/am-numerical-core-native-1` and `terralab/character-physics-native-1` is also
  `7abb51be`, i.e. the shared agreed base of the parallel native tasks.
- This task branch/worktree: `terralab/matter-interaction-native-1`,
  `C:/Users/Hasee/Desktop/projekt/Game-MatterInteraction-Native-1`, created with
  `git worktree add -b ... 7abb51be`. Main checkout (`edf378e7`, dirty with foreign untracked
  files) and all other worktrees are left untouched; no stash/reset/checkout/merge/push.
- RD source package is read-only via the `Game-MatterInteraction-RD-1` worktree at
  `becf3ed7768305ee001b4a19493574fd937ed30e` (`terralab/matter-interaction-rd-1`, accepted with
  notes after `1c234eb5`, follow-up `18f305ca`). Nothing is cherry-picked from it.

## Existing components (read-only, cited in SOURCE_MAP.md)

- `Game/Source/Game/Materials/MaterialProfile.{h,cpp}` — `FMaterialProfile` enthalpy/phase owner.
- `Game/Source/Game/Materials/MaterialStateComponent.{h,cpp}` — production heat sink
  (`ApplyHeatEnergy`, `ApplyVolumetricHeatEnergy`).
- `Game/Source/Game/Materials/ThermalPropagationSubsystem.{h,cpp}` — Chaos contact graph and
  `ThermalConductionScale = 20000.0f` calibration.
- `Game/Source/Game/Materials/MaterialContactReactions.{h,cpp}` — gameplay fire rule.
- `Game/Source/Game/Physics/MaterialReactions.{h,cpp}`, `PhysicalUnits.h`.
- `Game/Source/Game/Runes/FieldState.h`, `FieldResolution.{h,cpp}`, `RuneEffectSolver.{h,cpp}`,
  `RunePhysicsTypes.h`, `WaterSphCore.h`, `TerraWaterCatalog.h` (in `Materials/`).
- `Game/Source/Game/World/SimLoadGovernor.h`; `Game/Source/Game/Terrain/StTerrainLakeVolume.h`;
  `Game/Source/Game/WMS/wms_envelope.h`; `Game/Source/Game/ARS/ArsContracts.h`.

None of these files is modified by this task.

## New files owned by this task (only these are added)

Production-local, dormant, no production caller (no subsystem, no timer, no default-on path):

1. `Game/Source/Game/Materials/Matter/MatterTypes.h` — refusal codes, result, named amount,
   deterministic FNV-1a state hash, test-only mutation enum.
2. `Game/Source/Game/Materials/Matter/MatterThermalCore.{h,cpp}` — enthalpy phase CV,
   Crank-Nicolson 1D slab, conservative thermal control-volume graph with ledger and field event.
3. `Game/Source/Game/Materials/Matter/MatterGasCore.{h,cpp}` — isothermal multi-species gas CV
   chain, ideal-gas pressure, conservative archived/substepped exchange, open boundary ledger,
   transactional injection events.
4. `Game/Source/Game/Materials/Matter/MatterReactionCore.{h,cpp}` — local element/species DTO
   fixture, stoichiometric extent reactor, element ledger, abstract fire cascade
   (`GAMEPLAY_ABSTRACT`).
5. `Game/Source/Game/Materials/Matter/MatterActiveCoarseCore.{h,cpp}` — 2D active-chunk diffusion
   (dirty frontier, budgeted continuation), conservative fine<->coarse transfer.
6. `Game/Source/Game/Materials/Matter/MatterOrderCore.{h,cpp}` — archived vs naive in-place update
   order fixtures.
7. `Game/Source/Game/Materials/Matter/MatterAdapters.{h,cpp}` — read-only snapshots and
   PROPOSED local adapters: material provider, rune field source, SMS property proposal, WMS/ARS
   DTOs, SAR budget proposal, local coupling mailbox (no global bus).
8. `Game/Source/Game/Materials/Matter/MatterNativeTests.cpp` — UE automation tests guarded by
   `#if WITH_DEV_AUTOMATION_TESTS`, names `Game.Materials.Matter.*` (NOT RUN in this session).

Handoff/docs (new directory): `Game/docs/MATTER-INTERACTION-NATIVE-1/*` (`REPORT.md`,
`SOURCE_MAP.md`, `PORT_MATRIX.json`, `INTEGRATION_HANDOFF.md`, `OPEN_BLOCKERS.json`,
`FIXTURES.json`, `manifest.json`, verification script).

## Explicitly out of bounds (must not be touched)

- `Game/Source/Game/Game.Build.cs`, `Game.uproject`, `Config/*`, `Content/*`, `Saved/*`, any
  existing source under `Materials/`, `Runes/`, `Physics/`, `World/`, `Terrain/`, `WMS/`, `ARS/`.
- No shared header, no registry, no central dispatcher, no Build.cs change is needed: new `.cpp`
  files live under the module source tree and are picked up by the module's existing build rules.
- No production activation: no subsystem registration, no console variable, no tick hook, no
  changes to SPH stepping, sar/ars/wms runtime, or `ApplyHeatEnergy` call sites.
- SPF/AM numerical core, SPH stepping, SMS solver and the inter-system event queue are other
  tasks: they are referenced only as documentation/contracts, never modified.
