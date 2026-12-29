# REPORT — ADAPTIVE-TIME-CROSS-SYSTEM-RD-1

Date: 2026-12-26. Base `edf378e7f6949f5e3a51b5ea863ffaf34461367d` (master);
branch `terralab/adaptive-time-cross-system-rd-1`; sparse worktree
`C:/Users/Hasee/Desktop/projekt/Game-AdaptiveTimeRD1`.
Package `Game/docs/R&D/ADAPTIVE-TIME-CROSS-SYSTEM-RD-1/`.
**Production `Game/Source/Game` unchanged.** Continues RD-2 (`ab4f3497`) without
repeating C1/C2/C3 research or enabling production SPH stepping.

## Executive summary

Audit mapped eight independent production time/state domains and the existing
sleeping/budget/hysteresis/persistence mechanisms. Offline C++17 prototypes on
existing contracts implement synchronous integer-multiplier multirate stepping,
hysteresis adaptive step selection with physical wake, bounded event queue with
additive coalescing/aging/generation, exact time remainder, and snapshot/Active-
Remote migration. Results are mixed by design and honest:

- **Positive offline gains**: E1 adaptive 3.18× (98.5% fewer cell updates);
  E2 fixed multirate_1_4 1.268× (conservation 4.7e-16, accuracy bound pass);
  E4 adaptive 1.248× (67.6% less work, true melt/freeze peak 0.429 kg → 0,
  conservation 1.3e-16); E5 adaptive 1.426×/1.395× (positivity, stoichiometry
  5.6e-16, heat ledger 3.7e-15); E6 boundary event 1.234× (58% less work, exact
  due ticks, wake latency ≤1 base tick, linear inv 6.8e-16); E7 snapshot
  2644 B/0.013 ms hash-exact; E8 coalescing residual 0, bounded queue cap 32,
  deferred 598, dropped 0, starvation background wait 60 (aging) vs 156 (no
  aging); E9 combined 1.049× with 22.4% less work, conservation 2.75e-15.
- **Recorded negatives**: E3 wave adaptive L2 passes (0.59% amplitude) and
  linear invariants are exact, but **quadratic energy drift 0.609 > fixed-coarse
  0.553 fails A5**; E2 adaptive at N=64 is 0.984× (controller overhead 0.115 ms)
  with only 11.5% work reduction; E10 rapid wake/sleep adaptive is **1.13× slower**
  without fallback (309 switches/118 wakes), fallback at tick 100 gives 1.7%
  overhead ≤10%; E8 aging costs ~2.9× pure queue-loop time (3.56 vs 1.24 ms).
- **Verification**: 18/18 mutants killed (missed/double flux, wrong dt, dropped
  pending, order, remainder loss, wrong/missing wake/event, stale generation,
  checksum/version, alias, non-additive coalescing, overflow drop, starvation,
  in-place order), 10/10 positive controls pass. Max conservation rel 1.21e-14;
  max linear invariant rel 3.7e-15; peak working set 3.56 MB.

## Gate A — audit

`ALGORITHM-MATRIX.md` documents production owners: `UGameTimeSubsystem` (1 s
timer); `URunePhysicsWorldSubsystem` (1/60 s accumulator, 0.25 s backlog, 8
steps, `DroppedSteps`, broadphase 0.1 s, radiation 0.05 s); real FTimer 0.25 s
thermal/contact/wind/focus; wall-clock SimLoadGovernor; per-frame lake actor
tick; Chaos PreSolve/RuneFieldChaos callbacks; event-driven ZoneState/ZoneDisk;
WaterSph frame sleep counters. Existing: SIM-LOAD ladder/hysteresis/cooldown/p95/
census, SimLoadShard pure ledger, Sim-LOD tiers/importance, WaterSph CFL/sleep/
wake/freeze-thaw (stepping OFF, known-red REST 3), contact graph/enthalpy/
reactions, ZoneDisk version/checksum/quarantine, terrain LOD/ISM/support.
RD-only (not linked): ARS, WMS, WGS, SAR, SPF, MatterInteraction CVG,
WorldSimulation event-driven, AdaptivePrecision, Water RD-3, SMS, GPU, RD-2.
Prior DEFERs (RefreshContacts stamp-dedup, SimLoadGovernor p95 scratch,
MatterInteraction CVG) remain **DEFER**: no new UE profile/bottleneck proof.

