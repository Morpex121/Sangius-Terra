# SPF-SPH-REFERENCE-PLAN

Reference study of PySPH (BSD-3-Clause, head `1cd3dea9...`) and DualSPHysics (LGPL-2.1, head `92c27e03...`). No code copied; no solver replacement; production SPH stepping remains OFF.

## Known SPF/Terra blockers to respect

- `SPH-PRESSURE-SI-1` BLOCKED: dimension correction accepted only in tested scope; gate still blocked.
- Next physical gate: `SPH-PRESSURE-ENERGY-1` (pressure-work energy consistency).
- Open: insufficient CFL, variable resolution anomalies (`SPH-RESOLUTION-CONSISTENCY-1`), REST regressions (`LakeSleepReturnsMass`, `SphLedgerThawLatticeStep`, `SphSleepFullPath`), high interacting workload cost.
- REST-THERMAL accepted only for homogeneous single-phase water; whole-lake cast residual observed; not general.

## Reference equations/components (study only — do not mix blindly)

From PySPH WCSPH:
- Tait EOS: `p = (c0^2 rho0 / gamma) * ((rho/rho0)^gamma - 1)`, sound speed `c_a = sqrt(dp/drho)`.
- Continuity: `d rho_a/dt = sum_b m_b (v_b - v_a) . grad W_ab`.
- Momentum: `-sum_b m_b (p_a/rho_a^2 + p_b/rho_b^2) grad W_ab`.
- Summation density: `rho_a = sum_b m_b W_ab`.
- Predictor-corrector integration; dynamic boundary particles; Monaghan artificial viscosity; delta-SPH density diffusion; XSPH shifting; variable h (`h = hdx * (m/rho)^(1/d)` with neighbor rebuild); adaptive timestep from `dt_cfl`, `dt_force`, `dt_visc`; transport velocity/Adami wall BC variants.

From DualSPHysics:
- Cubic/quintic kernels; Tait EOS; continuity/momentum; artificial/laminar/SPS viscosity; delta-SPH and delta-plus density diffusion; Fickian particle shifting with free-surface correction; Verlet/symplectic position Verlet; variable dt from CFL/force/viscous limits; DBC/mDBC boundary conditions; fluid-driven rigid objects.

## Compatibility hazards (must be checked before reuse)

1. Pressure EOS, continuity form and momentum pressure-gradient form must be dimensionally and discretely consistent. Current SI correction is not proof of pressure-work energy consistency.
2. Density diffusion (`delta-SPH`, `delta+`) changes continuity/energy behavior; do not add it to hide density noise or energy drift.
3. XSPH/shifting changes particle advection; it is not mass/energy conservation fix.
4. Variable smoothing length/variable radius changes kernel normalization and self-density; mixed resolution needs a dedicated consistency contract.
5. Boundary conditions (DBC/mDBC/dynamic/ghost) have different mass/energy/impulse behavior; cannot be swapped ad hoc.
6. Integration scheme (Verlet/symplectic/predictor-corrector) interacts with dissipation/density evolution; test invariants per full scheme.
7. No numerical stabilization is allowed to mask non-conservation of energy/momentum.

## Required independent benchmark suite (plan; not implemented in this gate)

Each case must define exact initial state, units, duration/dt convergence, and independent oracle:
1. **Two-particle interaction**: pair force antisymmetry and momentum conservation; analytic pair force oracle at fixed density/pressure.
2. **Uniform lattice**: rest density/pressure/acceleration; zero drift; mass and momentum exact.
3. **Compressed lattice**: controlled compression/expansion; pressure-work vs kinetic+internal energy balance; dt→0 convergence.
4. **Mixed-resolution interface**: variable-radius/variable-h consistency; pressure/force continuity; no self-density blow-up.
5. **Free expansion**: isolated patch expands without external work; total energy (kinetic+internal+potential) conserved within declared tolerance.
6. **Hydrostatic column**: pressure profile vs analytic hydrostatic `p(z)=p0+rho g h`; rest stability; boundary support.
7. **Dam break**: benchmark-style qualitative/quantitative comparison to reference data; mass/momentum/energy budget; no wall penetration.
8. **Solid boundary contact**: no-penetration, impulse/force transfer to boundary/rigid body, momentum conservation, energy/work accounting.

Acceptance metrics:
- momentum/angular momentum drift;
- kinetic + internal/potential energy drift with dt→0 convergence;
- pressure-work residual against independent integral;
- pressure profile against analytic; density continuity at mixed interface;
- cost per active grain/substep (NullRHI or CPU, not FPS claim);
- known-red REST tests stay visible; no assertion weakening.

## Gate sequence recommendation

1. Finish an independent reference harness + oracles (research-only, no production stepping).
2. Run `SPH-PRESSURE-ENERGY-1` formulation comparison against the oracle; only then consider CFL/resolution/REST gates.
3. Only after physical gates pass, consider any integration into SPF Core/UE; keep production SPH stepping off until then.
4. License review before reusing any PySPH/DualSPHysics code; LGPL-2.1 for DualSPHysics, BSD-3 per-file for PySPH.

Status: **REFERENCE_ONLY / benchmark plan documented, not implemented.** No SPH solver changes in SPF-EXTERNAL-TECH-1.
