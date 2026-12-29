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

## SPF-SPH-REFERENCE-1 implemented (2026-12-16)

Status: **REFERENCE_BENCHMARK_ONLY / 8-case corpus implemented and passing**; production SPH stepping remains **OFF** and no Terra blocker/known-red REST test is cleared or weakened.

- Corpus: `Data/Reference/sph_reference_cases.json` (exact initial state/units/duration/dt/oracle/acceptance for all 8 planned cases; reduced 1D/invariant cases explicitly labeled).
- Independent harness/oracles: `Core/python/spf/sph_reference.py`; CLI `python CLI/spf.py test sph_reference`; MCP `physics_test(suite="sph_reference")`; `Tests/test_sph_reference.py`.
- Evidence: `Evidence/sph-reference.json` — 8/8 PASS; `SPH-PRESSURE-SI-1`, `SPH-PRESSURE-ENERGY-1`, CFL/resolution/REST blockers preserved; `clears_blockers: []`; no production SPH/C++ code changed.
- Measured notes: two-body/free-expansion Verlet error converges ~O(dt^2); compressed 1D spring lattice energy drift at finest dt ~6.6e-7 J; hydrostatic pressure residual ~7.9e-16 relative. Mixed-resolution Gaussian interface density jump ~4.6% is amplified by Tait gamma=7 to ~0.375*B pressure difference (reported honestly under a 0.50*B sanity bound; strict pressure continuity remains future formulation work). Dam-break case is a reduced 1D vertical invariant/analytic bounce corpus, NOT a full 2D reference-data validation.
- Next: use these oracles in a dedicated `SPH-PRESSURE-ENERGY-1` formulation comparison gate; do not enable production stepping or claim REST/CFL acceptance from this reference pass.

## SPF-SPH-PRESSURE-ENERGY-REFERENCE-1 implemented (2026-12-16)

Status: **RESEARCH_ONLY / 10-case numerical reference corpus A–J implemented and passing**; production SPH stepping remains **OFF** and no Terra blocker/known-red REST test is cleared or weakened. Full derivation and audit notes: `SPF-SPH-PRESSURE-ENERGY-REFERENCE-1.md`.

- Independent double-precision SI Python solver `Core/python/spf/sph_pressure_energy.py` + suite `sph_pressure_energy_suite.py`: pinned historical/common-H Poly6/Tait formula compared against one mathematically consistent fixed-H variational barotropic candidate derived from `u(rho)` with `du/drho=P/rho^2`; deterministic ordered pairs, explicit work counters, structured refusals (no hidden rho/v/P clamps), local-support CFL scheduler with re-evaluation and explicit `CFL_WORK_EXHAUSTED` refusal, velocity Verlet + alternate kick-drift, reduced conservative penalty-wall/gravity fixtures, event-split 1D solid-contact fixture.
- Predeclared corpus: `Data/Reference/sph_pressure_energy_cases.json` (A two-particle equal/mixed/only-larger-support + FD energy gradient; B uniform periodic lattice + free-surface control; C compressed/acoustic internal energy + dt convergence; D mixed-resolution interface controls/density jump/pressure amplification; E closed free expansion dt convergence; F reduced hydrostatic column/gravity/boundary ledger; G reduced dam-break block honestly scoped; H solid contact static/moving wall work identity; I local-support CFL/work refusal; J negative pressure/near-coincident/invalid/dense/refusal/work counters).
- Evidence: `Evidence/sph-pressure-energy-reference.json` — 10/10 PASS; `classification=RESEARCH_ONLY`; `production_sph_stepping=OFF`; `clears_blockers=[]`; no production SPH/C++/Terra code changed.
- Measured highlights: candidate finite-difference energy gradient matches to ~1.4e-8 rel with O(eps²)-like convergence while legacy common-H mismatch ~0.268; closed-free-expansion candidate O(dt²) energy convergence ratio ~16, finest error ~1.2e-6 J, legacy finest error ~1.3e-3 J; mixed-resolution fixed-H candidate still shows ~0.2008 rho0 density jump amplified by Tait gamma=7 to ~2.74 B pressure difference — strict pressure continuity NOT achieved and remains open formulation work; reduced hydrostatic ledger residual ~0.40%; local-support CFL limit ratio ~0.577 vs max-H and ~0.529 compressed/uniform.
- Audits only: thermal bridge 7 staged files + fail-on-drift confirmed in wrapper; direct UBT bypass and revision-hash limitations registered as known issues without changing bridge; SAR observed read-only (external head moved `d3dfb26` -> `bbed321a` during the gate; latest in `Evidence/sar-compatibility-audit.json`) with `PARTIAL_SEMANTIC_MISMATCH_CONTRACT_ONLY_NOT_RUNTIME_INTEGRATION`; mandatory-support-never-rotated/released and explicit over-cap refusal invariant preserved; SPF SAR fixture cost-status enum defect registered for a separate gate.
- Next: use the reference oracles/results in a dedicated `SPH-PRESSURE-ENERGY-1` formulation/design decision gate; do not enable production stepping or claim REST/CFL/mixed-resolution acceptance from this reference pass.

## SPF-SPH-MIXED-RESOLUTION-1 implemented (2026-12-16)

Status: **RESEARCH_EXECUTED / PASS; CANDIDATE_ACCEPTANCE=NONE_ACCEPTED; MIXED_RESOLUTION_SUPPORT=MIXED_RESOLUTION_UNSUPPORTED; PRODUCTION_INTEGRATION=NOT_STARTED_OFF**. Production SPH stepping remains OFF; blockers and known-red tests preserved; no production/Game/SAR change; no UE.

- Predeclared 3D spec `Data/Reference/sph_mixed_resolution_spec.json`; independent solver `Core/python/spf/sph_mixed_resolution.py`; tests `Tests/test_sph_mixed_resolution.py`; doc `SPF-SPH-MIXED-RESOLUTION-1.md`; evidence `Evidence/sph-mixed-resolution.json`; CLI/MCP allowlisted suite `sph_mixed_resolution`.
- Main baseline checks A/D/E/I repeated with original fixtures/tolerances (full A–J remains preserved prior); actual order computed from actual dt ratios (~2.0 for E; ratio 16 at dt x4 is not order 16); old Gaussian 4.6% vs Poly6 20.08% interface jumps are not directly comparable; CFL ratio not FPS.
- Controls R0 common-H / R1 fixed-H variational + candidates C1 symmetric pair-support conservative / C2 uniform-patch policy fixed-H evaluated on 3D corpus A–H. C1 energy-consistent/FD ~1.4e-8/order ~2.0/split-merge exact M/P/L but fails mixed-interface thresholds (density max .5128, pressure max 17.137 B, spurious accel ~229 m/s²); C2 uniform scope passes and explicitly refuses mixed support `MIXED_RESOLUTION_UNSUPPORTED` (no forced merge). Safe uniform-patch policy reference recorded; next single engineering gate proposal `SPF-SPH-UNIFORM-PATCH-POLICY-1` (no production integration).
