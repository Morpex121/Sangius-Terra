# SPEC — MASTER-REMEDIATION-1 (frozen before fixes)

Machine-readable: `SPEC.json`. Frozen criteria:
- Crack band: Gf=120 J/m2, ft=3 MPa, E=30 GPa, A_nom=0.15 m2, h=[0.03,0.015,0.0075] m,
  rel tolerance 1e-6, overdrive excluded from Gf, partial crack without through-crack = FAIL.
- HIGH04 PD: 40 particles, dx=0.025 m, s0=0.02, dt 2e-5/1e-5/5e-6, W_ext=0, drift 0.5 m/s,
  damage spread <1e-6, numerical residual <1e-3*KE_start and decreasing under dt refinement.
- Water: S1 vmax<=0.01 m/s and mixed interface accel<=0.981 m/s2 remain hard FAIL criteria;
  no hidden clamp/damping, XSPH not declared viscosity, C8 NOT_RUN per original SPEC.
- Matter/EM: no silent choice 273/273.15, 373/373.15, 334000/350016; owner decision required.
- Spacetime: S06 threshold 1% and scaling 1.5 unchanged; Python timing is not GPU timing.
- Native: static only, BUILD=NOT_RUN, no compile PASS.
Any SPEC change requires separate commit/changelog and preserves raw/before.
