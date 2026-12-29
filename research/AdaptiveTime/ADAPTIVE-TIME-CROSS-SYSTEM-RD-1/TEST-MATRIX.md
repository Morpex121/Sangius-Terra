# TEST-MATRIX — ADAPTIVE-TIME-CROSS-SYSTEM-RD-1

## Scenario coverage (Gate D mandatory E1–E10)

| ID | Workload (offline surrogate) | Variants / key result | Acceptance |
|---|---|---|---|
| E1 | stable uniform T=300, N=256, 2000 ticks, insulated | fixed_fine 10.40 ms; fixed_coarse4 5.59 ms; adaptive_event 3.27 ms (3.18x, 98.5% fewer cell updates, control 0.368 ms), error 0, conservation 0, no drift | PASS gain; A12 |
| E2 | two-step cosine conduction N=64, analytic cosine + 4×-finer ref, 100 s | fixed_fine 2.66 ms (max err 1.71e-4 K); fixed_coarse4 1.45 ms (8.55e-4 K); multirate_1_2 2.31 ms; multirate_1_4 2.10 ms (1.268x, err 8.36e-4 K, conservation 4.7e-16); adaptive 2.71 ms (0.984x, work reduction 11.5% <20%, err 2.46e-3 K) | A4 PASS; multirate A12 PASS; adaptive controller FAIL gain (DEFER) |
| E3 | periodic acoustic impulse N=128, 600 ticks, 4×-finer ref | fixed_fine 2.00 ms (L2 29.5 Pa, drift 0.622); fixed_coarse4 1.01 ms (171 Pa, 0.553); multirate_1_4 1.58 ms (97.8 Pa); adaptive_event 1.84 ms (L2 59.1 Pa=0.59%, work reduction 37.1%, control 0.17 ms, drift 0.609) | L2/linear PASS; **energy drift clause FAIL** (0.609 > 0.553); gain second clause PASS; conditional |
| E4 | phase heat/melt/cool/freeze N=32, 400 ticks, external +200k J then −200k J | fixed_fine 0.315 ms (peak liquid 0.429 kg, final 0, err 0.257 K); fixed_coarse4 0.175 ms (0.547 K); multirate_1_2 0.272 ms (same accuracy as fine); adaptive 0.252 ms (1.248x, work −67.6%, control 0.037 ms, err 0.272 K, conservation 1.3e-16) | A6 PASS |
| E5 | reaction A→B front N=128, 200 ticks, 4×-finer ref | fixed_fine 0.911 ms (L2 2.43e-3); fixed_coarse4 0.357 ms (1.24e-2); adaptive_global 0.639 ms (1.426x, L2 2.88e-3, control 0.013 ms); adaptive_event_sleep 0.653 ms (1.395x, L2 2.43e-3, work −40.6%) | A7 PASS positivity/stoich/heat/front |
| E6 | event in sleeping cell at chunk boundary (cell 15), N=32/64 wave + EventQueue | fixed_awake 0.665 ms; event_driven_sleep 0.538 ms (1.234x, work −58%, control 0.074 ms); 2 external events processed at exact due ticks, 181 wake events, L2 0.36% amp, max 0.84%, linear inv 6.8e-16, energy diff 19.8% reported | A8 PASS |
| E7 | Active/Remote snapshot, save/load, replay, migration, stale/corrupt/version | snapshot_replay & evict_restore_migrate parity true/hash equal, 2644 B N=64, serialize 0.013 ms; stale generation, corrupt checksum, bad version all rejected (parity true) | A9 PASS |
| E8 | coalescing, cascade overload cap=32 budget=4, starvation aging | coalescing 100→1 residue 0; cascade cap 32, deferred 598, backpressure 211670, p95/p99 141/146, dropped 0, parity true; aging bg wait 60 vs no-aging 156; overflow drop mutant 498 dropped/residual 0.178 | A10 PASS; negative variants kept |
| E9 | combined thermal phase + reaction + acoustic + damage surrogate + snapshot at tick 300, N=24/64/64, 600 ticks | fixed_fine 2.92 ms; adaptive_event 2.79 ms (1.049x, work −22.4%, control 0.134 ms), combined error 1.89e-3, conservation 2.75e-15, serialize 6972 B ×3, parity true, damage broken 1/removed 70.5 J | invariants PASS; A12 work second clause PASS; surrogate marked NOT_SMS |
| E10 | adverse: dense small N, rapid wake/sleep churn, frequent sync, memory pressure snapshots | dense N=16 adaptive 1.129x faster (not adverse); churn adaptive **slower** (fixed/adaptive 0.883 => adaptive 1.13x slower), fallback tick 100 overhead 1.74% ≤10% pass; frequent sync 1.001x neutral (63000 cross-level faces, 40000 vs 64000 cell updates); memory snapshot N=256 123888 B/12 calls, adaptive 1.81x faster | A13 fallback PASS; negative churn documented |

## Mutation / negative-contract tests (`evidence/mutations-raw.ndjson`)

18 mutants + 10 positive controls, **18/18 detected, 10/10 controls pass**:

| Category | Mutants (all detected) | Positive control |
|---|---|---|
| adaptive_time | missed_flux, double_flux, wrong_dt, drop_pending, reverse_in_place_order, lost_time_remainder, wrong_wake_never, wrong_wake_wrong_cell | control_thermal_stepper, control_temporal_clock_remainder |
| cross_system | non_additive_coalescing, order_reverse_tie, queue_overflow_drop, queue_starvation_no_aging, missed_boundary_event, event_due_tick_shift, stale_generation_accepted, checksum_corruption_accepted, snapshot_alias_live_overwrite, bad_version_accepted | control_coalescing_additive, control_event_order, control_queue_aging, control_boundary_event_wake, control_stale_generation_rejected, control_checksum_rejected, control_snapshot_no_alias, control_version_rejected |

Note: `reverse_face_order` was tested and in 1D with two adjacent faces per cell
is bitwise commutative in this floating accumulation (no difference); the order
contract is instead exercised by the EventQueue tie-order mutant
`order_reverse_tie` (detected). Mutation `snapshot_alias_live_overwrite`
models aliasing by copying live U into the captured snapshot after a live
mutation; normal snapshot hash is unchanged, mutant hash differs. The
`drop_pending` mutant uses a two-region level 1/4 thermal scene so cross-level
pending is non-zero.

## Convergence (A15)

| Scenario | Coarse error vs reference | Fine error vs reference | Ratio |
|---|---:|---:|---:|
| E2 thermal max error (K) | 8.55e-4 (dt 0.2) | 1.71e-4 (dt 0.05) | 5.0x reduction |
| E4 phase max error (K) | 0.547 (dt 2.0) | 0.257 (dt 0.5) | 2.1x reduction |
| E5 reaction L2 | 1.24e-2 (dt 0.01) | 2.43e-3 (dt 0.0025) | 5.1x reduction |

Monotone in all three available families; no formal order-of-accuracy claim for
the explicit phase/reaction split.

## Test status split

- CPU offline RD tests: **PASS** (18/18 mutants, 10/10 controls, A1–A15 evaluated).
  Recorded FAIL: A5 quadratic-energy drift clause (0.609 vs coarse 0.553);
  recorded negative gain: E2 adaptive (0.984x, work reduction 11.5%).
- UE automation: **NOT_RUN** (no UBT/editor; no source changes to test).
- GPU/RHI: **NOT_RUN**.
- Independent review: **BLOCKED_REVIEW**.
- Package self-check: `tests/test_package.py` (validates deliverables, JSON,
  raw hashes, acceptance flags, mutants/controls, manifest, production-source
  diff empty).
