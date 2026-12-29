# CHANGELOG — ELECTROMAGNETIC-MATTER-INTERACTION-RD-1

## 2026-12-24 — SPEC frozen v1 (commit 1: ownership+spec)

- Created FILE_OWNERSHIP.md, SPEC.md, SPEC.json before any experiment.
- No post-result threshold edits. Any future correction must be appended here with date, reason,
  old raw preserved.

## 2026-12-24 — Audit/source notes (same session, pre-experiment)

- Base verified: codex/central-integration-1 @ 7abb51be6d543091abc9835c6a63f0f2b225ccae.
- Existing production EM code located: Physics/EMNetworkSubsystem.*, Physics/EMTuning.h,
  Runes/RunePhysicsComponent.* (Lorentz force, StoredCharge, lightning discharge),
  Runes/RuneChargeMaterial.h, Magic/CanonicalSpells.cpp (Lightning -> InjectCurrent),
  Runes/FieldState.h (ElectricPotential, MagneticField fields).

## 2026-12-24 — SPEC v1 corrections before first committed raw (thresholds NOT weakened)

The following were internal consistency/definition errors in SPEC v1 found during
pre-commit calibration. No threshold was weakened; no old committed raw exists (the
pre-commit exploratory numbers were discarded, not used as acceptance evidence).

1. E03e: SPEC v1 asked backward Euler to show error ratio in [1.7,2.3] for RC. BE is
   first order by construction; the 2nd-order criterion is measured on the trapezoidal
   MNA variant (SPEC already lists it). BE remains recorded as `be_first_order_err`.
2. E04b: the [3.5,4.5] interval is the error-reduction factor after dt halving (RK2),
   i.e. ratio, not log2 ratio (order=2.0). Recorded as `tdep_halving_ratio`.
3. E06e: the original wording "two opposite charges in fixed external B keep total
   momentum drift <=1e-10" is physically incorrect once velocities diverge in external B
   (the fixed field is an open momentum reservoir). Corrected check: book the external
   magnetic impulse and verify mechanical momentum change equals the booked external
   impulse (<=1e-10) while the symmetric pair channel cancels exactly (<=1e-10).
4. E07b: the leading far-field oracle mu0*pi*a^2*b^2/(2d^3) has 1.20% truncation error at
   d=2 m (a=0.1,b=0.15), larger than the frozen 1% tolerance while the model itself is
   correct (reciprocity passes). Oracle upgraded to the exact coaxial-loop elliptic
   integral; tolerance unchanged.
5. E12a/b: explicit Yee leapfrog naive quadratic energy oscillates bounded ~3e-5 at S=0.9
   (not machine-exact). Exact discrete-energy conservation and PEC reflection are measured
   with implicit midpoint (CN-FDTD) variant of the same Yee-staggered grid; explicit Yee
   remains for Mur ABC check and the CFL>1 mutant (documented growth). Production FDTD is
   still DEFERRED. Tolerance 1e-10 unchanged.
6. E13: thermal patch implemented as conservative 1D P1 FEM (linear elements, lumped
   capacity, Dirichlet walls) with curvature equidistribution adaptive remesh (energy-
   preserving remap) instead of split-only cell-centred FV; t_end=1.0 s synthetic.
   Frozen thresholds unchanged (max err <=2e-3*peak, cell ratio <=0.5, ledger <=1e-9).

Additional pre-commit calibration note (same session):
- In the first pre-commit mutant dry-run two mutants survived because the oracle accidentally
  reused the mutated parameter (E07 Faraday oracle emf, E07 diffusion oracle delta). The oracle
  was decoupled from the mutant path (physical emf/delta kept fixed for oracle; mutant only in
  model path) and both were re-killed. No threshold changed.
- The E13 equidistribution tuning (hi_rel=4.5e-4, floor_frac=0.015, remesh_first_step=5) was
  chosen during pre-commit calibration of the adaptive scheme; frozen SPEC thresholds were not
  altered. Exploratory numbers are not acceptance evidence; raw/ is the first committed run.
- Benchmarks Poisson fixture switched to variable-coefficient manufactured solution so PCG
  iteration counts are meaningful (single eigenvector RHS converged in 1-2 iterations).
