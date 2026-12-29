# Gate C — localized SPH blockers, reproducers and options

Run: `python -B Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/tools/gate_c_reproducers.py --out Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/evidence/gate-c-reproducers.json`
(exit 0). Evidence: `evidence/gate-c-reproducers.json`. **No production source file was changed**;
production SPH stepping stays OFF. All remaining blockers touch model/formulation, integrator/CFL,
state-space semantics or tolerances -> **OWNER_DECISION_REQUIRED**; no exclusive UE build/test slot
exists (**LEASE_BLOCKED**), so no unverified source edit is proposed as "fixed".

## Localized blockers (with fresh reproducible numbers)

| ID | Class | Observed in offline reproducer (mirror) | Historical / SPF reference |
|---|---|---|---|
| SPH-B1 | discretization | Mixed `Block(2,4,1.0)`: rho max `1154.594` (+15.46% rho0), P max `3470.60 Pa = 1.735 B`, central spurious accel `82.2723 m/s^2`, all max `272.412 m/s^2` | Game SI-1 doc central `82.27`, all `272.412`; SPF C1 3D mixed: density max `0.5128 rho0`, P max `17.137 B`, spurious accel `~218 m/s^2`; `MIXED_RESOLUTION_SUPPORT=UNSUPPORTED` |
| SPH-B2 | integrator / step control | E-world `Block(2,4,1.0) dt=1/60`: N=3, dt_sub=5.5556 ms, peak rho `1311.144`, d(K+Uc)=`+0.633816 J`, ratios acoustic `2.9283` (>1), advective `0.5255`, accel `0.91694`, viscous `0`. L-column 64 grains/120 steps: 466 substeps, peak rho `2122.015`, ratios acoustic `6.20707`, advective `2.65648`, accel `2.06460`, viscous `0.000125` | SI-1 E-world: N=3, peak `1311.144`, dE `+0.633817`, acoustic `2.9283`; L-column: 467 substeps, peak `2122.015`, ratios `6.2071/1.3134/2.0646/0.000125`. Mirror matches peak/acoustic/accel/viscous; advection and remaining-count (`47` vs `37`) differ due float reduction order in mirror |
| SPH-B3 | dynamics / REST | L-column: remaining active `47/64`, vmax `49.12 cm/s` (> MicroSpeedCmS=1), first sleep frame 35; Gate B 27-grain bath 600 frames: `26/27` active, vmax `11.29 cm/s` | UE run-20261215-173338 known-red: `SphSleepFullPath` 497/512, `LakeSleepReturnsMass` 477/512 vmax 245.4 cm/s, `SphLedgerThawLatticeStep` 361/375; SI-1 L-column 37/64 active, vmax 0.714 m/s. Root cause class: real pressure dynamics after D2 fix do not reach `MicroSpeedCmS=1`; residual allowance blocks forced sleep; no hidden damping |
| SPH-B4 | model / formulation | Mixed-radius pair power defect: Game R0 `-171.40 W` vs SPF C1 `-3.55e-15 W` (SI double) | SPF-SPH-PRESSURE-ENERGY-REFERENCE-1: legacy power residual relative `1.4e-4`, FD mismatch `0.2676`, expansion error `1.332e-3 J` vs C1 `1.157e-6 J` |
| SPH-B5 | discretization / semantics | Coarse block merge `Uc 2.25364968 -> 2.27503284 J` (delta `+0.0213832 J`); split (numpy direction) `-> 2.26043269 J` | SI-1 doc `2.253649 -> 2.275032 -> 2.343095 J` (UE FRandomStream seed 13); SPF C2: M/P/L exact <=1e-12, delta_U/pressure jump reported, `compensation_J=0`, not automatic adaptation, thermal/cutting work NOT_MODELED |

## Options and cost comparison (not applied)

