# INTEGRATION-HANDOFF — ADAPTIVE-TIME-CROSS-SYSTEM-RD-1 (for Codex)

## Status and boundary

Base `edf378e7f6949f5e3a51b5ea863ffaf34461367d`, branch
`terralab/adaptive-time-cross-system-rd-1`; package
`Game/docs/R&D/ADAPTIVE-TIME-CROSS-SYSTEM-RD-1/`.
**Production `Game/Source/Game` is untouched** (verified by package test).
All experiments are offline C++17 synthetic/surrogates; UE/RHI/GPU are NOT_RUN;
independent review is BLOCKED_REVIEW. Previous RD-2 commit `ab4f3497` results are
carried forward; do not claim production acceptance from offline numbers.

## 1. Recommended minimal integration order (if owner approves)

### Step 1 — Remainder-preserving accumulators (smallest, independent of physics)

Target exact existing production files/symbols (read-only audit in this RD):

- `Runes/RunePhysicsWorldSubsystem.cpp`: `Tick()` `FixedAccumulator`, `MaxBacklogSeconds`,
  `MaxStepsPerTick`, `DroppedSteps`; `RadiationElapsed` reset at ≥1/20 s.
- `Runes/RunePhysicsComponent.cpp`: `TickMediumStep()` `MediumThermalAccum` reset
  at `SimLodMediumTickSeconds=0.5`.
- `Runes/RuneWindSubsystem.cpp`: `FireSpreadAccumulator` reset at 0.25 s.
- `Terrain/StTerrainLabGameMode.cpp`: `FocusAccumulatorSeconds` reset at 0.25 s.
- Reuse `Runes/RunePhysicsStepTime.h` `RunePhysicsStepTime::FLedger` (exact step
  partition) instead of inventing a second ledger; model reference is
  `tools/grid_stepper.hpp::TemporalClock` (remaining fractional time preserved,
  explicit `MaxCatchupTicks`, `LostTicks`, `ClampEvents`).

Conditions: preserve existing fixed-step tick semantics and determinism gates;
do not silently clamp/drop time without telemetry; default-off/config flag or
score-owned change only through owner gate. Rollback: revert the accumulator
arithmetic change; no serialized/schema change.

Required existing tests (exact names): `Game.Runes.Physics.StepTime.ExactPartition`,
`Game.Runes.Physics.TimeRatePairClock`, `Game.Runes.SimLodTiers`, `SimLodBudget`,
`SimLodBudgetRaised`, `SimLoad.Gov*` (12), `Game.Terrain.LabLake*` /
`LakeContact.*` / `Support.*` as applicable, plus all `Game.Water.*` unchanged
known-red baseline. Add a new exact-partition/remainder unit test mirroring
offline `control_temporal_clock_remainder` and `lost_time_remainder` mutation.

### Step 2 — Adaptive/multirate only behind a flag after UE profile (not default)

- Reference implementation: `tools/grid_stepper.hpp` (`GridStepper` level/pending
  contract), `tools/controllers.hpp` (`AdaptiveConfig`, `HystereticLevel`,
  `ControlThermalGrad`, `ControlWave`, `ControlReactionGlobal`),
  `tools/thermal_model.hpp`, `tools/wave_model.hpp`, `tools/reaction_model.hpp`.
- Production seam **not approved yet**: `Runes/WaterSphCore.*`,
  `RuneShallowWaterSubsystem.*`, `RunePhysicsWorldSubsystem.*` are protected and
  production SPH stepping is OFF/BLOCKED (`NEXT.md`). Do not enable `Step`, do
  not change CFL/EOS/neighbors/REST/enthalpy. If ever approved, feature flag
  `AdaptiveTime.Enable` default 0 per subsystem, with:
  stability-bounded levels, hysteresis (DownRatio, HoldControls, MinDwell),
  physical wake only (pending flux/external event), fallback to fixed fine on
  controller cost/switch threshold (offline E10 fallback at tick 100 gave 1.7%
  overhead), and explicit work/time telemetry. Rollback: one flag to baseline
  fixed stepping; remove cache/pending state (not serialized unless snapshot
  version is bumped).
- Do not use the adaptive controller universally: off-line E2 adaptive at N=64
  was 0.984x (slower, work reduction 11.5%) and E10 churn was 1.13x slower
  without fallback; E3 energy-drift clause failed. Recommend **DEFER** production
  automatic adaptation until target-laptop UE profile proves a hot path.

### Step 3 — Bounded event queue / coalescing / snapshot generation (pattern for future seams)