## Gate B/C — prototypes and cross-system profile

`TIME-CONTRACTS.md` and `CROSS-SYSTEM-PROFILE.md` define: single integer base
clock; cell/region level multipliers 1/2/4/0; face processed at faster endpoint
cadence with equal/opposite conservative delta, pending exact on slower/sleeping
due/wake; stability-bounded levels; immediate refine / hysteresis coarsen with
`DownRatio`, `HoldControls`, `MinDwell`; physical wake only via pending flux or
external event; deterministic face/cell and `(priority, dueTick, seq)` order;
exact due-tick events; bounded queue/backpressure/deferred ledger; additive-only
coalescing; snapshot includes tick/U/pending/level + version/checksum/generation.
E3 linear invariants are exact; quadratic Rusanov energy is dissipative and
reported (no energy claim for this surrogate). No global shared mutable state,
no new central manager; ARS/WMS/WGS/SAR/SPF are unlinked so runtime cross-system
exchange is **NOT_APPLICABLE**; only local surrogate queue/controller/snapshot/
cross-level counters were measured.

## Gate D — experiments (offline, i5-10200H, clang 23.1.1 single thread)

| ID | Variant key | Total ms | Work change | Accuracy / physics | Verdict notes |
|---|---|---:|---|---|---|
| E1 | adaptive_event vs fixed_fine | 3.27 vs 10.40 | cells 7,936 vs 512,000 (−98.5%) | error 0, drift 0, cons 0 | 3.18×; control 0.368 ms |
| E2 | multirate_1_4 vs fixed_fine | 2.10 vs 2.66 | cells 80k vs 128k (−37.5%) | max err 8.36e-4 K; coarse 8.55e-4 K; cons 4.7e-16 | 1.268×; analytic max 6.9e-4 K |
| E2 | adaptive vs fixed_fine | 2.71 vs 2.66 | cells 113k vs 128k (−11.5%) | max err 2.46e-3 K (pass bound) | **0.984× negative**; control 0.115 ms |
| E3 | adaptive_event vs fixed_fine | 1.84 vs 2.00 | cells 48k vs 77k (−37.1%) | L2 0.59% amp; lin 1.2e-16; drift 0.609 vs coarse 0.553 | L2/lin pass; **energy clause FAIL** |
| E4 | adaptive vs fixed_fine | 0.252 vs 0.315 | cells 4.1k vs 12.8k (−67.6%) | peak liquid 0.429 kg → final 0; err 0.272 K; cons 1.3e-16 | 1.248×; control 0.037 ms |
| E5 | adaptive_global / event_sleep | 0.639 / 0.653 vs 0.911 | −38.5% / −40.6% | min species ≥0; stoich 5.6e-16; heat 3.7e-15; front 0 cells | 1.426× / 1.395× |
| E6 | event_driven_sleep vs fixed_awake | 0.538 vs 0.665 | cells 9.7k vs 23k (−58%) | L2 0.36%; max 0.84%; lin 6.8e-16; 181 wakes; 2 events exact due; energy diff 19.8% vs awake reported | 1.234×; control 0.074 ms |
| E7 | snapshot/replay/migrate/reject | 2644 B; serialize 0.013 ms | — | all parity true; stale/corrupt/version rejected | PASS |
| E8 | cascade cap32/budget4; starvation aging | 10.1 ms cascade; 3.56 vs 1.24 ms starvation | max queue 32, deferred 598, p95/p99 141/146, dropped 0; bg wait 60 vs 156 | coalescing 100→1 residual 0; overflow drop 498 residual 0.178; aging overhead ×2.9 | PASS A10; tradeoff reported |
| E9 | adaptive_event vs fixed_fine | 2.787 vs 2.922 | cells 70.8k vs 91.2k (−22.4%) | combined err 1.89e-3; cons 2.75e-15; serialize 6972 B; damage surrogate broken 1/rem 70.5 J | 1.049×; SURROGATE_NOT_SMS |
| E10 | dense N=16; churn N=32; fallback; sync; snapshots | dense 0.322 vs 0.628; churn 0.585 vs 0.522; fallback 0.522 vs 0.522 | churn 309 switches/118 wakes; sync 63000 cross faces; snapshots 123888 B/12 calls | churn adaptive **1.13× slower**; fallback overhead 1.7%; dense 1.13× faster; sync 1.001×; memory 1.81× | negative kept; fallback pass A13 |

