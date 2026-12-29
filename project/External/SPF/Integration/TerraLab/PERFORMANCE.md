# TerraLab Handoff — Performance and Budgets

**Gate:** `SPF-INTEGRATION-READINESS-1`  
**Methodology:** actual raw wall-clock measurements only. Native in-process benchmarks use MSVC Release (C++17), warmup 5 + repeats 30, single thread; memory is Windows process working/peak set bytes, `allocation_counter = NOT_MEASURED_STDLIB`, per-operation allocation bytes **NOT_MEASURED**. Python stages use `time.perf_counter` wall ms, peak Python `tracemalloc` bytes (separate metric, not directly comparable to native process working set). CLI subprocess memory is `NOT_MEASURED_SUBPROCESS_WALL_ONLY` (startup/JSON separated where measured). UE measurements are separate (`Evidence/spf-ue-runtime-validation-benchmark-raw.json`), not full Insights/GPU trace; `UE_SPEEDUP=NOT_MEASURED`.

**Host/toolchain observed:** Windows 10.0.19045 x64, 8 logical CPUs, `Intel64 Family 6 Model 165 Stepping 2, GenuineIntel`; compiler MSVC `19.51.36260.0` (`compiler_msvc=1951` in raw evidence), CMake `4.3.1-msvc1`. Historical pack raw files embed `compiler_msvc=1951`/threads=1 where available; CPU model was not embedded in historical raw JSON, so the CPU column is the Gate C preflight host observation, not a per-measurement proof. No GPU/UE FPS claim.

**Target context only:** RTX 3060 Laptop 6GB / i5 10th gen / 32GB is planning context, **not** a measured UE FPS guarantee. No workload is claimed to fit a frame universally.

## Limits and reading rules

- **Active vs idle:** active kernels compute physics; idle fixtures are explicitly named (e.g. spatial thermal equilibrium no-op, RLC zero-residual idle, finite storage zero-draw steady) and must not be read as general active cost. Some benchmarks include assembly/session init/CSV load in addition to stepping; cases are labeled exactly as raw evidence names them.
- **Coupled session cost:** Gate B `coupled_step_*` cases create a session each loop, so cost includes catalog/thermal sink initialization (~5.8 ms per init) plus step. Gate C `coupled_seq_steps_*` uses one initialized session with N sequential steps, exposing per-step thermal apply cost separately; both are reported below and must not be conflated.
- **Memory:** native memory labels are process working/peak set bytes; Python tracemalloc is separate; `NOT_MEASURED_STDLIB` means allocator counts/allocation totals were not instrumented. Unmeasured allocations are labeled, not estimated.
- **Python/CLI/UE separated:** Gate A/B and Gate C native raw files contain `native_in_process`, `python_stage`, `cli_subprocess` sections separately; historical pack raw benchmark files are separate artifacts. Never sum Python/CLI/UE timings into native in-process numbers.

## RLC underdamped/critical and E1 safe domain (cost and policy)

- Exact RLC with nonzero R uses 2x2 state transition + 4x4 monomial integral matrix exponential per subsegment (bounded Taylor/scaling-and-squaring). Underdamped and critical RLC are materially more expensive than RC/RL: native in-process p50 for 1000 circuits: RLC underdamped active `100.14 ms` vs RC charge `2.09 ms`; finite-storage RLC critical active `29.63 ms` vs resistor active `1.10 ms` (raw evidence below).
- **E1 safe domain `R*dt/L<=2`** is for the scalar unforced E1 trapezoidal reference only; defaults are unchanged in Gate C. Known x>2 negative trapezoid oscillation remains open (`Evidence/spf-em-pack3-remediation-diagnostic.json`); coupled/other models need their own stability/substep analysis. Do not claim all workloads fit a frame; budget/defer expensive RLC workloads by caller, do not approximate away stored energy.
- **Idle eligibility/decay/wake/event boundaries/energy preservation/mandatory support/refusal/defer policy:** documented in `ERROR-AND-BUDGET.md` and machine-readable `cost-budget.json`. No distance-only culling; no dropping stored energy; no silent energy compensation; SAR budget metadata is advisory only (`SAR-ADAPTER-PROPOSAL.md`), no SAR schema changes/v2.2/actuator.
- **Snapshot/journal overhead/capacity:** snapshot JSON <=65536 bytes; journal <=256 entries FIFO; Gate B snapshot roundtrip 1/10/100 loops includes catalog/thermal restore cost; Gate C conduction snapshot roundtrip 1/10/100/1000 loops and coupled serialize 1/10/100/1000 expose serialization overhead separately. Gate C journal replay cases measure cached replay cost; eviction/restart behavior/documented limits are in `SNAPSHOT-SCHEMA.md`/`STATE-OWNERSHIP.md`.