- Reference: `tools/event_queue.hpp` (`EventQueue`, additive-only coalescing,
  priority classes, aging, bounded capacity, backpressure, exact due tick) and
  `tools/remote_store.hpp` (`GridSnapshot`, `SerializeSnapshotLE`,
  `DeserializeSnapshotLE`, `RemoteStore`).
- Do not replace the eight existing time domains or add a scheduler subsystem.
  If a future owner-approved seam needs events, reuse `USimLoadGovernorSubsystem`
  budgets/telemetry and existing `ZoneDisk` version/checksum semantics; coalesce
  only `bAdditive` events with identical `(target,kind,dueTick,priority,generation)`;
  never drop on overflow (return backpressure/deferred ledger); account aging
  cost (E8 aging 2.9x pure queue overhead). Snapshot must include pending event
  tail + generation before production migration claims (not implemented in E7
  surrogate).
- Rollback: toggling off queue use returns to existing timer paths; no schema
  changes without version bump.

### Step 4 — Explicitly NOT to implement

- New central time manager / global shared mutable clock (REJECT).
- Rewriting/replacing SIM-LOAD, SimLoadShard, ARS, WMS, SAR/SPF, ZoneState,
  ThermalPropagationSubsystem, RuneFieldChaos (REJECT/DEFER; existing owners).
- Production SPH stepping or changes to CFL/EOS/neighbors/REST/enthalpy/log
  thresholds (forbidden by AGENTS/NEXT).
- GPU residency/sparse bricks/multigrid/FEM/SMS solver additions (GPU NOT_RUN;
  SMS physics G_f/affine FAIL; E9 damage surrogate MUST NOT be wired as SMS).
- RefreshContacts stamp-dedup, SimLoadGovernor p95 scratch, MatterInteraction
  CVG integration (all still DEFER without new UE bottleneck proof).
- Treating E7 snapshot as complete WMS integration or renaming surrogate findings
  as production acceptance.

## 2. Dependencies / ownership

- `Runes/*` conditionally open if owner approves; `RuneMatrix.cpp` pairs/triples
  and `RuneFieldChaos` untouched.
- `World/SimLoadGovernor.*` and `WaterSph*` protected per `NEXT.md`; do not edit
  without owner decision.
- Existing tests/gates (`water-gates.json`, `simload-gates.json`, `world-gates.json`,
  `terrain-gates.json`) are not modified by this RD; evidence from this package is
  under `Game/docs/R&D/ADAPTIVE-TIME-CROSS-SYSTEM-RD-1/evidence/`.

## 3. Acceptance tests for any Codex integration

1. Offline package: rerun `adaptive_bench`, `adaptive_mutations`, `analyze_bench.py`,
   `make_manifest.py`, `tests/test_package.py`; require 18/18 mutants, 10/10
   controls, all deliverables integrity PASS.
2. UE exact tests for remainder step: `Game.Runes.Physics.StepTime.ExactPartition`,
   `Game.Runes.Physics.TimeRatePairClock`, `Game.Runes.SimLod*`,
   `Game.SimLoad.Gov*` (12), plus new exact-remainder test; fixed-schedule
   determinism hashes unchanged or explicitly regenerated with owner review.
3. Any adaptive/event/snapshot change: bitwise parity against baseline where
   existing behavior promised; conservation ≤1e-10; no NaN/Inf; known-red baseline
   zero NEW failures; existing test expectations not weakened (e.g.
   `WaterSphNeighborTests.SubstepRebuild` build-count semantics note from RD-2).
4. UE profile on target RTX 3060 Laptop / i5-10 / 32 GB before default enable:
   record total frame p50/p95/p99, scheduler cost separately, active work/queue
   metrics; require median total ≤0.8x fixed baseline or work reduction ≥20%
   with scheduler overhead reported and fallback ≤10% adverse overhead.
5. Independent review of frozen commit (currently BLOCKED_REVIEW); do not mark
   PASS without it.

## 4. Rollback / limitations

- All prototyped behavior is offline; production rollback is "do nothing" until
  owner approves Step 1/2/3. Any future integration must have a single flag to
  baseline and versioned snapshot state (`Version` checked on load; stale
  generation rejected; checksum validated).
- Known limitations recorded: E3 quadratic energy drift bound FAIL; E2 adaptive
  small-N negative gain; E10 rapid churn slowdown without fallback; E8 aging
  overhead; E7/E9 snapshot excludes pending event-tail serialization; E9 damage
  `SURROGATE_NOT_SMS`; all UE/GPU/RHI NOT_RUN.
