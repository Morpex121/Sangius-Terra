# CHANGELOG — MASTER-REMEDIATION-2

## 2026-12-24

- Created `Game-MasterRemediation-2` from `7ad3a5fe` on `terralab/master-remediation-2`.
- Froze SPEC/Gate registry before fixes (addressing audit findings F-AUD-01..09).
- Gate A: versioned fail-closed aggregator, mandatory registry, negative controls,
  AST literal-True lint, separate harness/physical verdicts; reproduced old false PASS.
- Gate B fixture sizing corrected BEFORE freezing results (tolerance unchanged):
  alpha=300 1/s so expansion outruns elastic unloading wave, T_end=0.2 ms,
  dt=[6.25e-8,3.125e-8,1.5625e-8] to resolve fracture events; original E3/E06
  parameters, Gc=300 kJ/m2, sigma0=30 MPa, A_nom=0.15 m2 unchanged.
- Gates B-F: independent CPU reference physics/EM/water/transactions/structural
  evidence; original FAILs preserved honestly; mutations executable.
- Gate G: native successor worktree `Game-CrossSystemCouplingNative-3`
  (`terralab/cross-system-coupling-native-3` @ `936af04d38f6b6d16365742e57046db44d6715df`)
  source-only contracts/tests, default OFF, not compiled; other native physics
  transfers OPEN with reasons; BUILD/CPP_TEST/UE/RUNTIME NOT_RUN, GPU NOT_MEASURED.
- Gate H: deterministic evidence split from telemetry; strict manifest and
  disposable git-archive replay twice; negative manifest controls.
- No production callsites/config/assets changes; no merge/push; PRODUCTION_ACCEPTANCE=false.
