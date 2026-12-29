# PERFORMANCE — Gate E12 (PYTHON_ONLY)

Host: Windows, Python 3.14.7 (see `raw/results.json` environment fields). These timings are CPU Python
wall-clock only. They are **NOT** UE performance, **NOT** C++ performance, **NOT** GPU/RHI, and not a
target FPS claim. `C++/GPU speedup = NOT_MEASURED`.

Workload: N cells in 1000×1000 units, dirty box `[100, 241]²` (linear fraction √0.02 ≈ 14.1%, recorded in
`raw/results.json` as `dirty_fraction_linear`). Compare full scan O(N) vs spatial-bucket dirty region O(K + buckets).
Seeds `[1,2,3]`, 5 timed repeats after 1 warmup, results verified equal per repeat (count match; mismatch raises).

| N | full scan p50 ms | full scan p95 ms | dirty p50 ms | dirty p95 ms | p50 speedup (PYTHON_ONLY) |
|---:|---:|---:|---:|---:|---:|
| 2,000 | 0.116 | 0.174 | 0.0152 | 0.0315 | 7.64× |
| 10,000 | 0.603 | 0.726 | 0.0715 | 0.0990 | 8.43× |
| 50,000 | 3.619 | 6.373 | 0.610 | 0.928 | 5.93× |

Memory (tracemalloc, Python): 10,000 cells + index ~2.89 MB peak.

Complexity and target-hardware estimate (no measurement claim for UE):
- Full scan: O(N) per operation, memory O(N).
- Dirty region: O(K + occupied buckets), memory O(N) cells + index.
- On target i5 10th-gen / 32 GB RAM / RTX 3060 6 GB laptop, UE shares CPU/GPU budget with rendering/physics;
  no FPS claim without measurement. Incremental dirty-region updates, event-driven scheduler batching and caching
  are recommended integration directions; future C++/GPU benchmark gate must measure real frame time under RHI.

Limitations: Python dict/loop overhead dominates; absolute times are not transferable. E09/E10/E11 algorithmic
cost is dominated by copy-on-snapshot for transactions; production should use copy-on-write/handle snapshots
validated later. No performance gate is declared passed beyond CPU prototype correctness.
