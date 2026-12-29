# REPORT — SIMULATION-OPTIMIZATION-RD-2

Date: 2026-12-26. Base: `edf378e7f6949f5e3a51b5ea863ffaf34461367d` (master),
branch/worktree `terralab/simulation-optimization-rd-2` at
`C:/Users/Hasee/Desktop/projekt/Game-SimulationOptimizationRD2`.
Package: `Game/docs/R&D/SIMULATION-OPTIMIZATION-RD-2/`. Production
`Game/Source/Game` is **unchanged**.

## Executive summary

Audit confirms production SPH neighbor search is the one self-contained,
measurable CPU hot path that can be improved without touching physics or adding a
parallel system. Offline extracted-kernel prototypes deliver **1.4–2.7x** on a
single density+forces call and **1.6–7.9x** over multi-substep frames (N=128…2048)
with **bitwise-identical state** (0 ULP) and **14/14 mutations killed**. UE/UBT/
RHI/GPU are **NOT_RUN**. Production SPH stepping is OFF/blocked, so the result is a
Codex handoff behind a default-off `NeighborMode`, not production-ready code.

## Baseline audit (what already existed; not duplicated)

- **SPH**: `Runes/WaterSphCore.*`, `WaterSphNeighbors.h`, `WaterSphCoarsen.cpp` —
  pure-math core with Poly6/Tait/CFL/sleep-wake/freeze-thaw/double ledger;
  production stepping OFF (`bProbeWorldStep=false`, `Step` only under
  `WITH_DEV_AUTOMATION_TESTS`); `SPH-PRESSURE-SI-1` BLOCKED 75/79; known-red REST
  tests (3). `SPH-NEIGHBOR-2` 56/56 and cost evidence already exist.
- **SIM-LOAD**: `World/SimLoadGovernor.*` (L0–L3 ladder, p95 window, census, grain
  caps) and `World/SimLoadShard.*` (pure classifier/ledger; lab hook only) are
  IMPLEMENTED; `SIMLOAD-RHI` blocked.
- **World/fields**: `ZoneStateSubsystem`/`ZoneDisk`/`ZoneSaveGame` IMPLEMENTED
  (copper-only AM-02); `URunePhysicsWorldSubsystem::RefreshContacts` spatial
  broadphase (TSet<uint64> dedup; code comments cite 44–50 ms/refresh in forest);
  `ThermalPropagationSubsystem` + `MaterialContactReactions` IMPLEMENTED/links;
  `RuneFieldChaos` wired, `FieldResolution` pure-math with no production callers;
  `StTerrain*` implemented, GEN/PERF-ISM/TERRAIN-SUPPORT pass, lake contact gates
  blocked.
- **RD-only (not in master)**: ARS (frozen visual-only, actuator none), WMS (core+
  copper runtime, integration BLOCKED), WGS (Python-only), SAR/SPF (standalone,
  runtime not linked), SMS continuum (G_f/objective FAIL, native sources not
  built), MatterInteraction CVG (offline 27x work reduction, not integrated),
  GPU/D3D12 and SIMD/vectorized (raw/unaccepted; FP32 drift fails prior gates).
  No central manager exists; none is justified.

## What was actually improved (prototype in package only)

Baseline inefficiencies in `WaterSphNeighbors.h` / `WaterSphCore.cpp`: grid is
rebuilt separately in `ComputeDensityPressure` and `StepForces` on the same state;
`Row(i)` gathers 27 cells and sorts; density/pressure/viscosity traverse candidates
three times; density processes both directions of each unordered pair.

Prototype (`tools/sph_*.hpp`, standalone C++17, no physics edits):
- **C1+C2 (`csr_pair_symmetric`)**: one build per unchanged `(count,Pos,Radius)`,
  unique sorted candidate rows per occupied cell in CSR arrays, symmetric density
  accumulation and half-pair `(i<j)` traversal in exact lexicographic order. The
  per-target summation order matches baseline (`k<t` ascending then `k>t`
  ascending), proven and bitwise tested.
- **C3 (`verlet_skin_*`)**: skin candidate list `0.10/0.25/0.50 * maxH`, reused
  across substeps until any particle drifts `>0.48*skin`, radius/count changes, or
  fallback; exact support filtering at use. Safety inequality in
  `PHYSICAL-CONTRACTS.md`.

Measured results (i5-10200H, clang 23.1.1, single thread, medians; full data in
`BENCHMARKS.json/csv`):

| Scenario (per frame, `Step(1/60)`) | Baseline µs | C2 µs (x) | Best C3 µs (x) |
|---|---:|---:|---:|
| `kin_slow_N512` | 3331.8 | 1303.6 (2.56x) | 821.5 skin0.10 (4.06x) |
| `kin_fast_N512` | 6407.4 | 2155.9 (2.97x) | 1706.2 skin0.10 (3.76x) |
| `kin_slow_N2048` | 29773.3 | 5862.6 (5.08x) | 3747.6 skin0.10 (7.95x) |
| `kin_fast_N2048` | 63632.2 | 12780.2 (4.98x) | 9910.3 skin0.10 (6.42x) |
| `pressure_N512` (Tait 2000) | 24556.8 | 9028.2 (2.72x) | 6703.1 skin0.10 (3.66x) |
| `pressure_N2048` | 218712.2 | 42088.6 (5.20x) | 33733.5 skin0.25 (6.48x) |

