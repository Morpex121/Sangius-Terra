# TESTS — IMP2-02B (standalone g++ 14.2.0, no UE)

Compiler: g++ 14.2.0, -O2 -std=c++20 -ffp-contract=off -fno-fast-math.
Drivers compile against the REAL branch headers (MaterialConductivityContract.h,
MaterialHeatDebitContract.h). UE call sites are MODELLED line-for-line; contract code is real.

## Commands
```sh
W=sandbox/terra-impl-B2/project/Source/Game/Materials
g++ -O2 -std=c++20 -ffp-contract=off -fno-fast-math \
  -DTERRALAB_CONDUCTIVITY_CANDIDATE=1 -DTERRALAB_HEATDEBIT_CANDIDATE=1 \
  -I "$W" -o RESULTS/d2_canon CODE/driver_imp202b.cpp && ./RESULTS/d2_canon
g++ -O2 -std=c++20 -ffp-contract=off -fno-fast-math -I "$W" \
  -o RESULTS/d2_legacy CODE/driver_imp202b.cpp && ./RESULTS/d2_legacy
# pre-fix negatives against cd5ec83 headers (archive PREFIX2)
g++ ... -I PREFIX2/project/Source/Game/Materials -o RESULTS/d2_prefix CODE/driver_imp202b_prefix.cpp
```

## Results (raw logs in LOGS/)
| run | rc | result |
|---|---|---|
| d2_canon | 0 | SUMMARY pass=18 fail=0 model=canon/mlegacy |
| d2_legacy | 0 | SUMMARY pass=18 fail=0 model=legacy/mlegacy |
| d2_prefix (cd5ec83) | 0 | PREFIX_NEGATIVES_02B confirmed=5/5 |
| drv_canon (01B re-run) | 0 | 16/16 |
| drv_legacy (01B re-run) | 0 | 5/5 |
| r2_legacy / r2_canon | 0 | 31/31, 31/31, digests 9f6a4b9cafb16583 / 5db7ce34e07ee0f7 |
| r1_legacy / r1_canon | 0 | 23/23, 23/23, digests 4b15240f7f2cf2ee / ffd81cae659a22a8 |

## New checks (18)
R-05: discontinuity reported (55.1 stored, legacy 27.55, canon 52.345, rel 0.9);
legacy path dependent (27.55 vs 27.5854) and canon path independent (55.1 both);
no baseline -> migration refused, OutEC untouched (no hidden jump);
explicit baseline -> migration idempotent (58 -> 58 twice), canon roundtrip stable, matches oracle 55.1;
default not switched.
R-07: refused pair applied=0, energies unchanged, pairEvents=1, reqA=500, reqB=0;
second side identified (secondSide=1, reqB=500); retry with same key commits once (rev=1, 1100 J);
legacy pair clamp unchanged (clamp=2, applied=-100, no canon refusal).
R-09: legacy magical bit-identical 0/36; coefficient/range preserved (2 -> 1.5 -> 1 at Ox 0/0.5/1);
canon magical fail-closed on NaN/Inf/negative base; independent from electrical (0.75 vs 0.5 vs 0.95);
magical default not switched.
Conservation: pair commit exact (400+600 J, sum 14000 J, mass untouched, no charge/impulse field);
coarse 1000 J == 100x10 J (21000 both, diff < 1e-2); remote body state bit-identical;
step-size consistent decision (unpayable refused, payable accepted).

## Pre-fix negatives (cd5ec83)
P1 discontinuity unmeasured (no helper); P2 no baseline-gated migration symbol;
P3 pair refusal side not identified (single counter only);
P4 magical not a contract (inline formula only); P5 pair legacy clamp telemetry missing
(clamp=0 in old pair path — fixed by ApplyRecorded in this window).

## Not run
UE automation, UHT, Chaos, GPU, Windows, soak. UE_NOT_RUN / GPU_NOT_RUN / CHAOS_NOT_RUN / WINDOWS_NOT_RUN.