## Extracted actual measurements (packs 3-7 and Gate C)

The tables below are generated from committed raw benchmark evidence; full raw arrays and hashes are linked in `manifest.json` and `Evidence/`. `p99` is computed as nearest-rank from raw_ms where historical case objects did not carry p99. Gate C consumer bench raw: `Evidence/spf-integration-readiness-consumer-benchmark-raw.json` (warmup 5, repeats 30, single thread, MSVC Release external consumer linked against installed `spf::core`).

<!-- PERF_TABLES_START -->
Generated extraction file: `Evidence/spf-integration-readiness-performance-extract.json` (SHA-256 `c3f3777fe107ca91bea27dc14be6d5b667488eddd1251ef6c1d0ad2a8b5dce08`). Tables show p50/p95/p99/max wall ms; `n` is raw repeats count (normally 30) and loops/stage caveat is in case name; raw arrays remain in source Evidence.

### Pack 3 Gate A finite magnet
- Evidence: `Evidence/spf-em-finite-magnet-benchmark-raw.json` SHA-256 `9461272dbeea56549848fbeae0cb4ceff63f1677306f65951ea14edd644cc551`; compiler_msvc `1951`; threads `1`; memory label: `Windows working/peak set bytes`; allocation_counter `NOT_MEASURED_STDLIB`.

| Case | p50 ms | p95 ms | p99 ms | max ms | n |
|---|---:|---:|---:|---:|---:|
| `field_cylinder_1` | 0.0604 | 0.0675 | 0.0676 | 0.0676 | 30 |
| `field_cuboid_1` | 0.0246 | 0.0260 | 0.0264 | 0.0264 | 30 |
| `field_independent_sources_1` | 0.0244 | 0.0254 | 0.0257 | 0.0257 | 30 |
| `field_independent_sources_10` | 0.2542 | 0.2754 | 0.2787 | 0.2787 | 30 |
| `field_independent_sources_100` | 0.9558 | 1.3746 | 1.4580 | 1.4580 | 30 |
| `field_superposition_16` | 0.1508 | 0.1523 | 0.1524 | 0.1524 | 30 |
| `pair_cuboid_cuboid_1` | 0.2092 | 0.2209 | 0.2215 | 0.2215 | 30 |
| `pair_cuboid_cuboid_10` | 2.1318 | 2.1539 | 2.1568 | 2.1568 | 30 |
| `pair_cuboid_cuboid_100` | 21.3294 | 21.6771 | 22.0823 | 22.0823 | 30 |
| `pair_cylinder_cylinder_1` | 0.8490 | 0.8573 | 0.8585 | 0.8585 | 30 |
| `pair_cylinder_cylinder_10` | 8.5286 | 9.2075 | 10.3273 | 10.3273 | 30 |

### Pack 3 Gate B magnetic materials
- Evidence: `Evidence/spf-em-magnetic-material-response-benchmark-raw.json` SHA-256 `9caad389cb61cd7b3edd9575f9a72873441130bb916ef5e7cae330ae1b7b389e`; compiler_msvc `1951`; threads `1`; memory label: `Windows working/peak set bytes`; allocation_counter `NOT_MEASURED_STDLIB`.

