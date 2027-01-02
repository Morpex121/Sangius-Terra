# TESTS — IMP2-01B (standalone g++ 14.2.0, no UE)

Compiler: g++ 14.2.0, -O2 -std=c++20 -ffp-contract=off -fno-fast-math.
Drivers compile against the REAL branch headers in sandbox/terra-impl-B2/project/Source/Game/Materials.
Call-site order (AddHeatEnergy / ApplyFieldDelta / ApplyContactReaction) is MODELLED line-for-line
(no UE headers in this sandbox); the contract code is real. Explicitly not UE.

## Commands
```sh
W=sandbox/terra-impl-B2/project/Source/Game/Materials
g++ -O2 -std=c++20 -ffp-contract=off -fno-fast-math \
  -DTERRALAB_CONDUCTIVITY_CANDIDATE=1 -DTERRALAB_HEATDEBIT_CANDIDATE=1 \
  -I "$W" -o RESULTS/drv_canon CODE/driver_imp201b.cpp && ./RESULTS/drv_canon
g++ -O2 -std=c++20 -ffp-contract=off -fno-fast-math -I "$W" \
  -o RESULTS/drv_legacy CODE/driver_imp201b.cpp && ./RESULTS/drv_legacy
g++ -O2 -std=c++20 -ffp-contract=off -fno-fast-math \
  -I PREFIX/project/Source/Game/Materials -o RESULTS/drv_prefix CODE/driver_prefix_negatives.cpp && ./RESULTS/drv_prefix
# regressions (unchanged drivers, re-run on new branch headers)
g++ ... driver_imp02b.cpp -> r2_legacy / r2_canon ; driver_imp01b.cpp -> r1_legacy / r1_canon
```

## Results (raw logs in LOGS/)
| run | rc | result |
|---|---|---|
| drv_canon (fixed, canon model) | 0 | PASS 16/16 SUMMARY pass=16 fail=0 model=canon |
| drv_legacy (fixed, legacy default) | 0 | PASS 5/5 SUMMARY pass=5 fail=0 model=legacy |
| drv_prefix (pre-fix 6cd578f) | 0 | CONFIRMED 5/5 defects |
| r2_legacy (IMP-02B suite) | 0 | pass=31 fail=0 digest=9f6a4b9cafb16583 |
| r2_canon (IMP-02B suite) | 0 | pass=31 fail=0 digest=5db7ce34e07ee0f7 |
| r1_legacy (IMP-01B suite) | 0 | pass=23 fail=0 digest=4b15240f7f2cf2ee |
| r1_canon (IMP-01B suite) | 0 | pass=23 fail=0 digest=ffd81cae659a22a8 |

## New checks (canon)
A1 commit accepts valid debit (1000 + 250 = 1250 J, applied 250 J).
A2 refused debit: state unchanged, applied 0, RefusedEvents=1, RefusedRequestJ=1000.
A3 lazy init NOT written on refusal (stored U stays 0; lazy base 1.2651e6 J used only as base).
A4 finite overflow (3e38+3e38), NaN, -inf refused with no mutation (3/3), legacy counters untouched.
A5 field-delta units: dQ = m*cp*dT = 2*4217*5 = 42170 J; U 5000 -> 47170 J committed once.
A6 field-delta refusal leaves body untouched.
B1 pair commit both sides atomic (UA 110425 J, UB 215850 J).
B2 second side cannot pay: both unchanged, progress preserved, exactly one refusal event.
B3 refusal is not heat release: appliedA == appliedB == 0.
C1 duplicate txn idempotent (Duplicate, applied 0, U unchanged 1250).
C2 duplicate pair idempotent (both sides unchanged).
C3 stale revision refused, no mutation, StaleRevisionEvents=1, revision stays 0.
C4 revision advances monotonically (0 -> 1 -> 2); second txn requires the current revision.
C5 refusal may be retried with the same key; commits once on retry (rev=1).
C6 bounded ledger fails closed at MaxEntries=256 (committed=256, refused=10, LedgerFullEvents=10).
G1 generation separates restored-body txn from pre-restore txn.

## Legacy default (unchanged)
L1 legacy arithmetic bit-identical over 8x8 grid (diffs 0/64).
L2 legacy clamp telemetry intact (clamp=1, lost=900 J, refused=0).
L3 legacy lazy init preserved (U 0 + T 300 -> 1.2651e6 J).
L4 legacy pair commit unchanged.

## Pre-fix negatives (confirmed defects on 6cd578f)
P1 refused debit still mutates lazy state (stored U becomes 1.2651e6 although applied=0).
P2 duplicate event applies twice (U=1500 instead of 1250).
P3 no structured status/revision visible to caller.
P4 pair has no transaction key/revision -> replay accepted.
P5 refusal lacks structured outcome.

## Not run
UE automation, UHT, Chaos, GPU, Windows, soak. UE_NOT_RUN / GPU_NOT_RUN / CHAOS_NOT_RUN / WINDOWS_NOT_RUN.
