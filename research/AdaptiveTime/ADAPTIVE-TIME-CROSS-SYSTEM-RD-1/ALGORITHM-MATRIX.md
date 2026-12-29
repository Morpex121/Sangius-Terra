# ALGORITHM-MATRIX — ADAPTIVE-TIME-CROSS-SYSTEM-RD-1

Base `edf378e7f6949f5e3a51b5ea863ffaf34461367d`. Master production unchanged.
Status vocabulary: ALREADY_IMPLEMENTED / PARTIAL / MISSING / NOT_APPLICABLE.
"RD-only" entries are not production code; they are prior packages/contracts.
No new central manager was added. The matrix records what already implements
time/state/sleep/event/budget/dirty mechanics and where a measurable benefit is
possible without duplicating architecture.

## 1. Existing production time/state owners (Gate A audit)

| Domain / mechanism | Status | Source / symbol | Tests / gates | Constraints and measurable use |
|---|---|---|---|---|
| Game-day clock 1.0 s timer (`GameTimeSeconds` double, day 86400 s, 24 h) | ALREADY_IMPLEMENTED | `World/GameTimeSubsystem.h/.cpp` `UGameTimeSubsystem`, `AdvanceGameTime`, `OnDayChanged`, `GameTimeTickIntervalSeconds=1.0f` | `Game.World.GameTimeAdvances`, `DayNightCycle`, `Game.Creature.DropDaylightGameTime` | No per-frame Tick (CANON §2); far LOD uses 1 game hour = 3600 real s. Do not replace with frame clock. |
| Fixed physics clock 1/60 s, backlog 0.25 s, max 8 steps/tick | ALREADY_IMPLEMENTED | `Runes/RunePhysicsWorldSubsystem.cpp::Tick/StepWorld`; `Runes/RunePhysicsTypes.h` (`FixedStepSeconds=1/60`, `MaxStepsPerTick=8`, `MaxBacklogSeconds=0.25`, `TimeRatePairClock`, `DroppedSteps`) | `Game.Runes.Physics.TimeRatePairClock`, pair identities/runtime tests; AM-03B records dropped time not fully reconciled | **Gap:** accumulator clamps/reset drops excess and counts `DroppedSteps`; no carry-preserving catch-up/time remainder proof. Candidate TemporalClock remainder preservation (`ADOPT_WITH_CONDITIONS` handoff). |
| Exact step partition ledger (`FLedger`) | PARTIAL (compiled, no production caller) | `Runes/RunePhysicsStepTime.h/.cpp` `RunePhysicsStepTime::FLedger`, `FDuration`, `StageBoundary`, `RecordInstantaneousEvent` | `Game.Runes.Physics.StepTime.ExactPartition` | Already an exact-time ledger primitive; RD-1 must not duplicate it. Use in handoff as the canonical integer/double time partition contract. |
| Sim-LOD tiers Near/Medium/Far and importance wake | ALREADY_IMPLEMENTED | `Runes/RunePhysicsComponent.h/.cpp` (`SetSimLodTier`, `MarkInteracted`, `DecaySimLodImportance`, `TickMediumStep`, `TickFarStep`, `bAsleep`, `HasPhysicalActivity`); `World/WorldRulesData.h` (Near 5000, Medium 15000, medium tick 0.5 s, far hour, body budget 350, importance 10 s) | `Game.Runes.SimLod*`, `Game.SimLoad.SleepKeepsCollision/WakeBeforeInteraction/WakeEquivalence/IslandWake/WindBelowThresholdNoWake` | Sleep is flag-level passive-work gate (no Chaos `PutRigidBodyToSleep`); medium/far accumulators reset remainder to 0; far tick reads game hour. Measurable: remainder drift in Medium/Far; wake-pump island coverage incomplete. |
| SPH CFL substeps / sleep-wake / freeze-thaw (production stepping OFF) | ALREADY_IMPLEMENTED core / PARTIAL runtime | `Runes/WaterSphCore.h/.cpp` `FCore::Step`, `CflSubstepCount` (0.4 h/c, 0.4 h/vmax, 0.125 h²/ν; `c=c0(ρ/ρ0)^3`), `StepSleep` (30 frames/60 cooldown/50 J/1 cm/s), `Notify*` wake API, `WakeFromVolume`, `FreezeMovingPatch` | `WATER-2-*`, `SPH-NEIGHBOR-2`, `SPH-PRESSURE-FORM-1`, `Pending`, `PressureSI`; known-red `LakeSleepReturnsMass`, `SphLedgerThawLatticeStep`, `SphSleepFullPath` | Do **not** enable production SPH stepping, change CFL/EOS/REST/neighbors/enthalpy (NEXT); adaptive time must be offline-only until owner unfreezes. `StepSleep` metrics read after boundary; camera never wakes. |
| SimLoadGovernor budget ladder / p95 / census | ALREADY_IMPLEMENTED | `World/SimLoadGovernor.h/.cpp` (`FrameBudgetMs 33.3`, `WindowSeconds 2`, `MinWindowFrames 8`, `EvalInterval 0.25`, `WindowsToRise 2`, `CalmHoldSeconds 8`, `MinSecondsBetweenTransitions 3`, `MaxLevel 3`, cap scales 0.5/0.25, `CensusPeriodSeconds 0.5`, `MaxCensusComponentsPerCall 2000`) | `Game.SimLoad.Gov*` 12/12, `SIMLOAD-C/C2/D/D-HOOK` pass; `SIMLOAD-RHI` blocked | Hysteresis/dwell/cooldown already here; do not replace with ARS/SAR or a new controller. p95 scratch/nth_element remains **DEFER** (no bottleneck evidence; RD-2). |
| SimLoadShard classifier/ledger | ALREADY_IMPLEMENTED pure logic / lab hook only | `World/SimLoadShard.h/.cpp` `ClassifyShard`, `BuildBatch`, `SplitAggregate`, `HashBatch`; hook `Levels/MaterialLabSliceBody.cpp` | `Shard*` 6, `ShardHook*` 5 | No clock/timer; not wired to FractureGC/SliceRouter; bounded batch/ledger; leave. |
| Contact broadphase | ALREADY_IMPLEMENTED | `Runes/RunePhysicsWorldSubsystem.cpp::RefreshContacts` every 0.1 s (`BroadphasePeriodSeconds=0.1`), cells 100-2000 cm, `MaxSpanPerAxis=4`, `ContactProximityCm=10`, `MaxCachedPairs=1000` rotating drop, TSet dedup | `Game.Runes.Physics.*`, prior perf comments 44–50 ms refresh forest; R3A p95 ~199 ms at 182 bodies | Revisit prior DEFER (stamp-dedup + precomputed Lo/Hi) only with UE profile proving broadphase bottleneck; **still DEFER** (this RD did not profile UE). |
| Contact heat/charge/chemistry per fixed step + 0.25 s timers | ALREADY_IMPLEMENTED / PARTIAL | `ThermalPropagationSubsystem` (PreSolve SPSC batches, contact graph, 0.25 s `PropagateHeat`, `ThermalConductionScale=20000`, `ContactExpiryTicks=0`), `MaterialContactReactions` (0.25 s, radius 3000 cm, +20 K, `MaxSpreadSourcesPerTick=24`), `RunePhysicsWorldSubsystem::StepWorld` contact pair heat/charge | `FI1-FI3` pass; `Game.Materials.Contact*`, `ThermalShock`, `ExpansionPair`, `ContactClock` | Eight independent clocks/remainders; timers are real FTimer (not actor-dilated), fixed-step pair heat uses `min(TimeRate)`; no common scheduler. Measurable target: remainder preservation and active-edge-only work (prior MatterInteraction RD-1 offline 27.06x reduction) — **DEFER** until UE profile. |
| Zone persistence / disk save/load / snapshot | ALREADY_IMPLEMENTED (copper-only accepted) | `World/ZoneStateSubsystem.*`, `ZoneDisk.cpp` (`Footer 0x32444d57` FNV-1a, temp+MoveFileExW, quarantine, Dirty), `ZoneBodyEvents.cpp` (`PublishCut` 2 Sides + 1 Dust), `ZoneSaveGame.h` (`SchemaVersion` 1), `Levels/ZoneBodyPersistence/Restore` | `Game.World.ZoneRemembers/ZonePersistsAcrossDays/ZoneForgetsOnPlayerAction/ZoneIsolation/ZoneBodyStateRoundTrip`, `TerraRestore.*`; WD0 pass, AM-02 copper-only, WD1/2/3 open | No timer/Tick; forget only player action; no universal persistence/crash proof. E7 surrogate confirms version/checksum/generation/stale rejection pattern; production ZoneDisk already has checksum/version; WMS integration remains BLOCKED in its worktree. |
| Fields / RuneFieldChaos | ALREADY_IMPLEMENTED linked | `Runes/RuneFieldChaos.cpp` `FController` pre/post Chaos callback uses `GetDeltaTime_Internal`, `Write.AddForce`, `Write.WakeUp`, ≤32 candidates; `v` SI converted at boundary | `FieldChaos.*`, `FieldMatrix.*`, THERMO-2 | Fields are point state not grids (CANON §4); no sparse bricks/AMR; 44 runes untouched. Not an adaptive-time candidate here. |
| Terrain lake thermal/contact/wake | PARTIAL / lab (`L_TerraLab`) | `Terrain/StTerrainLakeVolume.cpp::Tick` per-frame actor tick (`OverlapMultiByObjectType`, `ExchangeLakeHeat` with `TimeRatePairClock` and sub-ULP carry), `WakeLakePatchFromBody` only if no active grains, `FocusAccumulatorSeconds=0.25` reset, `StTerrainLabGameMode` | `Game.Terrain.Lake*`, `LabLake*`, `LakeContact.*`, `LAKE-CONTACT-1A`/`TUNNEL-1` blocked | Actor tick vs world clock order unproven; second remote impact not handled; remainder resets. Remain blocked; no new scheduler. |
| Wind/radiation accents | ALREADY_IMPLEMENTED / PARTIAL | `RuneWindSubsystem.cpp` `StepWindPhysics` fixed 1/60, `FireSpreadAccumulator=0.25 reset`, `RunePhysicsWorldSubsystem` `RadiationElapsed>=0.05 reset` | wind/fire tests; `SimLodRichnessTests` | Reset drops fractional remainder; candidate remainder preservation with bounded catch-up only. |

