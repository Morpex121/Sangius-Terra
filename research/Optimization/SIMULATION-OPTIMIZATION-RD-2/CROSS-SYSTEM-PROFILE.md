# CROSS-SYSTEM-PROFILE — SIMULATION-OPTIMIZATION-RD-2

## Scope reality check

The requested cross-system exchange matrix spans ARS, SPH, SMS, WMS, SAR/SPF,
fields and World Simulation. On the production base SHA `edf378e7`:

- **ARS, WMS, WGS, SAR, SPF are not linked into `Game/Source/Game`** (no production
  references for `ArsStaticVisualBackend`, `ArsSpatial`, `WmsCopperRuntime`,
  `AdaptiveController`, `WorkScheduler`, SPF headers). Therefore there is **no
  runtime exchange cost to measure between them and the production game** today.
  Inventing one would be a parallel-engine exercise, forbidden by the mandate.
- **Production systems that do exist and are linked:** `WaterSph::FCore` via
  `URuneShallowWaterSubsystem` (stepping OFF by default, only `StepSleep`/volume
  tick in production), `USimLoadGovernorSubsystem`, `URunePhysicsWorldSubsystem`
  contact broadphase, `UThermalPropagationSubsystem`, `ZoneStateSubsystem`/`ZoneDisk`,
  `StTerrain*`, `SliceRouter`/`FractureGC`. Prior offline RD packages for SMS,
  ARS, WMS, WGS, SAR, SPF, MatterInteraction and WorldSim still live only in their
  worktrees; see `ALGORITHM-MATRIX.md` and `REFERENCE-MAP.md`.

This document separates **measured in this session** (offline CPU microbenchmarks)
from **prior evidence** (read from existing reports, not rerun here) and
**NOT_RUN** (UE/RHI/GPU).

## Production call edges and known cost (static audit)

| Seam | Direction / frequency | Work done / allocations / conversions | Status in this session |
|---|---|---|---|
| `URuneShallowWaterSubsystem` <-> `WaterSph::FCore` | Per frame (production): `StepSleep`, fluid LOD/tick; full `Step` only `WITH_DEV_AUTOMATION_TESTS && bProbeWorldStep` (`RunePhysicsWorldSubsystem.cpp:385-392`) | Production SPH stepping is OFF. When enabled, `Step` calls `ComputeDensityPressure` + `StepForces` per CFL substep; each call allocates a fresh `FNeighborGrid` (TMap Head, arrays, per-cell Ordered sort), row cache only consecutive same-cell particles | Offline CPU measured: see `BENCHMARKS.json`; UE/RHI **NOT_RUN** |
| `USimLoadGovernorSubsystem` -> `URuneShallowWaterSubsystem` / `FCore` | Every game tick `FeedFrameMs`; census every 0.5 s (<=2000 primitive comps/call); cap transitions level 0..3 | `ComputeWindowP95Ms` allocates `TArray<float> Values`, reserves up to 2048 and sorts window each frame; cap apply calls `Core.EnforceCaps()` (merge ledger); no IPC/GPU transfer | Static audit only; micro-cleanup candidate (scratch/selection) not measured; **DEFER** |
| `URunePhysicsWorldSubsystem::RefreshContacts` | Broadphase period 0.1 s (`BroadphasePeriodSeconds`), fixed-step body iteration | Builds `TMap<FIntVector,TArray<int32>>` expanded cells (span cap 4/axis, cells 100-2000 cm), TSet<uint64> Seen dedup, Keys vector, cap `MaxCachedPairs=1000` rotating drop; recomputes Lo/Hi per body twice | Prior evidence: code comments cite 44-50 ms/refresh forest worst case; R3A PERF.md p95 ~199 ms frames at 182 bodies, Tickables p95 177.93-186.72 ms, 7382 candidates/1000 pairs; **first UE profiling target** |
| `UThermalPropagationSubsystem` / `UMaterialStateComponent` | Chaos PreSolve callback queues contact constraints; `PropagateHeat` timer 0.25 s; `MaterialContactReactions` O(N^2) registered-loop capped `MaxSpreadSourcesPerTick=24` | Persistent ContactGraph sorted uid pairs; only NEAR contacts exchange; `UpdateThermalNodes` over registered bodies; no explicit conversion allocation measured here | Prior RD-1 offline result: event-driven control-volume graph 27.06x work reduction / p50 4.85 vs 17.32 ms, not integrated; production gate FI1-FI3 pass; UE profile **NOT_RUN** |
| `ZoneStateSubsystem` / `ZoneBodyPersistence` -> disk | Cut finish `SliceRouter::FinishCut -> CommitCut`; copper-only accepted (AM-02) | Live snapshot, FNV-1a footer, temp+MoveFileExW replace; no cross-actor copy into other systems | Not a per-frame path; no change; serialization cost NOT measured |
| `SimLoadShard::BuildBatch` | Pure logic; only `Levels/MaterialLabSliceBody.cpp` hook | TArray classes/routed/dust ledger; no production FractureGC/SliceRouter wiring | Not on hot path; no change |
| `RuneFieldChaos` / `FieldResolution` | `RunePhysicsComponent` field pre/post callbacks; `FieldResolution` only tests | SI profile + quintic window, controllers sticky revocation; no sparse bricks/AMR/GPU buffer | No production AMR to optimize; 44 rune canon untouched |
| ARS / WMS / WGS / SAR / SPF <-> production | **No seam on master** | No ownership/dirty contract exists at runtime | **NOT_APPLICABLE / NOT_RUN**; do not add central manager |

