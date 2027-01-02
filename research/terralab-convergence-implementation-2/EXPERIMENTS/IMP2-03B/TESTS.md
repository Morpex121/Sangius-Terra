# TESTS — IMP2-03B (review reproducers, standalone g++ 14.2.0, no UE)

Header under review: `SRC/TerraWakeCascade.h` sha `5e1c167c…d3c` (copy of the attached bytes, sha verified).
`SRC/TerraCellIndex.h` = pinned mirror `740b82b5…`.
`SRC_TRACE/` = instrumented COPY of C's header (printfs only, for tracing; not C's branch).
`SRC_PROPOSED_FIX/` = COPY of C's header with the review fix applied (to demonstrate the fix; NOT applied to C).

## Commands
```sh
cd sandbox/IMP2-03B
g++ -O2 -std=c++20 -ffp-contract=off -I SRC -o RESULTS/review_driver CODE/review_driver.cpp && ./RESULTS/review_driver
g++ -O2 -std=c++20 -ffp-contract=off -I SRC -o RESULTS/verify_min    CODE/verify_min.cpp    && ./RESULTS/verify_min
g++ -O2 -std=c++20 -ffp-contract=off -I SRC -o RESULTS/p0_scale      CODE/p0_scale.cpp      && ./RESULTS/p0_scale
g++ -O2 -std=c++20 -ffp-contract=off -I SRC -o RESULTS/parity        CODE/parity.cpp        && ./RESULTS/parity
g++ -O2 -std=c++20 -ffp-contract=off -I SRC -o RESULTS/c11_label     CODE/c11_label.cpp     && ./RESULTS/c11_label
g++ -O2 -std=c++20 -ffp-contract=off -I SRC -o RESULTS/starvation    CODE/starvation.cpp    && ./RESULTS/starvation
g++ -O2 -std=c++20 -ffp-contract=off -I SRC -o RESULTS/r2_detail     CODE/r2_detail.cpp     && ./RESULTS/r2_detail
g++ -O2 -std=c++20 -ffp-contract=off -I SRC -o RESULTS/r5_clean      CODE/r5_clean.cpp      && ./RESULTS/r5_clean
g++ -O2 -std=c++20 -ffp-contract=off -I SRC -o RESULTS/c_driver_02c  CODE/driver_02c_C.cpp && ./RESULTS/c_driver_02c
# traced (instrumented copy) and proposed-fix copy
g++ ... -I SRC_TRACE        -o RESULTS/trace_verify_min CODE/trace_verify_min.cpp && ./RESULTS/trace_verify_min
g++ ... -I SRC_TRACE        -o RESULTS/r1_observe       CODE/r1_observe.cpp       && ./RESULTS/r1_observe
g++ ... -I SRC_PROPOSED_FIX -o RESULTS/p0_scale_fix2    CODE/p0_scale.cpp         && ./RESULTS/p0_scale_fix2
g++ ... -I SRC_PROPOSED_FIX -o RESULTS/verify_min_fix2  CODE/verify_min.cpp       && ./RESULTS/verify_min_fix2
```

## Results (raw logs in LOGS/)
| run | result |
|---|---|
| `c_driver_02c_rerun.log` | C's own 34 checks: **TOTAL pass=34 fail=0** rc=0 (C's number reproduces) |
| `review_driver.log` | 7 findings REPRODUCED, R8/R9/R10 OK (bound honoured, counter identity, default OFF) |
| `verify_min.log` | **P0-1 minimal**: bounded `3,3,2,3` vs unbounded `3,3,3,3` |
| `trace_verify_min.log` | root cause: `STALE-RESUME V=1 newbits=1 ... kept ResumeBits=2 ResumeCursor=1` |
| `p0_scale.log` | **diffs=32/5000 (0.64%), lost_bit_instances=74, zero-refusal diffs=11** |
| `p0_scale_fix2.log` | proposed fix: **diffs=0/5000, lost_bit_instances=0** |
| `parity.log` | drained_diff=259/2000, repeats_diff=161/2000 (bounded vs unbounded counters) |
| `r1_observe.log` | `public DeferredEdges=0` vs `REAL deferred=183` (C1 scenario, bound 16, fan-out 200) |
| `r2_detail.log` | `CountLostOrInconsistent` = 2 on a legitimate re-admission (then 0 after drain) |
| `r5_clean.log` | budgetCap=1: max_services=1, max_enqueue_work_per_drain=64 (bound 64) |
| `c11_label.log` | `INFO C11 index_refused=0` printed while the index WAS refused (label inverted) |
| `starvation.log` | `oldest0_served=1 fifo=1`, no starvation found; bound1/bound2 inflow serve oldest |
| `predicate_bug.log` | early stops with resume state still set: 0/5000 |
| `rem_trace2.log` | residual after first fix attempt (led to the complete fix) |

## Not run
UE automation, UHT, Chaos, GPU, Windows, soak, 1M. UE_NOT_RUN / GPU_NOT_RUN / CHAOS_NOT_RUN / WINDOWS_NOT_RUN.
