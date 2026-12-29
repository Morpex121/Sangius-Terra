# CROSS-SYSTEM-PROFILE — ADAPTIVE-TIME-CROSS-SYSTEM-RD-1

This continues `SIMULATION-OPTIMIZATION-RD-2` (commit `ab4f3497`) without
re-running C1/C2/C3 research and without cloning a parallel engine. Production
`Game/Source/Game` is unchanged. All numbers below are either **measured offline
in this package** or explicitly labelled **prior evidence / NOT_RUN**.

## 1. Production cross-system reality (Gate A)

Master has **eight independent time/state domains** and no shared clock object:

1. `UGameTimeSubsystem` FTimer 1.0 s game clock (86400 s day, far LOD hour).
2. `URunePhysicsWorldSubsystem::Tick` fixed 1/60 s accumulator, backlog clamp
   0.25 s, max 8 steps, `DroppedSteps` counter; broadphase 0.1 s; radiation
   ≥0.05 s with remainder reset.
3. Real FTimer 0.25 s: `ThermalPropagationSubsystem::PropagateHeat`,
   `MaterialContactReactions`, wind fire assist, terrain lab focus.
4. Wall-clock `FPlatformTime::Seconds` in `USimLoadGovernorSubsystem` (p95 ring,
   evaluation 0.25 s, census 0.5 s ≤2000 components/call; no physics effect
   under budget; hysteresis/cooldown already implemented).
5. Per-frame actor tick in `AStTerrainLakeVolume::Tick` (overlap, heat exchange,
   `WakeLakePatchFromBody`; `FocusAccumulatorSeconds` reset in lab game mode).
6. Chaos solver dt callbacks (`ThermalPropagationSubsystem` PreSolve SPSC queue,
   `RuneFieldChaos` pre/post + `Write.WakeUp`, own SI units at boundary).
7. Event-driven synchronous `ZoneStateSubsystem`/`ZoneDisk`/`ZoneBodyPersistence`
   (no Tick/no timer; checksum+version v2; copper-only AM-02 accepted).
8. Frame counters in `WaterSph::FCore::StepSleep` / wake cooldown (production
   SPH stepping OFF; known-red REST 3 tests).

Ownership/conversion/copy map:

- `StepWorld` copies `Components` snapshot before ticking (stable iteration);
  `RefreshContacts` rewrites Components in place and uses `TSet<uint64>` dedup,
  cells 100–2000 cm, `MaxCachedPairs=1000` rotating drop.
- Thermal physics->game thread via SPSC `TQueue` batch; `RuneFieldChaos` SPSC
  input/output; no shared global clock; `TimeRate` applied both per-pair
  (`min`) and separately to `Owner->CustomTimeDilation` (double-application
  risk flagged in `ADAPTIVE-MATTER-REVIEW-20261213.md`).
- Terrain m↔cm conversion in `MakeLakeVolume`/`StTerrainLakeThermal`; Zone
  snapshot fields mix float/double; `RunePhysicsStepTime::FLedger` exact
  partition is compiled but has no production caller.
- Sleeping: `bAsleep` is a passive-work flag (no Chaos `PutRigidBodyToSleep`);
  `MarkInteracted` is the unconditional wake; `WaterSph` has physical energy/
  speed/cooldown thresholds (50 J, 1 cm/s, 30 frames, 60 cooldown) and wake on
  impact/body speed/field deposit/phase/boundary, never camera/presence; terrain
  wake requires no active grains (second remote impact unhandled).

Previous DEFER items re-checked:

| Prior DEFER | Evidence available now | RD-1 decision |
|---|---|---|
| `RefreshContacts` stamp-dedup + precomputed Lo/Hi | No UE profile in this RD; prior R3A p95 ~199 ms at 182 bodies / Tickables 177.9–186.7 ms; broadphase comments 44–50 ms | **Still DEFER**; handoff candidate only after UE profile |
| `SimLoadGovernor::ComputeWindowP95Ms` scratch/nth_element | Existing production 12/12 tests pass; no bottleneck measured; our E8 shows queue/aging overhead can be real but unrelated | **Still DEFER** (microseconds, not proven) |
| MatterInteraction CVG (event-driven active chunks) | Prior offline 27.06x work reduction, order permutation diff 0 vs 2.359 K; still RD-only Python, no production seam/profile | **Still DEFER** production; concepts reused in offline E8/E7 only |
| New central manager | Eight domains exist, no measured exchange between unlinked ARS/WMS/SAR/SPF | **REJECT**; no new manager |