Acceptance (`ACCEPTANCE.md`, pre-registered; two design-time amendments recorded
with rerun): A1, A2/A3, A4, A6, A7, A8, A9, A10, A13 fallback, A14, A15 pass;
A5 energy clause FAIL (recorded); A12 per candidate: E1/E2-multirate/E4/E5/E6/
E9 useful gain by speed or work reduction≥20% with scheduler cost reported;
E2 adaptive fails gain (0.984×, 11.5% work reduction <20%); E3 conditional
(work/l2 pass, energy FAIL, wall gain small); E10 churn no-fallback negative.

## Verdicts

| Candidate | Verdict | Reason |
|---|---|---|
| Synchronous fixed integer-multiple multirate (E2/E4) | **ADOPT_WITH_CONDITIONS** | Conservative, accurate at 1.27× E2 / matching E4 accuracy; offline only; needs UE/owner gate and cross-level budget |
| Event-driven physical sleep/wake + hysteresis (E1/E4/E5/E6/E9) | **ADOPT_WITH_CONDITIONS** | Gains with conservation; but E2 small-N adaptive slower, E10 churn slower, E3 energy caveat; requires fallback + controller cost budget + regime gating |
| Bounded event queue + additive coalescing + generation/snapshot | **ADOPT_WITH_CONDITIONS** | Exact additive coalescing/no silent loss/cap32; aging overhead 2.9×; snapshot lacks event-tail serialization (limitation) |
| TemporalClock exact remainder in existing accumulators | **ADOPT_WITH_CONDITIONS** (handoff only) | Removes 0.04 s/60-frame loss; production untouched; existing determinism gates required |
| E3 wave energy accuracy | **DEFER / FAIL recorded** | L2 and linear residuals pass; quadratic energy drift fails bound |
| E2 adaptive small-N controller / E10 churn no-fallback | **DEFER** | Negative results: 0.984× and 1.13× slower; fallback fixes churn overhead to 1.7% |
| Existing SIM-LOAD/SIM-LOAD shard/SPH sleep-wake/ZoneDisk/Thermal | **ALREADY_IMPLEMENTED** | Do not duplicate |
| RefreshContacts stamp-dedup / SimLoadGovernor p95 scratch / MatterInteraction CVG | **DEFER** | No new UE bottleneck proof |
| SMS continuum adaptive, GPU/SIMD/reorder | **DEFER/REJECT/NOT_RUN** | Physics G_f/affine FAIL; GPU NOT_RUN; no energy/VRAM claim |
| New central manager / parallel scheduler/engine | **REJECT** | Unlinked systems; eight owners exist; mandate forbids duplication |

## Handoff and unverified

`INTEGRATION-HANDOFF.md` lists exact production files/symbols for the minimal
remainder-accumulator candidate, feature flags (AdaptiveTime.Enable default 0,
one-switch rollback), dependencies, minimal order, acceptance tests, and what
must **not** be implemented (central manager, production SPH stepping/CFL/EOS/
REST, ARS/SAR/SPF/SIM-LOAD rewrite, GPU/FEM/sparse fields, E9 damage as SMS).
Unverified: UE build/tests/RHI/GPU (all NOT_RUN), UE bitwise determinism after
integration, real R3A Tickables/broadphase profile, target 6 GB VRAM peak,
long-run UE convergence, event-tail serialization in snapshot, true SMS physics,
runtime cross-system exchange for unlinked ARS/WMS/WGS/SAR/SPF. Final split:
CPU RD **PASS with recorded negatives**; UE integration **NOT_RUN**; GPU/RHI
**NOT_RUN**; production readiness **PARTIAL**; independent review
**BLOCKED_REVIEW**.