| Case | p50 ms | p95 ms | p99 ms | max ms | n |
|---|---:|---:|---:|---:|---:|
| `rev_linear_point_1` | 0.0004 | 0.0005 | 0.0036 | 0.0036 | 30 |
| `rev_linear_point_10` | 0.0032 | 0.0033 | 0.0034 | 0.0034 | 30 |
| `rev_linear_point_100` | 0.0324 | 0.0329 | 0.0399 | 0.0399 | 30 |
| `rev_tanh_point_1` | 0.0010 | 0.0012 | 0.0014 | 0.0014 | 30 |
| `rev_tanh_point_10` | 0.0107 | 0.0111 | 0.0157 | 0.0157 | 30 |
| `rev_tanh_point_100` | 0.1242 | 0.1291 | 0.1300 | 0.1300 | 30 |
| `rev_tanh_history_1` | 0.0037 | 0.0063 | 0.0101 | 0.0101 | 30 |
| `rev_tanh_history_10` | 0.0402 | 0.0443 | 0.0484 | 0.0484 | 30 |
| `rev_tanh_history_100` | 0.3819 | 0.4272 | 0.4464 | 0.4464 | 30 |
| `hysteresis_play_history_1` | 0.0037 | 0.0038 | 0.0039 | 0.0039 | 30 |
| `hysteresis_play_history_10` | 0.0469 | 0.0497 | 0.0505 | 0.0505 | 30 |
| `hysteresis_play_history_100` | 0.4361 | 0.4473 | 0.4556 | 0.4556 | 30 |
| `thermal_apply_only_1_loops` | 0.0006 | 0.0007 | 0.0008 | 0.0008 | 30 |
| `thermal_apply_only_10_loops` | 0.0062 | 0.0064 | 0.0064 | 0.0064 | 30 |
| `thermal_apply_only_100_loops` | 0.1046 | 0.1093 | 0.1129 | 0.1129 | 30 |

### Pack 3 remediation eddy native controlled
- Evidence: `Evidence/spf-em-pack3-remediation-eddy-native-benchmark-raw.json` SHA-256 `989f1f56e9dda21252241b64734d76ebaa0e9092346f73ed9ea8059a3b9c3248`; compiler_msvc `1951`; threads `1`; memory label: `Windows working/peak set bytes`; allocation_counter `NOT_MEASURED_STDLIB`.

| Case | p50 ms | p95 ms | p99 ms | max ms | n |
|---|---:|---:|---:|---:|---:|
| `eddy_active_1_loops` | 0.0094 | 0.0099 | 0.0146 | 0.0146 | 30 |
| `eddy_active_10_loops` | 0.0929 | 0.0959 | 0.0980 | 0.0980 | 30 |
| `eddy_active_100_loops` | 0.8398 | 0.9271 | 0.9550 | 0.9550 | 30 |
| `eddy_idle_static_zero_current_1_loops` | 0.0084 | 0.0085 | 0.0085 | 0.0085 | 30 |
| `eddy_idle_static_zero_current_10_loops` | 0.0839 | 0.0851 | 0.0952 | 0.0952 | 30 |
| `eddy_idle_static_zero_current_100_loops` | 0.8400 | 0.8567 | 0.8674 | 0.8674 | 30 |
| `eddy_static_flux_nonzero_current_1_loops` | 0.0084 | 0.0087 | 0.0109 | 0.0109 | 30 |
| `eddy_static_flux_nonzero_current_10_loops` | 0.0837 | 0.0862 | 0.0867 | 0.0867 | 30 |
| `eddy_static_flux_nonzero_current_100_loops` | 0.8401 | 0.8494 | 0.8552 | 0.8552 | 30 |
| `thermal_apply_only_1_loops` | 0.0006 | 0.0007 | 0.0008 | 0.0008 | 30 |
| `thermal_apply_only_10_loops` | 0.0061 | 0.0063 | 0.0063 | 0.0063 | 30 |
| `thermal_apply_only_100_loops` | 0.0614 | 0.0781 | 0.0813 | 0.0813 | 30 |

### Pack 4 Gate A RLC dynamics
- Evidence: `Evidence/spf-em-rlc-dynamics-benchmark-raw.json` SHA-256 `f2116ae711bf05201869cd9627d568dd8f8b71070cc93685f2ec7dc4deffd78a`; compiler_msvc `1951`; threads `1`; memory label: `Windows working/peak set bytes`; allocation_counter `NOT_MEASURED_STDLIB`.