## Measured offline CPU costs (this session)

Measured with `tools/sph_opt_bench.exe` on i5-10200H, clang 23.1.1, single thread;
full raw rows in `BENCHMARKS.csv`/`BENCHMARKS.json`. These measure the extracted
WaterSph neighbor/force kernel, not UE rendering or Chaos.

| Scenario (per frame, `Step(1/60)`) | Baseline us/frame | CSR pair symmetric (C2) | Best Verlet skin | Speedup |
|---|---:|---:|---:|---:|
| `kin_slow_N512` | 3331.8 | 1303.6 | 821.5 (skin 0.10) | 4.06x |
| `kin_fast_N512` | 6407.4 | 2155.9 | 1706.2 (skin 0.10) | 3.76x |
| `kin_slow_N2048` | 29773.3 | 5862.6 | 3747.6 (skin 0.10) | 7.95x |
| `kin_fast_N2048` | 63632.2 | 12780.2 | 9910.3 (skin 0.10) | 6.42x |
| `pressure_N512` (production Tait) | 24556.8 | 9028.2 | 6703.1 (skin 0.10) | 3.66x |
| `pressure_N2048` | 218712.2 | 42088.6 | 33733.5 (skin 0.25) | 6.48x |

Static one-call density+forces (`ComputeDensityPressure` then `StepForces(1e-4)`) at
N=512 uniform: baseline 1.04 ms -> C2 0.74 ms (1.41x), Verlet 0.78 ms (1.34x);
N=4096 uniform: 19.64 ms -> 12.20 ms (1.61x), 11.70 ms (1.68x). Candidate checks
drop from 76,160 to 45,696 (C2) / 27,384 (V) on uniform 512, and from 254,720 to
152,832 / 48,411 on variable 512. Dense layouts are a **negative result** for skin
(0.93x at dense 128, 0.97x at dense 512; C2 still 1.11x).

Cross-check with existing UE evidence (`Game/docs/SPH-NEIGHBOR-2.csv`, prior session,
not rerun): `Water.Neighbor.FrameCost` world N=512 on same CPU baseline frame median
~21.98 ms with 8 steps/32 substeps and ~2.86 ms optimized/probe configuration;
LayoutCost uniform 512 1.76 ms; our extracted baseline uniform 512 1.04 ms and
pressure_N512 24.56 ms/frame are the same order of magnitude, supporting the
extraction's realism.

## Cross-system overhead assessment

- **Representation changes inside SPH:** baseline builds a grid twice per same-state
  pair of calls (density + forces) and traverses candidate rows 3 times (density,
  pressure, viscosity). C1/C2 collapses this to one cell-row build and symmetric
  half-pair traversals; C3 adds a skin list reused across substeps. This is an
  *intra-system* exchange reduction, not a new cross-system manager.
