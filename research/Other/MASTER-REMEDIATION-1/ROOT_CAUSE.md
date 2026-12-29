# ROOT_CAUSE — MASTER-REMEDIATION-1

- **Crack band E3/E06**: root cause is fixed softening strain independent of element size
  and including elastic overdrive in the reported fracture energy; crack-band scaling must
  use eps_f-eps0 = Gf/(ft*h), report overdrive separately, and keep actual ligament area.
  Partial crack without through-crack is not promoted to PASS.
- **HIGH04 PD**: coarse timestep gives large energy residual and unstable damage; candidate
  uses smaller dt, explicit fracture bucket, isolated system W_ext=0, momentum/angular
  momentum conservation, dt refinement convergence.
- **Water S1/S5**: RD3 baseline vmax 0.1364 m/s (V0) and 0.0884 m/s (V2 XSPH) exceed 0.01;
  mixed interface acceleration 611.6/191.2 m/s2 exceeds 0.981. XSPH damping is not physical
  viscosity; clamping pressure is forbidden. Kernel/boundary quadrature test only reduces
  free-surface density deficiency in a scoped 1D model; full DFSPH candidate remains NOT_RUN
  and FAIL is retained. C8 remains NOT_RUN because RD3 SPEC marks it NOT_RUN.
- **WATER_PROFILE_OPEN**: catalog CSV line 3400 (273 K, 373 K, 350016 J/kg) and
  TerraWaterCatalog.h agree; MaterialProfile.cpp:290 still contains a 334000 J/kg fallback;
  tests use 273.15/373.15 K. Root cause is split authority. Owner decision options A/B/C
  documented; production not changed.
- **Spacetime S06**: monopole far-field p95=2.3879% > 1% and tree scaling slope 1.5328 vs 1.5;
  synthetic quadrupole test reduces error on a bounded synthetic distribution, but original
  S06 stays FAIL pending the real candidate, adversarial distributions and equal workload.
- **Native**: source-only candidates cannot be accepted without build/test; static audit
  found no Reaper special branch, Character explicitly sets bStaminaResourcePresent=false
  (no stamina gate), no unordered containers, finite/deterministic tokens present.
- **New inter-system defects**: atomic rejection, duplicate/stale, cross-owner closure,
  save/reload, energy double counting, clock/portal, topology/material split and budget
  deferral are implemented as scoped CPU reference contracts and re-run in successor coupling.
