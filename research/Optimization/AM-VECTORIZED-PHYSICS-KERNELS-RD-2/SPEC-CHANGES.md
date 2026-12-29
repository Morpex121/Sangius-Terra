# SPEC-CHANGES — AM-VECTORIZED-PHYSICS-KERNELS-RD-2

- SPEC revision 1 (`cbb031f9572399eb7964bdb7e00893e073dd047c`) was frozen and committed as the
  first content commit, before any RD2 implementation/experiment. No criterion, budget, holdout
  definition or required mutation was changed after results.
- Post-freeze clarifications recorded here (documentation only, NOT criterion changes):
  - Strict RD1 budgets are kept as-is; candidate game budgets are an additional separate column
    (`status_candidate`) and are never used to turn a strict FAIL into a PASS.
  - `diffusion_l2_rel_budget` strict 1e-3 / candidate 1e-2 are carried from RD1/declared in
    `ERROR-BUDGET-CANDIDATE.md`; accepted before analysis.
  - Two-body angular momentum absolute units on the 1e18 kg scenario are reported as
    `scale_note` (natural angular momentum ~1e23); the budget check is the relative drift
    vs natural angular momentum with strict 1e-5.
  - BF16 normalized chain error (8-bit significand, 0.39-1.57% across runtime seeds) can exceed
    strict 5e-3 depending on seed; reported with candidate N/A (no candidate budget asserted, no
    silent relaxation).
  - Contact finite-time oracle evaluates the exact linear ODE at t=10 s (not equilibrium Tc);
    contact energy-balance strict budget declared 1e-2 J / candidate 0.1 J before analysis of
    contact rows (fixed Q1e6 rounding accumulates 0.0169 J; recorded FAIL strict/PASS candidate).
- No changes to isolation rules, pins, required deliverables or status vocabulary.