| Case | p50 ms | p95 ms | p99 ms | max ms | n |
|---|---:|---:|---:|---:|---:|
| `rlc_rc_charge_active_1_circuits` | 0.0029 | 0.0172 | 0.0223 | 0.0223 | 30 |
| `rlc_rc_charge_active_10_circuits` | 0.0309 | 0.0587 | 0.0614 | 0.0614 | 30 |
| `rlc_rc_charge_active_100_circuits` | 0.2892 | 0.3833 | 0.3892 | 0.3892 | 30 |
| `rlc_rc_charge_active_1000_circuits` | 2.0918 | 2.9633 | 3.2422 | 3.2422 | 30 |
| `rlc_rl_decay_1_circuits` | 0.0016 | 0.0017 | 0.0017 | 0.0017 | 30 |
| `rlc_rl_decay_10_circuits` | 0.0154 | 0.0157 | 0.0158 | 0.0158 | 30 |
| `rlc_rl_decay_100_circuits` | 0.1520 | 0.1647 | 0.1687 | 0.1687 | 30 |
| `rlc_rl_decay_1000_circuits` | 1.7231 | 2.8235 | 2.9111 | 2.9111 | 30 |
| `rlc_rlc_underdamped_active_1_circuits` | 0.0975 | 0.1348 | 0.1429 | 0.1429 | 30 |
| `rlc_rlc_underdamped_active_10_circuits` | 0.8798 | 0.9264 | 0.9527 | 0.9527 | 30 |
| `rlc_rlc_underdamped_active_100_circuits` | 9.3121 | 15.2450 | 15.5068 | 15.5068 | 30 |
| `rlc_rlc_underdamped_active_1000_circuits` | 100.1376 | 172.8025 | 176.9266 | 176.9266 | 30 |
| `rlc_rlc_lossless_oscillation_1_circuits` | 0.0014 | 0.0021 | 0.0022 | 0.0022 | 30 |
| `rlc_rlc_lossless_oscillation_10_circuits` | 0.0129 | 0.0176 | 0.0182 | 0.0182 | 30 |
| `rlc_rlc_lossless_oscillation_100_circuits` | 0.1379 | 0.1527 | 0.1669 | 0.1669 | 30 |
| `rlc_rlc_lossless_oscillation_1000_circuits` | 1.4059 | 2.0889 | 2.1903 | 2.1903 | 30 |
| `rlc_idle_zero_residual_noop_1_circuits` | 0.0015 | 0.0016 | 0.0017 | 0.0017 | 30 |
| `rlc_idle_zero_residual_noop_10_circuits` | 0.0147 | 0.0220 | 0.0221 | 0.0221 | 30 |
| `rlc_idle_zero_residual_noop_100_circuits` | 0.1545 | 0.1632 | 0.1687 | 0.1687 | 30 |
| `rlc_idle_zero_residual_noop_1000_circuits` | 1.4098 | 2.0968 | 2.6353 | 2.6353 | 30 |
| `rlc_long_decay_single_step` | 0.0004 | 0.0004 | 0.0004 | 0.0004 | 30 |
| `rlc_lossless_long_step_single` | 0.0004 | 0.0005 | 0.0005 | 0.0005 | 30 |
| `thermal_apply_only_1_loops` | 0.0006 | 0.0007 | 0.0009 | 0.0009 | 30 |
| `thermal_apply_only_10_loops` | 0.0062 | 0.0063 | 0.0063 | 0.0063 | 30 |
| `thermal_apply_only_100_loops` | 0.0619 | 0.0742 | 0.0865 | 0.0865 | 30 |
| `thermal_apply_only_1000_loops` | 0.6828 | 0.7202 | 0.8112 | 0.8112 | 30 |

### Pack 4 Gate B finite energy storage
- Evidence: `Evidence/spf-em-finite-energy-storage-benchmark-raw.json` SHA-256 `5238547dfbc53ad13a8c4ff45000b5972d3550c3c38cc29e6048b11e58053c60`; compiler_msvc `1951`; threads `1`; memory label: `Windows working/peak set bytes`; allocation_counter `NOT_MEASURED_STDLIB`.

