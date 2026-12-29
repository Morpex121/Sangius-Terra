# ERROR-BUDGET-CANDIDATE — AM-VECTORIZED-PHYSICS-KERNELS-RD-2

Status: **proposed candidate, NOT ratified, NOT canon, NOT production acceptance**.
All RD1 strict criteria are preserved unchanged as separate columns (`budget_strict`,
`status_strict` in `ACCURACY-MATRIX.csv`); candidate `status_candidate` never overwrites strict
FAIL. No epsilon is global: budgets depend on process/threshold/duration and the proposed
candidate values are derived from observable gameplay/visual/event scales, then evaluated on
independent oracles and holdout scenarios.

## Strict RD1 budgets (kept exactly)
Thermal T 1e-3 K; phase fraction 1e-4; phase transition step exact; enthalpy cycle 0.01 J/kg;
latent 1e-3 J; mass 1e-6 kg / rel 1e-12; rune cast T 1e-4 K; rune cost rel 1e-6; equality of
field constants/order exact; SPH known B2/B4 FAIL preserved; structural rel 1e-6; SMS BLOCKED;
gravity acceleration/force rel 1e-5; local position 1e-4 m; fall time 1e-4 s; orbit phase
1e-3 rad; pericenter 1e-4 rel; tidal 1e-4 rel; energy drift rel 1e-5; momentum/angular abs
1e-9 (and relative drift <=1e-5); COM 1e-6 m; speed PASS if speedup >=1.10 with p50/p95 spread
non-overlap else FAIL_SPEED/PARITY; diffusion L2 rel 1e-3 (carried from RD1 gate).

## Proposed game candidate budgets (scale/threshold derived, NOT ratified)
| Domain | Candidate | Derivation from observables (hypothesis, not canon) |
|---|---|---|
| Temperature | 0.05 K | ~0.1-0.2% of water 273-373 K phase span; below visible/hud threshold in current game; RD1 weak 0.037 K/step must remain resolvable (0.037 < 0.05) |
| Phase fraction / phase label | 0.01 fraction, label exact | HUD ice/vapor observability coarse; near-threshold timing still checked against oracle |
| Enthalpy/energy | 1.0 J/kg per trajectory | ~2.4e-4 K for water liquid, still instant phase threshold check uses exact energy oracle |
| Rune cast-mapped T | 1e-2 K | ~0.1 K/turn granularity; thresholds 373 K boiling still checked exactly; field deltas/order remain strict 1e-4 K |
| Gravity force/accel | 1e-4 rel | well below observable acceleration drift over gameplay; force law unchanged |
| Gravity local position | 2e-3 m (0.2 cm) | well below grain radius 2 cm / visual contact scale; strict 1e-4 m kept for authoritative state |
| Gravity orbit phase | 5e-3 rad | ~0.3 deg over 100 periods, far below visible orbital drift at gameplay scales |
| Gravity pericenter | 1e-3 rel | geometry-visible threshold; energy drift candidate 1e-3 rel over 100 orbits |
| Gravity tidal | 1e-3 rel | synthetic tidal load only; SMS fracture remains BLOCKED |
| Structural reference | 1e-4 rel | far above Q32 LSB (4.66e-6 rel) but SMS solver/strength BLOCKED regardless |
| Diffusion L2 | 1e-2 K | coarse visual field scale; strict 1e-3 kept |

## Holdout and observed separation (see `ACCURACY-MATRIX.csv`)
- Thermal: FP64/MIXED pass both; FP32 **fails strict and candidate** on weak same-sign
  0.037 K x 1e4 (-0.1269 K >0.05 K) and alternation/energy accumulation (enthalpy drift -289.8
  J/kg at 1e4; per-step FP32 rounding of 156.029 J is the dominant loss, not T drift alone);
  FIXED_INT64_Q1e6 passes strict T/enthalpy, contact energy balance 0.0169 J fails strict 0.01
  but passes candidate 0.1; FP16 fails both. Cooling/alternating/50 cycles/diffusion/contact
  holdout results are in CSV.
- Runes: FP64 exact; FP32 weak repeat 1e4 error 1.56e-3 K passes candidate 1e-2 but fails strict
  1e-4; 1e5 error 0.025 K fails candidate too. Field chain constants/order/grouping/threshold
  373 K checks stay strict/exact.
- Gravity: FP64 passes both; FP32/MIXED/FIXED/FP16 **fail candidate too** on long-orbit
  precision/cancellation/range (details in `GRAVITY-HANDOFF` equivalent section of
  `REPORT.md`); local frame x error 0.477 mm passes candidate (2 mm) while 3D norm 2.73 mm
  (z accumulation 2.69 mm) fails candidate — honest scale-dependent failure. BF16 chain strict
  can fail 5e-3 (0.39-1.57% observed across seeds); no candidate budget asserted.
- Structural: FP32 N16 passes strict, N256 rel 3.8e-5 fails strict 1e-6 but passes candidate
  1e-4; Q32 N16 1.70e-6 passes candidate, N256 overflows range (explicit overflow=1, both FAIL);
  SMS remains BLOCKED; no candidate can promote fracture/SMS.
- SPH: B2/B4 known FAIL preserved under pinned bundle and both budgets; FP16 H9 overflow FAIL;
  precision tuning does not fix model/CFL/REST defects (production SPH OFF).
- No threshold changes were made after results; any future change requires new SPEC revision
  preserving this evidence.
