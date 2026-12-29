# PHYSICAL-CONTRACTS — ADAPTIVE-TIME-CROSS-SYSTEM-RD-1

All quantities below are measured in the offline C++17 prototype; none modifies
production physics. `ACCEPTANCE.md` is the pre-registered threshold document
(with two design-time amendments explained there and rerun baseline).

## Invariants, tolerances, checks

| ID | Invariant | Tolerance | Measured (final evidence) |
|---|---|---|---|
| PC-1 | Closed thermal/phase/reaction enthalpy or mass conservation (including pending and external/sink ledgers) | rel ≤ 1e-10 | E1 0; E2 ≤9.3e-16; E4 ≤5.3e-16; E5 ≤5.6e-16; E9 ≤1.2e-14; max 1.21e-14 |
| PC-2 | Linear wave invariants `sum(p dx)`, `sum(q dx)` conserve under conservative Rusanov flux independent of levels | rel ≤ 1e-10 | E3 1.2e-16; E6 6.8e-16; E9 ~1e-16 |
| PC-3 | Source/phase/reaction positivity and stoichiometry: `A,B ≥ 0`, `A+B` conserved, reaction heat ledger equals `sum(H_react)` | min ≥ 0; rel ≤ 1e-10 | E5 min species ≥0 (global 1.6e-33, event 0.0), conservation ≤5.6e-16, heat ledger ≤3.7e-15 |
| PC-4 | Exact face balance: every face delta is equal and opposite on endpoints; pending applied once on slower/sleeping due/wake tick | exact/roundoff | `StMutDoubleFlux`, `StMutMissedFlux`, `StMutDropPending` detected; controls pass |
| PC-5 | Determinism: same seed/workload/mode gives identical state hash; no NaN/Inf | exact hash | all non-negative variants deterministic/no_nan (E1–E10) |
| PC-6 | Phase cycle: heat melts (peak liquid >0), cooling returns liquid to 0; Tm/Latent bounds (`Tm=273.15`, latent 350016 J/kg) | peak>0, final==0, conservation ≤1e-10 | E4 peak 0.429 kg, final 0 kg; fixed/coarse/multirate/adaptive |
| PC-7 | E2 analytic/fine accuracy: adaptive/multirate error ≤ max(2× fixed-coarse max error, 0.1 K) vs 4×-finer reference | A4 bound; analytic reported | coarse max 8.55e-4 K; multirate 1_4 8.36e-4 K; adaptive 2.46e-3 K; bound 0.1 K; analytic max ≤1.76e-3 K |
| PC-8 | E3 wave L2 vs 4×-finer ref ≤2% initial amplitude; linear invariants ≤1e-10; energy drift ≤ fixed-coarse drift (A5 amended) | L2 2e-2; energy clause | L2 0.591% pass; invariants 1.2e-16 pass; **energy drift 0.609 > coarse 0.553 FAIL** (recorded) |
| PC-9 | E6 event in sleeping boundary cell wakes causally, no missed interaction, linear conservation, queue processed exact due ticks | error ≤2% amp; invariants ≤1e-10; dropped 0 | L2 0.358%, max 0.843%, wake events 181, queue processed 2, dropped 0; energy difference vs awake 19.8% reported |
| PC-10 | Snapshot/remote: save→load→restore hash equal; migration continuation equals uninterrupted run; stale gen / bad checksum / bad version rejected | exact hash / typed reject | E7 all 5 variants parity true; 2644 bytes for N=64; serializer 0.013 ms median; E9 6972 bytes three grids |
| PC-11 | Queue: coalescing additive equivalence; bounded capacity/budget; backpressure deferred ledger; no silent loss; aging prevents starvation | payload rel ≤1e-9; cap ≤32; dropped 0 | E8 coalesced 99/100→1 residue 0; cascade cap 32, deferred 598, backpressure 211670, p95/p99 141/146, dropped 0; starvation bg wait 60 (aging) vs 156 (no aging); overflow mutant dropped 498 residual 0.178 |
| PC-12 | Time remainder/catch-up: no silent lost time; dropped remainder mutation detected | 60 frames sum = 1.0 s ±1e-9 | normal 1.0; mutant 0.96 detected |
| PC-13 | Event order deterministic on same priority/due; reverse-tie mutation detected | exact order hash | `order_reverse_tie` detected, control pass |
| PC-14 | Wake correctness: sleeping never woken by nothing; missing/wrong wake/event-shift detected | state hash/wake count | 4 wake/event mutants detected |

## Explicit non-claims / limitations

- E9 structural damage is a **ledger-only surrogate** (`SURROGATE_NOT_SMS`):
  damage accumulates from liquid fraction + superheat above 273.2 K; a broken cell
  moves its enthalpy to `RemovedJ` and is excluded from conduction. It is not a
  fracture model and no SMS physics claim is made. E9 fixed/adaptive both broken=1,
  removed=70.5 J, conservation ≤2.8e-15.
- Wave energy is dissipative by scheme (first-order Rusanov): adaptive/event
  drift 0.609 vs coarse 0.553 (A5 energy clause FAIL). This is recorded as a
  negative result for the surrogate; linear invariants and L2 accuracy pass.
- These are offline models, not UE/Chaos/RHI; UE parity/behavior is NOT_RUN.
- Production known-red/physics blockers are untouched (SPH stepping OFF,
  SPH-PRESSURE-SI-1 BLOCKED, REST known-red 3, SMS G_f/affine FAIL, WMS/ARS/SAR
  integration not linked).