## 2. Prior RD mechanisms (read-only; not merged into master)

| Candidate mechanism | Status on master | Source / prior evidence | RD-1 use / verdict |
|---|---|---|---|
| Adaptive CFL frame (velocity+force CFL, rho guard retry/rollback) | **RD_ONLY** (water RD-3 Python proxy) | `Game-WaterAdaptiveRD3/.../REPORT.md`: 11–28 substeps, guard retry; `WATER-SYSTEM-RD-2`: DFSPH 1/60 fails, 4×1/240 passes | Not reimplemented; production SPH stepping OFF/blocked. Use as conceptual constraint only. |
| Local per-substep CFL scheduler / multiresolution | **RD_ONLY** preflight OPT-C1/C2; mixed resolution unsupported | `Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/GATE-C.md`, SPF `MIXED_RESOLUTION_UNSUPPORTED` | Not duplicated; offline wave surrogate shows CFL level cap; production SPH mixed resolution stays BLOCKED. |
| MatterInteraction sparse active control-volume graph + event queue | **RD_ONLY** offline Python | `Game-MatterInteraction-RD-1`: active chunk work reduction 27.06x, order-permutation diff 0 vs 2.359 K, 8/8 mutants; FMatterEventQueue cap 4096/512 per tick hypothesis | Revisited prior DEFER: still no UE profile/production seam; RD-1 does not integrate CVG. Its concepts (archived symmetric fluxes, active chunks, event queue, generation validation) informed prototype E8/E7 only. **DEFER** production. |
| WorldSimulation event-driven scheduler / single `sim_time_s` / snapshot+event-tail replay | **RD_ONLY** Python | `Game-WorldSimulation-RD1`: 4 steps vs 604800, p50 0.244 ms vs 3.98 s; 33/33 tests, 11/11 mutants; clock error 0.0/ledger 1.6e-16 | Concept used for EventQueue/snapshot replay tests; no production clock API on master. **DEFER**. |
| Adaptive numerical precision hysteresis/residual/transaction | **RD_ONLY** | `AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1`: 0.8/0.2 budget ratio, hold 5, FP64 default; 50 cycles; MIXED slower/ larger | Not adopted; precision is not time adaptivity. Carries negative precedent: no-hysteresis increases transitions (5 vs 3). |
| SAR AdaptiveController / WorkScheduler / LegacyGovernor | **RD_ONLY** standalone C++17 | 23/23 C++, 54 Python, 50/50 fixtures; synthetic scheduler p50 0.77–5.30 µs; aging once per Step, protected reserve | Concepts (priority classes, aging, stale generation, cooldowns) used in EventQueue prototype; no UE bridge; **DEFER/REJECT** new controller. |
| ARS spatial hysteresis/dwell/teleport | **RD_ONLY** visual-only (nullrhi 22/22) | HysteresisRatio 1.15, DwellSeconds 0.2, Teleport epoch; no physics/timestep | Not applicable to physics time; referenced only for hysteresis design. |
| WMS lifecycle/lease/CAS/generation/bounded queue | **RD_ONLY**, integration BLOCKED | WMS-01C-R2 local 7/7 UE tests, standalone 20/20+11+6; run5/6 queue high-water 1, cold restore ~246 ms; R3 blocked review | Pattern used in E7 snapshot/generation/checksum surrogate; **no new WMS**; production ZoneDisk existing. |
| SPF spatial thermal stability auto-substeps/budget refusal/representation dirty cells | **RD_ONLY** standalone C++ verified-scoped | `SPF-SPATIAL-THERMAL-CONDUCTION-1`: idle equilibrium no-op, `REFUSED_DT_STABILITY_BUDGET`; dirty dispatch ~0.9 µs/tick/20k cells; FIFO starvation vs aging in 3D research | Concept of typed refusal/bounded budget and aging informs E8/TIME-CONTRACTS; no integration; **DEFER**. |
| SMS continuum adaptive/fracture | **RD_ONLY** / physics FAIL | Structural Matter RD-1/2/3, Remediation: G_f spread 12.8–50%, affine 14.7% fail, adaptive crack growth BLOCKED | Not used; E9 damage is explicitly `SURROGATE_NOT_SMS`; production cut path SLICE unchanged. |
| GPU/D3D12 compute / SIMD kernels | **RD_ONLY** / raw unaccepted | Prior unaccepted D3D12 raw per-step transfer 48.4 ms vs persistent 0.295 ms; vector kernels FP32 drift fail | No GPU run; no GPU residency prototype; **NOT_RUN**. |
| Central cross-system manager | **MISSING intentionally** | No shared clock object on master; eight independent time domains | **NOT_APPLICABLE / REJECT**: no evidence; use existing owners + local contracts. |

