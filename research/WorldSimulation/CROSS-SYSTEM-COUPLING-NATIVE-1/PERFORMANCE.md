# PERFORMANCE — CROSS-SYSTEM-COUPLING-NATIVE-1

## Measured (CPU Python proxy only)
- Harness: Python `sys.version` as recorded in `raw/all_results.json`;
  hardware: host machine running this session (not UE runtime).
- Single warm run of E01–E16: `elapsed_s` recorded in `raw/all_results.json`
  (order of 0.06 s; see exact value in file). Warmup: module import; sample
  count: 1 run x 16 scenarios + 16 mutation replays.
- p50/p95 are **not claimed** because there is only one recorded sample.
  Re-run `scripts/run_all.py` to collect more samples if needed.
- These timings measure the Python reference harness, NOT C++ D1–D12, NOT
  Chaos/DFSPH, NOT UE, and MUST NOT be transferred to UE runtime or FPS.

## Estimation (bytes/work, not timings)
See `MEMORY_BUDGET.json` for per-DTO estimates. Target hardware: RTX 3060 Laptop
6 GB shared with UE, i5 10th gen, 32 GB RAM. GPU layout, barriers, buffer
ownership, readback policy and overflow refusal are described as future work
only; GPU_NOT_MEASURED.

## Complexity notes
- E02 transactions: O(n log n) deterministic sort; O(n) rollback.
- E07 RC: O(50000) fixed analytic-exponential steps (dt=1e-5) — reference only.
- E14 replay: O(journal); E15 planning: O(n log n) per tick + O(backlog).
- Native build reduction was NOT measured; no claim that rebuild speedup equals
  solver speedup.