| Blocker | Option | Physical basis | Code/cost | Risk / status |
|---|---|---|---|---|
| B1/B4 | **OPT-M1 / OPT-F1** adopt SPF C1 symmetric pair-support force inside uniform patches | Exact discrete gradient of `U` for fixed H; power identity cancels; SPF measured FD `1.42e-8` | `StepForces` coefficient change; same one gradient per pair (~2 flops/pair); requires UE re-baseline of all pressure tests | Mixed interface still fails; changes force values on density gradients; owner `SPH-PRESSURE-ENERGY-1` |
| B1 | **OPT-M2** adopt SPF C2 uniform-patch policy with explicit `MIXED_RESOLUTION_UNSUPPORTED` refusal before state publication; uniform-only split/merge with reported jump | Verified reference policy: no mixed-support physics; mandatory physics never disabled | Policy guard in density/force/transitions/scheduler; existing mixed fixtures/tests must change behavior | Changes allowed state space; in-place resolution change blocked; reference-only, no production port; owner/Codex architecture decision |
| B1 | **OPT-M3** grad-h / resolution-consistent formulation | Not established; variable-h correction needed | High research + implementation cost | No accepted candidate; defer |
| B2 | **OPT-C1** local per-substep CFL scheduler (min H, current c/v/a/nu; SPF Case I) | Local acoustic/convective/accel/viscous limits satisfied per substep | `Step`/`CflSubstepCount` loop + O(N) rescan + adaptive substeps; E-world ratio 2.93 implies ~3x substeps (~9 vs 3), column 6.2 implies ~6x; UE perf re-measure | Frame spikes if unscheduled; owner integrator decision |
| B2 | **OPT-C2** narrow fix: use H_min (and current extrema) once per Step | Min support governs acoustic limit; cheaper conservative selection | Replace HMax/HMax-based extrema in `WaterSphCore.cpp:211-233`; N grows ~HMax/HMin (2x on 2/4 cm) | Still not re-evaluated inside substeps / density growth; requires UE verify; possible first bounded fix after owner decision |
| B2 | **OPT-C3** lower global fixed dt (1/240) | Uniformly smaller dt | Up to 4x all steps; no local adaptivity | Does not fix mixed-support worst case; not recommended alone |
| B3 | **OPT-R1** freeze REST gate, production stepping OFF | Observed vmax 11–71 cm/s > criterion; unresolved dynamics | 0 code | Known-red stays red; recommended preflight baseline |
| B3 | **OPT-R2** physical dissipation model (proper viscosity with thermal ledger) | Dissipate kinetic energy into audited heat; current `mu*10*W*Rel` is tuned lump | New kernel + ledger/tests; UE re-baseline; uncertain settling time | Changes dynamics; owner model decision |
| B3 | **OPT-R3** relax sleep criteria / add damping or clamps | None — masks instability without energy accounting | Low code, high integrity risk | Forbidden by mandate; NOT recommended |
| B3 | **OPT-R4** raise residual allowance / force hydrostatic merge | Numerical relaxation | Low | Weakens conservation semantics; owner tolerance decision |
| B4 | **OPT-F2** R1 fixed-H variational force (two kernel gradients per pair) | Variational derivative for fixed per-particle H | ~2x pressure gradient work | Mixed support still not consistent; owner decision |
| B4 | **OPT-F3** keep R0 baseline | None claimed | 0 | Power defect remains; no candidate claim |
| B5 | **OPT-T1** SPF C2 transition accounting (report delta_U/jump, compensation=0) | Discrete transition energy jump is discretization artifact; no invented credit | Transition checks + telemetry | Cannot hide cutting/thermal work; owner accepts non-zero jump |
| B5 | **OPT-T2** compensation ledger credit | Needs physical cutting/resolution-change law (not modeled) | Medium | Invented credit; SPF rejects; not recommended |
| B1/B2/B3 | **baseline: keep diagnostics only** | Production stepping OFF | 0 | No stability/conservation claim; known-red preserved |

## Why no narrow implementation fix was committed here

1. The only proven implementation bugs from Gate A history — D2 pressure scale `100^5` and AM-01
   additive merge volume — are already fixed at base HEAD and re-verified in Gate A offline checks.
2. Remaining blockers are model/formulation (R0 vs C1), integrator/step control (CFL), REST
   dynamics/dissipation, and transition semantics/tolerances. Changing them requires explicit owner
   decision per mandate §Гейт C.
3. No exclusive UE/UBT slot (**LEASE_BLOCKED**): any source edit could not be compiled or
   re-tested this session; untested edits are not acceptable evidence.
4. Recommended minimal Codex next step: pick one decision bundle — (a) adopt C2 uniform-patch
   policy + C1 force inside uniform patches (OPT-M2 + OPT-F1) and local CFL (OPT-C1/OPT-C2) with UE
   re-baseline, or (b) keep diagnostics-only baseline. Reproducers R1–R5 are small, deterministic
   and executable offline without a UE slot.