| Case | p50 ms | p95 ms | p99 ms | max ms | n |
|---|---:|---:|---:|---:|---:|
| `fs_resistor_active_1_circuits` | 0.0015 | 0.0040 | 0.0041 | 0.0041 | 30 |
| `fs_resistor_active_10_circuits` | 0.0144 | 0.0146 | 0.0226 | 0.0226 | 30 |
| `fs_resistor_active_100_circuits` | 0.1098 | 0.1573 | 0.1614 | 0.1614 | 30 |
| `fs_resistor_active_1000_circuits` | 1.0968 | 1.1282 | 1.1616 | 1.1616 | 30 |
| `fs_rc_active_1_circuits` | 0.0016 | 0.0017 | 0.0018 | 0.0018 | 30 |
| `fs_rc_active_10_circuits` | 0.0159 | 0.0162 | 0.0190 | 0.0190 | 30 |
| `fs_rc_active_100_circuits` | 0.1416 | 0.1456 | 0.1458 | 0.1458 | 30 |
| `fs_rc_active_1000_circuits` | 1.4053 | 1.4430 | 1.4567 | 1.4567 | 30 |
| `fs_rl_active_1_circuits` | 0.0014 | 0.0015 | 0.0016 | 0.0016 | 30 |
| `fs_rl_active_10_circuits` | 0.0140 | 0.0141 | 0.0173 | 0.0173 | 30 |
| `fs_rl_active_100_circuits` | 0.1397 | 0.1426 | 0.1552 | 0.1552 | 30 |
| `fs_rl_active_1000_circuits` | 1.3872 | 1.5200 | 1.5430 | 1.5430 | 30 |
| `fs_rlc_critical_active_1_circuits` | 0.0290 | 0.0457 | 0.0970 | 0.0970 | 30 |
| `fs_rlc_critical_active_10_circuits` | 0.2912 | 0.3272 | 0.4053 | 0.4053 | 30 |
| `fs_rlc_critical_active_100_circuits` | 2.9324 | 3.1965 | 3.5764 | 3.5764 | 30 |
| `fs_rlc_critical_active_1000_circuits` | 29.6312 | 30.0813 | 30.3510 | 30.3510 | 30 |
| `fs_resistor_depletion_event_split_1_circuits` | 0.0003 | 0.0004 | 0.0004 | 0.0004 | 30 |
| `fs_resistor_depletion_event_split_10_circuits` | 0.0034 | 0.0035 | 0.0056 | 0.0056 | 30 |
| `fs_resistor_depletion_event_split_100_circuits` | 0.0336 | 0.0505 | 0.0759 | 0.0759 | 30 |
| `fs_resistor_depletion_event_split_1000_circuits` | 0.3367 | 0.3793 | 0.3812 | 0.3812 | 30 |
| `fs_resistor_rollback_refusal_1_circuits` | 0.0006 | 0.0007 | 0.0008 | 0.0008 | 30 |
| `fs_resistor_rollback_refusal_10_circuits` | 0.0059 | 0.0061 | 0.0061 | 0.0061 | 30 |
| `fs_resistor_rollback_refusal_100_circuits` | 0.0597 | 0.0634 | 0.0638 | 0.0638 | 30 |
| `fs_resistor_rollback_refusal_1000_circuits` | 0.5989 | 0.6359 | 0.6513 | 0.6513 | 30 |
| `fs_rc_zero_draw_steady_noop_1_circuits` | 0.0032 | 0.0033 | 0.0033 | 0.0033 | 30 |
| `fs_rc_zero_draw_steady_noop_10_circuits` | 0.0314 | 0.0317 | 0.0357 | 0.0357 | 30 |
| `fs_rc_zero_draw_steady_noop_100_circuits` | 0.3155 | 0.3880 | 0.4920 | 0.4920 | 30 |
| `fs_rc_zero_draw_steady_noop_1000_circuits` | 3.1935 | 3.8997 | 4.2552 | 4.2552 | 30 |
| `thermal_apply_only_1_loops` | 0.0006 | 0.0007 | 0.0009 | 0.0009 | 30 |
| `thermal_apply_only_10_loops` | 0.0061 | 0.0062 | 0.0062 | 0.0062 | 30 |
| `thermal_apply_only_100_loops` | 0.0607 | 0.0858 | 0.0918 | 0.0918 | 30 |
| `thermal_apply_only_1000_loops` | 0.6083 | 0.6840 | 1.0783 | 1.0783 | 30 |

### Pack 5-7 Gate A spatial thermal conduction
- Evidence: `Evidence/spf-spatial-thermal-conduction-benchmark-raw.json` SHA-256 `5190d9ff9500e6a55506298794d7585aba255e1c48543d03449851868734df78`; compiler_msvc `1951`; threads `1`; memory label: `Windows working/peak set bytes`; allocation_counter `NOT_MEASURED_STDLIB`.