- **Existing dirty/ownership contracts are sufficient:** `WaterSph::FCore` owns its
  particle array and coarsen cache (`SearchMatches` snapshot); `ZoneState` owns
  persistence; SIM-LOAD owns budget ladder; ARS/WMS/SAR/SPF are not linked. No
  evidence exists that a central dirty-tracking manager is needed; recommend
  **REJECT** new manager and keep seams local.
- **Allocation/transfer observations:** C2/C3 reuse persistent vectors (grid, rows,
  pair list, scratch density/accel) but in the prototype `std::unordered_map` still
  allocates nodes per rebuild; allocation counts in `BENCHMARKS.csv` are reported
  honestly (some rows C2 > baseline calls at small N because of dual containers).
  The benefit shown is algorithmic (fewer builds/candidates/sorts), not allocator
  micro-tuning. UE transfer/VRAM peak is **NOT_RUN**.
- **Prior GPU evidence (not accepted here):** D3D12PhysicsCompute worktree (untracked
  raw evidence, incomplete report) recorded thermal N=32768 persistent GPU 0.295 ms
  vs CPU-only 9.49 ms but per-step upload/dispatch/readback 48.4 ms (164x slower)
  and separate submit 17.3x slower than batched. Treated as unaccepted RD evidence;
  no GPU job ran in this session. Implication: do not add per-frame CPU<->GPU
  transfers for small batches; keep CPU scalar C1/C2/C3 path first.
- **Next profiling target in UE (for Codex):** R3A `PERF.md` shows p95 frame
  ~199 ms with 182 bodies, `Tickables` p95 177.93-186.72 ms, 7382 candidates/1000
  pairs. That is where a UE profile should go before any world-contact or fire-spread
  optimization; our SPH prototype matters when production SPH stepping is unfrozen.

## Ranking of hypotheses (expected benefit / risk / cost)

| Rank | Hypothesis | Expected benefit | Risk | Cost / status |
|---|---|---|---|---|
| 1 | C1+C2 CSR cell-row cache + symmetric half-pairs | 1.4-2.7x single-call, 2.0-5.2x multi-step in extracted kernel; bitwise exact | Low-medium: touched protected SPH file; Probe.Builds/Pairs semantics must be kept for tests | Prototype done offline; **ADOPT_WITH_CONDITIONS** |
| 2 | C3 Verlet skin 0.10 (small) | Additional 1.2-1.6x in slow drift; helps only when reuse; exact with invalidation | Medium: memory O(pairs), dense negative result, invalidation bugs; needs cap + auto-disable | Prototype done; mutations kill; **ADOPT_WITH_CONDITIONS** |
| 3 | `RefreshContacts` stamp dedup + precomputed Lo/Hi | Likely removes TSet hash cost at 182-body/broadcast worst case; exact pair order | Medium: production foreign zone + UE perf unmeasured | **DEFER** to UE profile; handoff candidate |
| 4 | SimLoadGovernor p95 scratch/nth_element | Microseconds/frame; preserves value | Low | **DEFER** (not bottleneck evidence) |
| 5 | MatterInteraction CVG / thermal active edge batching | Up to ~27x work reduction in RD-1 offline | Medium-high: physics/owner calibration; production uses contact graph | **DEFER** until UE profile + owner |
| 6 | GPU / SIMD / GPU neighbor lists | High potential on 3060 but per-step transfer dominates evidence; FP32 drift fails precedents | High: RHI, VRAM 6GB, not runnable here | **DEFER / NOT_RUN** |
| 7 | SMS continuum matrix-free/FEM optimization | Blocked on physics G_f/objective failures | High: would mask physics | **REJECT** until physics passes |
| 8 | New central manager for ARS/WMS/SAR/SPF | No linked runtime exists | High complexity | **REJECT** |

## Honest status

- Measured CPU RD: **PASS** for offline extracted kernel.
- Measured UE/UBT/RHI/GPU: **NOT_RUN**.
- Cross-system runtime measurement among unlinked RD systems: **NOT_APPLICABLE**.
- Production readiness: **PARTIAL** (handoff only); independent review **BLOCKED_REVIEW**.