## 2. Measured offline cross-system costs (this session)

All values from `BENCHMARKS.json/csv` (i5-10200H, clang 23.1.1, single thread).
`control_ms` is the measured controller/scheduler time inside total; kernel is
`AdvanceTick` time. Cross-level faces are counted exchanges; bytes copied =
`2 * fields * 8` per cross-level face (conceptual data-movement counter, not a
DMA measurement). No GPU transfers.

| Signal | Fixed/global | Adaptive/multirate | Interpretation |
|---|---:|---:|---|
| E1 N=256 stable 2000 ticks | 10.40 ms fixed fine | 3.27 ms adaptive (kernel 2.83, control 0.368) | 98.5% fewer cell updates; sleeping after hold; no drift |
| E2 N=64 100 s | 2.66 ms fine, 1.45 ms coarse | 2.10 ms multirate_1_4; 2.71 ms adaptive | Fixed multirate 1.27x gain (2000 cross-level face exchanges); adaptive controller at N=64 overhead 0.115 ms erases gain (0.984x) |
| E3 N=128 600 ticks | 2.00 ms fine | 1.84 ms adaptive_event (control 0.170 ms, 7946 cross faces, 1.2e-16 linear inv) | 37% fewer cell updates; wall-clock gain only 8.4%; controller overhead material; energy drift caveat |
| E4 phase N=32 | 0.315 ms fine | 0.252 ms adaptive (control 0.037 ms, 1190 cross faces) | 1.25x; 67.6% fewer updates; peak liquid 0.429 kg, final 0 |
| E5 reaction N=128 | 0.911 ms fine | 0.639 ms global (control 0.013 ms); 0.653 ms event-sleep (0.012 ms, 409 cross faces) | 1.40–1.43x; exact exponential positivity; heat ledger exact |
| E6 N=64 event in sleeping boundary | 0.665 ms awake | 0.538 ms event (control 0.074 ms, kernel 0.434 ms, queue 0.011 ms, 3073 cross faces, 181 wakes) | 1.23x; 58% fewer cell updates; two events processed exact due ticks; latency ≤1 base tick; energy diff 19.8% vs awake reported |
| E7 N=64 snapshot | — | 2644 bytes, serialize ~0.013 ms, restore roundtrip hash equal; migration continuation parity true | Active/Remote save/load/migrate cost is small at this size; stale/checksum/version rejected |
| E8 coalescing | 100 events | 1 event, payload residual 0 | Additive coalescing exact; non-additive overwrite mutation detected |
| E8 cascade overload (cap32, budget4/tick) | — | max queue 32, max deferred 598, backpressure 211670, processed 3020, coalesced 148, p95=141 p99=146 ticks, dropped 0 | Bounded queue under sustained cascade; deferred ledger preserves all payload; overflow-drop mutant drops 498 (residual 0.178) |
| E8 starvation (cap4096, 4 critical + 1 bg/tick) | no aging: bg max wait 156 | aging on: bg max wait 60, aged promotions 371, total 3.56 ms vs 1.24 ms | Aging fixes starvation (2.6x lower wait) but **costs 2.9x event-loop time** in this pure-queue microbench; needs budget-aware use |
| E9 combined N24/64/64 | 2.922 ms fixed | 2.787 ms adaptive (control 0.134 ms, kernel 2.532, serialize 0.029 ms; 22.4% fewer cells; 5403 cross faces; 564 wakes; 6972 B) | Modest 1.05x total gain at 22.4% work reduction; conservation 2.75e-15; combined error 1.89e-3; damage surrogate broken 1/removed 70.5 J |
| E10 churn N=32 | 0.522 ms fixed | 0.585 ms adaptive no fallback (1.13x slower; 309 switches,118 wakes); 0.522 ms with fallback at tick 100 (1.7% overhead) | Negative result for unmanaged churn; fallback restores parity within 10% criterion |
| E10 dense small N=16 | 0.628 ms fine | 0.322 ms adaptive no fallback (1.13x faster; 20 switches) | Not adverse in this setup; controller coarsened/kept activity; reported honestly |
| E10 frequent sync N=64 | 1.329 ms fine | 1.325 ms alternating 1/4 (63000 cross faces, 40000 vs 64000 cells) | Within noise; cross-level sync counters high but wall cost ~0 in 1D; no speedup claimed |
| E10 memory pressure N=256 snapshots | 0.938 ms with 12 snapshots | 0.540 ms adaptive (123888 bytes/12 calls, 12 restores) | Snapshot bytes constant; adaptive work savings dominate; no leak observed (bytes deterministic) |
| Process peak working set | — | 3.56 MB for full offline bench | Far below target RAM; GPU/VRAM NOT_RUN |