| Case | p50 ms | p95 ms | p99 ms | max ms | n |
|---|---:|---:|---:|---:|---:|
| `thermal_assembly_validation_1_cells` | 0.0075 | 0.0128 | 0.0133 | 0.0133 | 30 |
| `thermal_assembly_validation_10_cells` | 0.0621 | 0.0803 | 0.1106 | 0.1106 | 30 |
| `thermal_assembly_validation_100_cells` | 1.1395 | 3.5180 | 19.7714 | 19.7714 | 30 |
| `thermal_assembly_validation_1000_cells` | 13.1999 | 22.0362 | 43.9258 | 43.9258 | 30 |
| `thermal_assembly_validation_10000_cells` | 154.9539 | 227.7887 | 266.2648 | 266.2648 | 30 |
| `thermal_step_active_1_cells` | 0.0081 | 0.0090 | 0.0094 | 0.0094 | 30 |
| `thermal_step_active_10_cells` | 0.0660 | 0.0777 | 0.0916 | 0.0916 | 30 |
| `thermal_step_active_100_cells` | 0.9519 | 1.2131 | 1.2598 | 1.2598 | 30 |
| `thermal_step_active_1000_cells` | 11.8192 | 29.7751 | 33.1634 | 33.1634 | 30 |
| `thermal_step_active_10000_cells` | 147.8830 | 185.4212 | 193.1758 | 193.1758 | 30 |
| `thermal_step_idle_equilibrium_1_cells` | 0.0080 | 0.0084 | 0.0086 | 0.0086 | 30 |
| `thermal_step_idle_equilibrium_10_cells` | 0.0646 | 0.0767 | 0.2223 | 0.2223 | 30 |
| `thermal_step_idle_equilibrium_100_cells` | 0.6304 | 0.7479 | 0.9336 | 0.9336 | 30 |
| `thermal_step_idle_equilibrium_1000_cells` | 8.4517 | 10.6577 | 11.3016 | 11.3016 | 30 |
| `thermal_step_idle_equilibrium_10000_cells` | 151.8960 | 203.1642 | 204.8191 | 204.8191 | 30 |
| `thermal_mapping_verified_copper_1_cells` | 21.7693 | 24.2547 | 30.9430 | 30.9430 | 30 |
| `thermal_mapping_verified_copper_10_cells` | 218.2810 | 263.0553 | 270.7543 | 270.7543 | 30 |
| `thermal_mapping_verified_copper_100_cells` | 1821.7766 | 2269.7603 | 2535.4290 | 2535.4290 | 30 |

### Pack 5-7 Gate B coupled native transactions
- Evidence: `Evidence/spf-coupled-native-state-transactions-benchmark-raw.json` SHA-256 `3f60cb31dc81e43305e745aa459dbc44433a1340aa8766cee4794013bd460799`; compiler_msvc `1951`; threads `1`; memory label: `Windows working/peak set bytes`; allocation_counter `NOT_MEASURED_STDLIB`.

| Case | p50 ms | p95 ms | p99 ms | max ms | n |
|---|---:|---:|---:|---:|---:|
| `coupled_step_1_loops` | 5.9465 | 10.5435 | 20.0446 | 20.0446 | 30 |
| `coupled_step_10_loops` | 57.9121 | 61.5035 | 62.3535 | 62.3535 | 30 |
| `coupled_step_100_loops` | 585.2346 | 673.9156 | 674.3867 | 674.3867 | 30 |
| `coupled_step_1000_loops` | 5783.5810 | 6200.9764 | 6360.2359 | 6360.2359 | 30 |
| `snapshot_roundtrip_1_loops` | 11.2296 | 11.7476 | 11.9654 | 11.9654 | 30 |
| `snapshot_roundtrip_10_loops` | 59.7715 | 61.1131 | 61.4890 | 61.4890 | 30 |
| `snapshot_roundtrip_100_loops` | 545.5357 | 552.1484 | 555.9341 | 555.9341 | 30 |
| `journal_replay_steps_1` | 5.7056 | 6.0938 | 6.1548 | 6.1548 | 30 |
| `journal_replay_steps_10` | 7.7433 | 8.3824 | 8.3888 | 8.3888 | 30 |
| `journal_replay_steps_100` | 72.6592 | 74.3226 | 74.8058 | 74.8058 | 30 |
| `journal_replay_steps_1000` | 1977.7833 | 2150.0830 | 2255.1286 | 2255.1286 | 30 |
| `conduction_tx_1_cells` | 0.0195 | 0.0200 | 0.0205 | 0.0205 | 30 |
| `conduction_tx_10_cells` | 0.1036 | 0.1058 | 0.1062 | 0.1062 | 30 |
| `conduction_tx_100_cells` | 0.9198 | 1.1819 | 1.2409 | 1.2409 | 30 |
| `conduction_tx_1000_cells` | 9.8676 | 10.6771 | 10.9123 | 10.9123 | 30 |

