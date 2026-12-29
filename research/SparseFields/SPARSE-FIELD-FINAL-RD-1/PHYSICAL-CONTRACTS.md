# PHYSICAL-CONTRACTS — SPARSE-FIELD-FINAL-RD-1

All prototypes are offline synthetic/surrogate; no production physics changed.
Thresholds are pre-registered in `ACCEPTANCE.md`; negative results retained.

| ID | Invariant / contract | Tolerance | Measured result |
|---|---|---|---|
| PC-1 | Determinism and finite state: repeated seed/workload/mode identical hash, no NaN/Inf | exact hash; 0 NaN/Inf | S1 PASS; 58 result rows deterministic/no_nan |
| PC-2 | Sparse-vs-dense equivalence for identical operator/BC/source/horizon/step | relative L2/max <=1e-10 (no false bitwise claim where order differs) | E2/E3/E4/E8/E12 max error **0**; all parity true |
| PC-3 | Closed conservative energy/mass/species including pending flux, external source, removed sink and chemical energy `C*Q` | rel <=1e-10; face pair residual <=1e-12 | max conservation `1.85e-14` (E12); flux pair residual `0`; E8 `1.54e-14`, E9 `0`, E5 `3.46e-16`, E11 `0` |
| PC-4 | Conservative multirate/sparse pending flux: non-due/sleeping endpoint holds exactly opposite delta, applied once; face sign/coefficient correctness | exact/roundoff; mutation-detected | wrong flux sign, dropped boundary/halo face, skipped pending, wrong face coefficient all detected (controls pass) |
| PC-5 | Adaptive 2:1 restriction/prolongation: constant field exact; repeated refine/coarsen mass/energy drift bounded; positivity; nonlinear averaging must not be used blindly | constant error <=1e-14; conservation <=1e-10; min>=0 | E5 constant error 0; conservation 3.46e-16; positivity min 1.0003; 46 refine + 6 coarsen events in E5, E11 46 refine/14 coarsen, conservation 0, L2 4.44e-3, min 1.125; nonlinear closure diagnostic 0.1166 reported; nonconservative coarsen mutant detected |
| PC-6 | Elliptic SPD: CG only on SPD; residual AND solution error checked; manufactured solution order; variable coefficient harmonic face; Neumann nullspace/compatibility; non-SPD rejected | residual <=1e-10; order >=1.7; solution error reported; nullspace compatible | E6 order 1.974, CG residual 7.1e-11 at N=63, solution error 3.40e-4; MGPCG 8 vs15 iterations but 1.67 vs0.94 ms wall; E7 contrast 1e-3..1e3 residual 5.08e-11, error 3.07e-13; Neumann variable K residual 8.04e-11, error 9.61e-10, nullspace metric ~0; incompatible RHS and non-SPD guard rejected |
| PC-7 | Phase/enthalpy + chemical ledger surrogate: phase bounds, positivity, chemical heat conservation (`H + C*Q` invariant), external ledger | conservation <=1e-10; min species >=0 | E8 conservation 1.54e-14; min species 5.67e-12; peak liquid 0.4564 kg; external 200000 J; vs dense 0; positivity violation mutant detected |
| PC-8 | Snapshot must contain tick/remainder/pending flux/event tail/version/generation; unsupported snapshot rejected (never silently accepted); stale generation/alias/tail loss detected | exact roundtrip hash; typed rejection | E9 roundtrip/replay parity true, wake 1, queue processed 1, 4548 B, 0.009 ms serialize; missing pending/event tail/remainder -> status 5/6/7 rejected; stale gen ->3 rejected; alias/tail/pending/remainder mutations detected |
| PC-9 | Remote sleeping event/wake/replay causality: event at remote sleeping block wakes and delivers payload; no lost event/pending/time | conservation <=1e-10; replay hash exact | E9 conservation <=1e-10, wake=1, queue=1, replay parity true; E12 offline combined 25 events, snapshot 33916 B, used 92160/300000 budget, conservation 1.85e-14, positivity 5.04e-13, error vs dense 0 |
| PC-10 | Memory cap / dense crossover / thrash fallback: bounded blocks reject extra allocations; dense fallback when sparse overhead high; adverse fallback overhead <=10% | active blocks <= max; fallback overhead <=10% | E10 fill 4/64: 3.50 B/cell and 2.97x faster; 16/64 slower (0.78x); crossover fill >0.25; full sparse 0.197x (dense better); final E10 churn fallback at 2 ticks total 12.000 ms vs dense 11.622 ms -> overhead 3.25% (within 10%); no-fallback 52.966 ms (4.56x dense); memory cap rejects 8, active 4 |

**Note on timing variance:** fallback/no-fallback fast timings are short
offline batches; the final recorded E10 values are fallback `12.000 ms` vs
dense `11.622 ms` (+3.25%). A prior pilot batch showed larger variance
(~13.999 vs 11.589 ms). Production acceptance still requires UE/RHI profile;
the prototype fallback policy is not claimed as production-ready.

## Explicit non-claims

- No UE/Chaos/TerraLab runtime, RHI/FPS, VRAM/GPU measurement; NO GPU run.
- No SMS fracture/continuum claim; E8/E12 phase/chem/damage are surrogate
  bookkeeping; SMS physics blockers remain.
- Sparse/adaptive/solver prototypes are `SYNTHETIC_REFERENCE`, not production
  baseline; adoption is conditional/DEFER until a real target seam/profile exists.
