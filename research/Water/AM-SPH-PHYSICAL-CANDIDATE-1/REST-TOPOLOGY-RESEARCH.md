# REST non-termination and merge/split Uc jump — separate research report

Scope: investigation only under owner decision items 6 and predeclared T10/T11. **No artificial
zeroing of velocity/energy/pressure, no damping/clamp added, no sleep/CFL/tolerance change to make
tests pass, no production stepping enabled.** Candidate stages remain OFF.

## 1. REST non-termination (T10)

Evidence matrix: `evidence/rest-research-comparison.json` (aggregated), `evidence/rest-research.json`
(corrected candidate runner with gravity), preflight mirror files cited below.

- **Production/legacy R0 mirror, full StepSleep criteria unchanged** (Python `offline_sph_model.py`
  from base preflight package; gravity 980 cm/s² in Game cm units):
  - Bath 3×3×3, 600 frames, baseline tuned viscosity 0.018 Pa·s: 26/27 active, vmax 11.2937 cm/s,
    first sleep frame 194, max substeps 8 (matches preflight S2b).
  - Bath 3×3×3, 600 frames, viscosity 0.0: 24/27 active, vmax **221.75 cm/s**, first sleep 333.
  - Preflight L-column R0 mirror (baseline viscosity): 47/64 active, vmax 49.12 cm/s, peak rho
    2122.015, 466 substeps, CFL ratios acoustic 6.2071/advective 2.6565/accel 2.0646 (historical;
    `Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/evidence/gate-c-reproducers.json` R3).
  - Historical UE evidence `run-20261215-173338`: `SphSleepFullPath` 497/512 active,
    `LakeSleepReturnsMass` 477/512 active vmax 245.425 cm/s, `SphLedgerThawLatticeStep` 361/375.
- **Candidate C1/C2/local-CFL research runner** (pressure + gravity **−9.8 m/s² z** + hard boundary,
  no viscosity force, no sleep/wake/coarsen implementation; output `evidence/rest-research.json`,
  binary `candidate/research_runner.cpp`, 600/120 frames dt=1/60 s):
  - `bath_3x3x3_600frames` (27 grains, basin [-1,-1,0]..[1,1,1] m): 27/27 remain (no sleep);
    vmax final **0.9486 m/s (94.9 cm/s)**, peak 2.494 m/s; gravitational potential Ug nonzero
    (initial total 0.26798 J, final 0.08156 J; energy loss only through hard-boundary contacts/
    position projection); 18,114 substeps.
  - `l_column_64grains_120frames` (64 grains, wider basin [-0.2,-0.2,0]..[0.2,0.2,1] m, bottom
    resting on floor z=0): 64/64 remain; vmax final **1.019 m/s (101.9 cm/s)**, peak 2.533 m/s;
    total energy 6.26765 -> 2.17593 J (boundary contacts only); 1,846 substeps.
  - Research runner uses CFL safety 0.2 (recorded in output) instead of candidate default 0.8 solely
    to finish long trajectories without repeated post-check refusal; this is a diagnostic parameter,
    not an acceptance tolerance change; acceptance T7 uses default 0.8. A tiny deterministic lateral
    perturbation 1e-3 m breaks exact symmetric lattice crossing that otherwise triggers the candidate
    near-coincident guard; both scenarios have active gravity (Ug ≠ 0 in trace).
  - Candidate core has no bulk dissipation/viscosity force (legacy production tuned lump
    `mu*10*W*Rel` intentionally not ported/removed here). Without bulk dissipation, conservative
    pressure+gravity dynamics keeps oscillating; hard-boundary impacts remove some energy but do not
    bring vmax below `MicroSpeedCmS=1 cm/s` within the test window. Even R0 without tuned viscosity
    is worse (221.75 cm/s); with tuned viscosity still 11.29 cm/s and known-red.

Conclusion: REST non-termination is a **model/dissipation gap**, not a threshold typo. Raising
sleep criteria, zeroing velocity/energy/pressure, adding hidden damping, or clamping pressure
would mask physics and is rejected. Required owner decision: either (a) keep sleep/REST path
disabled while production stepping stays OFF (current), or (b) approve a separate physical
dissipation model (e.g., physical viscosity term) that converts dissipated kinetic energy into an
audited thermal/enthalpy ledger with tests, followed by UE re-baseline (preflight OPT-R2).
Candidate v1 intentionally does not implement sleep/wake/coarsen merging; its stepping test matrix
does not claim sleep termination.

## 2. Merge/Split Uc jump (T11)

Evidence (`evidence/native-tests.json` T9/T11, `evidence/spf-parity.json` transition_parity,
preflight `gate-c-reproducers.json` R5):
- C2-allowed isolated uniform transition coarse grain ↔ 8 fine grains (all children same H class,
  exact M/P/L about origin): split `Uc` jump **−0.407124104 J**, mean pressure jump
  **+20.59121333 Pa**; reverse merge **+0.407124104 J**, **−20.59121333 Pa**; `compensation_J=0`,
  `safe_for_automatic_adaptation=false`, thermal/cutting work NOT_MODELED. SPF committed
  `sph_uniform_patch_policy.evaluate_transition` in isolated archive gives identical values
  (max delta < 1e-9, parity PASS).
- Legacy coarse block merge (preflight R5, production mirror): `Uc 2.25364968 -> 2.27503284 J`
  (Δ +0.02138316 J), split (numpy direction) -> 2.26043269 J; UE FRandomStream split gives
  2.343095 J (direction-dependent). No external work; jump is a discretization artifact of
  density/EOS re-evaluation across representation change (same class of artifact SPF reports as
  −0.171755 J / +20.591 Pa at its dx 0.03 vs 0.015 fixture).
- Candidate C2 policy refuses a merge whose result would overlap a different-resolution neighbor
  (`TRANSITION_REFUSED_MIXED_RESOLUTION`, T9) and refuses a moving transverse merge that loses
  point-particle orbital angular momentum (`TRANSITION_REFUSED_INVARIANT_VIOLATION`, L error
  3.2e-5 kg·m²/s, T9). Thus automatic coarsening inside mixed-resolution patches is blocked;
  uniform transitions require explicit proposal/atomic invariant checks.

Conclusion: the jump is uncompensated and direction-dependent; it must not be hidden or credited
with invented compensation. Owner decision required whether to adopt SPF C2 policy (accept reported
jump with compensation=0, no automatic adaptation, transitions still explicit/owner-controlled) or
define a physical cutting/resolution-change energy law (out of scope; would be a model extension).