## 3. Cross-system optimization findings

- **Batching / coalescing**: additive-only coalescing is exactly equivalent
  (payload residual 0, controls); non-additive overwrite is unsafe and caught.
  Coalescing reduced 100→1 and 3168→3020 in cascade; it is not a general event
  compressor.
- **Dirty/active regions**: event-driven sleep/wake reduced cell updates 37–98%
  but wall-clock gain depends on controller cost and region count; smooth E2 at
  N=64 gained no wall time (negative). Crossover is workload/locality dependent;
  do not apply a universal controller.
- **Scratch reuse**: models reuse GridStepper buffers; allocations not dominant.
- **Stable IDs / generation / snapshot**: snapshot includes tick/pending/levels
  and checksum/version/generation; stale/alias/checksum/version mutation tests
  kill all unsafe paths. This matches existing production ZoneDisk/WMS patterns;
  no new persistence manager.
- **Bounded queues / aging**: E8 shows bounded queue + backpressure/deferred
  works without silent loss; aging is effective for starvation but adds sorting/
  bookkeeping overhead (~2.9x in pure queue microbench); use adaptive/aging only
  when priority starvation is observed. This aligns with prior SPF 3D research
  (FIFO starves required cells; aging fixes) and SAR scheduler concept.
- **Physical sleeping/wake**: offline wake predicate is physical pending-flux/
  external event only (never camera); E6 proves sleeping boundary cell wakes
  with latency ≤1 base tick and no missed interactions. Production SPH stepping
  remains OFF; production `bAsleep` is not Chaos sleep; no UE claim.
- **GPU residency / sparse fields / multigrid**: screening only; no bottleneck
  proven for GPU; GPU/RHI NOT_RUN; no sparse brick/AMG prototype added (avoids
  scope bloat and duplicates).

## 4. Ranking / recommendations

| Candidate | Verdict | Reason |
|---|---|---|
| Synchronous fixed integer-multiple multirate (E2/E4) | **ADOPT_WITH_CONDITIONS** | Exact conservation, 1.27x E2, matching accuracy; offline only; needs UE/owner gate and cross-level exchange budget |
| Event-driven physical sleep/wake + hysteresis (E1/E4/E5/E6/E9) | **ADOPT_WITH_CONDITIONS** | Gains shown in stable/reactive workloads with invariants; E2 adaptive slower and E10 churn slower without fallback; require fallback + controller cost budget |
| E3 wave adaptive energy bound | **FAIL recorded / DEFER** | L2/linear pass, survival of energy drift clause fails (0.609 vs 0.553) and wall gain small |
| Bounded event queue + additive coalescing + generation/snapshot | **ADOPT_WITH_CONDITIONS** | Exact coalescing/validation, no silent loss under cap32; aging overhead measured; no UE integration |
| TemporalClock remainder preservation in existing accumulators | **ADOPT_WITH_CONDITIONS** (handoff) | Removes 0.04 s loss in 60-frame test; production untouched; requires existing Game.Runes/SimLoad/Terrain determinism gates |
| Existing SIM-LOAD / SPH sleep-wake / ZoneDisk / Thermal | **ALREADY_IMPLEMENTED** | Do not duplicate; RD-2/RD-1 findings preserved |
| RefreshContacts stamp-dedup / SimLoadGovernor p95 scratch / MatterInteraction CVG | **DEFER** | No new bottleneck proof in this RD; require UE profile |
| SMS/structural adaptive solver, GPU/SIMD/reorder, new central manager | **REJECT/DEFER/NOT_RUN** | Physics blockers/G_f FAIL; GPU NOT_RUN; manager unneeded (REJECT) |