### Gate C public consumer/facade benchmark
- Evidence: `Evidence/spf-integration-readiness-consumer-benchmark-raw.json` SHA-256 `d826d88cd66e320aab4fd54216448fd8ee2add55abdd662c762eedd3bb336907`; compiler_msvc `1951`; threads `1`; memory label: `Windows process working/peak set bytes`; allocation_counter `NOT_MEASURED_STDLIB`.

| Case | p50 ms | p95 ms | p99 ms | max ms | n |
|---|---:|---:|---:|---:|---:|
| `coupled_seq_steps_1` | 5.8166 | 5.9932 | 6.0588 | 6.0588 | 30 |
| `coupled_seq_steps_10` | 7.7208 | 8.1043 | 8.1903 | 8.1903 | 30 |
| `coupled_seq_steps_100` | 73.6478 | 76.7315 | 78.1168 | 78.1168 | 30 |
| `coupled_seq_steps_1000` | 1984.6142 | 2005.7892 | 2008.8114 | 2008.8114 | 30 |
| `conduction_chain_cells_1` | 0.0192 | 0.0200 | 0.0202 | 0.0202 | 30 |
| `conduction_chain_cells_10` | 0.1033 | 0.1061 | 0.1064 | 0.1064 | 30 |
| `conduction_chain_cells_100` | 0.9732 | 1.1204 | 1.4727 | 1.4727 | 30 |
| `conduction_chain_cells_1000` | 9.8170 | 14.0933 | 15.2646 | 15.2646 | 30 |
| `conduction_chain_cells_10000` | 130.9695 | 135.0247 | 144.7294 | 144.7294 | 30 |
| `conduction_snapshot_roundtrip_1` | 0.0524 | 0.0533 | 0.0535 | 0.0535 | 30 |
| `conduction_snapshot_roundtrip_10` | 0.1134 | 0.1150 | 0.1151 | 0.1151 | 30 |
| `conduction_snapshot_roundtrip_100` | 0.7110 | 0.7222 | 0.7296 | 0.7296 | 30 |
| `conduction_snapshot_roundtrip_1000` | 6.6750 | 6.7547 | 6.8011 | 6.8011 | 30 |
| `coupled_snapshot_serialize_1` | 5.9298 | 6.2225 | 6.2754 | 6.2754 | 30 |
| `coupled_snapshot_serialize_10` | 6.1887 | 6.5737 | 6.9212 | 6.9212 | 30 |
| `coupled_snapshot_serialize_100` | 9.1575 | 9.5997 | 9.6510 | 9.6510 | 30 |
| `coupled_snapshot_serialize_1000` | 40.0977 | 41.0335 | 42.9314 | 42.9314 | 30 |
| `journal_replay_1` | 5.8357 | 6.2101 | 6.2308 | 6.2308 | 30 |
| `journal_replay_10` | 5.8915 | 6.5673 | 6.5707 | 6.5707 | 30 |
| `journal_replay_100` | 6.4672 | 6.7065 | 7.0512 | 7.0512 | 30 |
| `journal_replay_1000` | 12.9790 | 13.6210 | 14.0394 | 14.0394 | 30 |
| `stateless_rlc_1` | 0.0005 | 0.0006 | 0.0006 | 0.0006 | 30 |
| `stateless_rlc_10` | 0.0040 | 0.0041 | 0.0041 | 0.0041 | 30 |
| `stateless_rlc_100` | 0.0384 | 0.0386 | 0.0412 | 0.0412 | 30 |
| `stateless_rlc_1000` | 0.3836 | 0.4327 | 0.4331 | 0.4331 | 30 |
<!-- PERF_TABLES_END -->

## Separate Python/CLI/UE summary

- Python stage measurements are recorded separately in each raw file (`python_stage`) and in Gate B/C suites; they are not native critical-path numbers. Example Gate B Python coupled step p50 `0.160 ms`, snapshot roundtrip `0.260 ms`, journal 1/10/100/256 steps p50 `0.149/1.637/59.78/347.39 ms`; see raw files for exact arrays and memory labels.
- CLI subprocess startup/JSON is measured separately in Gate A/B raw files; subprocess memory `NOT_MEASURED_SUBPROCESS_WALL_ONLY`.
- UE runtime raw (`Evidence/spf-ue-runtime-validation-benchmark-raw.json`) is historical R1 PARTIAL evidence; no Gate C UE execution; `UE_SPEEDUP=NOT_MEASURED`; target laptop context not a guarantee.
- `ngspice`/`Magpylib` NOT_RUN_NOT_INSTALLED; no external solver timing claim.