## 3. Gaps / observations that drove RD-1 design

1. Production has **eight independent time domains** (game timer 1 s; fixed
   1/60 accumulator with 0.25 s backlog/8-step cap; real FTimer 0.25 s; wall clock
   governor; per-frame actor tick lake; Chaos step PreSolve/FieldChaos; event-driven
   ZoneState; frame counters in WaterSph sleep). None shares a clock or remainder.
2. Several accumulators (`RadiationElapsed`, `FocusAccumulatorSeconds`,
   `FireSpreadAccumulator`, `MediumThermalAccum`, `TickMediumStep`) reset their
   remainder to 0; `StepWorld` clamps/drops excess and counts `DroppedSteps`.
   This is a concrete, measurable lost-time contract (TemporalClock test: 0.96 s
   vs 1.0 s after 60 frames when remainder is dropped).
3. Sleeping/wake exists (Sim-LOD flag, WaterSph REST ledger, WakeOnBody/Field),
   but physical cross-region wake/flux-boundary causality and bounded queues are
   not unified; our offline prototypes test these contracts without adding a
   manager.
4. Prior DEFER items were revisited: RefreshContacts stamp-dedup and
   SimLoadGovernor p95 scratch still have **no new bottleneck evidence** (no UE
   profile); MatterInteraction CVG remains offline-only; all stay **DEFER**.

## 4. Status summary

- Gate A audit: **PASS** (matrix above; no production edits).
- Gate B/C offline prototypes: **PASS** (with documented negative results).
- UE integration / GPU/RHI: **NOT_RUN**.
- Production readiness: **PARTIAL** (handoff only).
- Independent review: **BLOCKED_REVIEW**.