Static single-call density+forces: uniform 512 1.04 ms -> 0.74 ms (1.41x) /
0.78 ms (1.34x); uniform 4096 19.64 ms -> 12.20 ms (1.61x) / 11.70 ms (1.68x);
variable 512 2.90 ms -> 1.86 ms (1.56x) / 1.60 ms (1.81x). Candidate checks drop
76,160 -> 45,696 (C2) / 27,384 (C3) on uniform 512; 254,720 -> 152,832 / 48,411 on
variable 512. Grid builds per same-state call pair: 2 -> 1.

**Resources saved (offline CPU, extracted kernel):** pressure_N512 ~15.5 ms/frame
(C2) / ~17.9 ms/frame (C3); pressure_N2048 ~176.6 ms/frame (C2) / ~185 ms/frame
(C3). Not a UE/RHI FPS claim.

**Negative result kept:** dense all-coincident clusters regress with skin:
dense_128 0.927x, dense_512 0.967x (O(N²) pair list/build overhead); C2 still
1.108x/1.116x. C3 needs a memory cap and automatic C2 fallback.

**Contract checks:** golden brute-vs-baseline density/forces bitwise true; all
10 static layouts + 9 dynamic scenarios parity true every compared frame (all
fields bitwise `FirstStateDiff` + `HashState`); 14/14 mutants killed (drop pair,
duplicate pair, wrong H, reverse order, swapped sign, omit self, no radius check,
no displacement check, too-small skin), 2 unmutated controls pass. Tolerance: 0 ULP.

## Remaining bottlenecks

- Offline after C2/C3: Poly6 kernel arithmetic and force passes (O(N·k)) dominate;
  C3 rebuild frequency on fast/expanding flow remains the tunable cost.
- In production today SPH stepping is OFF; the real hot path is the R3A profile:
  p95 frame ~199 ms at 182 bodies, Tickables p95 177.93–186.72 ms, 7382
  candidates/1000 pairs; `RefreshContacts` historically 44–50 ms/refresh in the
  forest. Stamp-dedup + precomputed Lo/Hi is the next UE-profiled candidate
  (handoff only, not implemented).
- `SimLoadGovernor::ComputeWindowP95Ms` allocates/sorts a TArray per frame —
  micro-cost, not proven bottleneck; DEFER.
- GPU/RHI not measured; prior unaccepted D3D12 raw evidence showed per-step
  transfer 48.4 ms vs persistent 0.295 ms — per-frame CPU<->GPU transfers are risky.
- Cross-system ARS/WMS/WGS/SAR/SPF exchange cannot be measured because those
  systems are not linked into master; no central manager (**REJECT**).

## Verdicts

| Candidate | Verdict | Reason |
|---|---|---|
| C1+C2 CSR + half-pairs | **ADOPT_WITH_CONDITIONS** | Exact (0 ULP), offline wins proven; needs UE run, Probe.Trace/Count baseline routing and explicit `SubstepRebuild` build-count decision |
| C3 Verlet skin 0.10 | **ADOPT_WITH_CONDITIONS** | Additional slow/fast drift gain, 14/14 mutants; needs memory/dense cap; enable Mode 1 first |
| RefreshContacts stamp dedup | **DEFER** | Likely useful; not prototyped, foreign zone + UE profile needed |
| SimLoadGovernor p95 scratch | **DEFER** | Microseconds, no bottleneck evidence |
| MatterInteraction CVG/active-edge | **DEFER** | Offline RD-1 only (27x), needs UE profile + owner |
| SMS matrix-free/FEM/PD | **DEFER / REJECT until physics** | G_f/objective FAIL 12.8–50%, affine fail 14.7%; optimization would mask defects |
| GPU/SIMD/reorder | **DEFER / NOT_RUN** | No GPU run; prior FP32 drift fail; 6 GB VRAM |
| New central manager / parallel solver | **REJECT** | Unlinked systems do not need it; mandate forbids parallel engine |
| Existing SIM-LOAD/SimLoadShard/ZoneState/thermal | **ALREADY_IMPLEMENTED** | Do not duplicate; change only via separate gate |

## HANDOFF and unverified items

`INTEGRATION-HANDOFF.md` specifies exact files/symbols (`WaterSphNeighbors.h`,
`WaterSphCore.h/.cpp`, `WaterSphNeighborCost.cpp`, `WaterSphNeighborTests.cpp`),
integration order, `NeighborMode` 0/1/2 (default 0), fallback/Probe rules,
required UE parity + mutation tests, C3 memory guard, and one-switch rollback.
Production remains untouched on branch `terralab/simulation-optimization-rd-2`.

Final verdict split: **CPU RD PASS**; **UE integration NOT_RUN**; **GPU/RHI
NOT_RUN**; **production readiness PARTIAL** (handoff/prototype only, SPH stepping
still OFF/blocked, known-red REST unchanged); **independent review BLOCKED_REVIEW**.
Unverified: UE FMath bitwise parity, real R3A Tickables profile, cross-system
exchange costs for unlinked systems, RHI visuals, peak VRAM/GPU, long-run error
accumulation in UE (offline covered static scenes and 3–10-frame dynamic runs with
CFL substeps; the 120-frame UE test remains mandatory in the handoff).
