# AM-SPH-PHYSICAL-CANDIDATE-1 — Mathematical specification (predeclared)

Frozen before implementation; machine-readable companion `SPEC.json` (SHA-256 in `SPEC.sha256`).
Scope: bounded uniform-patch SPH candidate combining SPF C1 force with C2 uniform-patch policy
and local CFL substep control. Not a mixed-resolution solver; not production stepping approval.

## 1. Units and applicability

- SI, double precision: length m, mass kg, time s, velocity m/s, acceleration m/s^2, density
  kg/m^3, pressure Pa, energy J. Compact support `H_i = 2 r_i` (m), fixed per particle.
- Applicability: one interacting patch whose particles share one resolution class
  (`|H_i - H_j| <= 1e-9 * max(H_i, H_j)` for every interacting pair, SPF uniform-policy tolerance).
  Distinct classes are admissible only when every cross-class pair has `d_ij >= max(H_i,H_j)`
  (strict support: `d == max(H)` is non-interacting, SPF boundary tolerance 0). Any overlapping
  mixed-class pair is refused atomically with `MIXED_RESOLUTION_UNSUPPORTED` before density/force/
  state publication (`mixed_physics_computed=false`). No hidden matter loss, no silent resolution
  change, no clamp of rho/v/P.
- Validation/refusals: non-finite vectors/fields, mass<=0, radius<=0, duplicate ids ->
  `INVALID_INPUT`; >4096 particles -> `BUDGET_EXCEEDED`; distinct pair distance <=1e-9 m ->
  `REFUSED_NEAR_COINCIDENT_PARTICLES` (SPF reference minimum pair distance).

## 2. Kernel, EOS, internal energy (identical to SPF C1 / R1 / R0)

Poly6 3D for `0 <= r < H`:
`W(r,H) = 315/(64*pi*H^9) * (H^2 - r^2)^3` [m^-3], `W(0,H)=315/(64*pi*H^3)`.
`grad_i W(r_ij,H) = -945/(32*pi*H^9) * (H^2 - r^2)^2 * (x_i - x_j)` [m^-4] for `0<r<H`; 0 otherwise.
Tait EOS: `P(rho) = B*((rho/rho0)^gamma - 1)`, `B=2000 Pa`, `gamma=7`, `rho0=1000 kg/m^3`,
unclamped (negative pressure diagnostic). `dP/drho = B*gamma/rho0*(rho/rho0)^(gamma-1)`,
`c(rho)=sqrt(dP/drho)`. Barotropic specific internal energy with `u(rho0)=0`:
`u(rho) = (B/rho0)*[((s^(gamma-1)-1)/(gamma-1)) + 1/s - 1]`, `s=rho/rho0`;
discrete internal energy `U = sum_i m_i u(rho_i)` [J].

## 3. Candidate force/density (OPT-F1 = SPF C1 inside uniform patch)

Symmetric pair support `H_ij = max(H_i, H_j)`.
Density: `rho_i = m_i W(0,H_i) + sum_{j!=i} m_j W(r_ij, H_ij)` (symmetric in pair for C1;
equals R0/R1 inside a uniform-H patch).
Force: `F_i = -sum_{j!=i} m_i m_j * (P_i/rho_i^2 + P_j/rho_j^2) * grad_i W(r_ij, H_ij)`.
Pair computed once and applied with opposite signs (`F_j = -F_i`), central along `x_i-x_j`.
Acceleration `a_i = F_i/m_i + g` (gravity vector `g`, default 0). Candidate core has no viscosity
term; legacy production viscosity `mu*10*W*Rel` is outside this conservative package and remains
unchanged (separate REST/dissipation investigation; not silently ported/removed in production).
Power identity for fixed H: `dU/dt = sum_i m_i P_i/rho_i^2 drho_i/dt`,
`drho_i/dt = sum_{j!=i} m_j grad_i W(r_ij,H_ij) . (v_i - v_j)`; consistent C1 gives
`sum_i m_i v_i . a_i + dU/dt = 0` up to floating rounding.

## 4. Time integration and local CFL (OPT-C1/C2)

Integrator retained from production (NOT authorized to change): explicit kick-drift Euler
`v <- v + a dt_sub`, `x <- x + v dt_sub`, then optional hard-box boundary resolve identical to
production (supported contact e=0 below `WakeImpactSpeedCmS`, real impact restitution 0.2;
position projection is a non-conservative external contact and is accounted separately, not hidden).
Local CFL is recomputed at the START of every substep from current density and acceleration:
`H_min=min_i H_i`; `c_max=max_i c(rho_i)`; `v_max=max_i |v_i|`; `a_max=max_i |a_i|`;
`nu = viscosity_Pa_s/rho0` (if >0).
`dt_acoustic = 0.4 H_min / c_max`;
`dt_advective = 0.4 H_min / v_max` (if v_max>0);
`dt_viscous = 0.125 H_min^2 / nu` (if nu>0);
`dt_accel = sqrt(0.25 H_min / a_max)` (if a_max>0; enforced here, diagnostic in production).
`dt_limit = min(acoustic, advective, viscous, accel)`; safety factor `0.8`:
`dt_sub = min(remaining, 0.8*dt_limit)`; if non-finite/<=0 -> `REFUSED_CFL_INVALID_STATE`.
Every accepted substep must satisfy start ratios (dt_sub / each limit) <= 0.8 and post-substep
acoustic check (dt_sub * c_post / (0.4 H_min_post)) <= 1.0; no silent dt increase.
Work budget: default max_substeps=4096, max_pair_visits=0 (unlimited; configurable). Refusal
`CFL_WORK_EXHAUSTED` returns remaining_s/substeps/pair_visits with state at last completed
substep; no partial integration of refused substep; budget never overrides CFL limits.
Density/force pair visits counted explicitly (brute force O(N^2) distinct pairs reference core).

## 5. C2 policy and transitions (no silent resolution change)

State policy identical to SPF-SPH-UNIFORM-PATCH-POLICY-1 semantics: uniform patch supported;
separate non-overlapping classes allowed; mixed overlap refused. Transitions SPLIT/MERGE take an
EXPLICIT proposal (source/children/child definitions including masses/positions/velocities/H).
The resulting full configuration is validated first (mixed conflict -> `TRANSITION_REFUSED_MIXED_RESOLUTION`);
then invariant check about declared origin: mass, linear momentum and angular momentum errors
must satisfy `err <= max(1e-12, 1e-12 * max(1, |before|, |after|))` (SPF C2 constants); otherwise
`TRANSITION_REFUSED_INVARIANT_VIOLATION`, input unchanged. Allowed transition commits atomically
and reports `delta_U_J`, `pressure_energy_jump_Pa`, `compensation_J=0.0`, thermal/cutting work
`NOT_MODELED`, `safe_for_automatic_adaptation=false`; no invented compensation credit.
Moving merge with relative transverse velocity loses orbital angular momentum in a point-particle
model and is therefore refused by the invariant check; this is reported, not hidden. Candidate
stepping never calls transitions automatically.

## 6. Predeclared verification criteria / tolerances (test matrix T1..T12)

- T1 policy: mixed overlapping pair (2/4 cm at d=3 cm) refused `MIXED_RESOLUTION_UNSUPPORTED`,
  state byte-unchanged; same-class boundary `d=max(H)` allowed, `d=max*(1-1e-9)` refused; gap
  separate classes allowed; input invalid cases refused.
- T2 C1 kernel/EOS: Poly6 normalization quadrature 1 +/-1e-5; grad vs central FD rel <=1e-5;
  EOS derivative FD rel <=1e-6; u'(rho)=P/rho^2 FD rel <=1e-6.
- T3 density/force vs independent Python oracle: max relative error <=1e-12 for density, pressure,
  acceleration on mixed masses/equal H and uniform patches (both double SI).
- T4 mass/linear/angular momentum over pressure-only g=0 no-boundary steps: mass exact; net
  momentum drift <=1e-12 * max(1, sum|m v|); angular drift <=1e-12 * max(1, sum|r x m v|).
- T5 discrete work consistency: normalized power residual <=1e-10; force vs -dU/dx FD rel <=1e-6
  (eps 1e-6 m); compare R0 legacy residual >=1e-4 (same fixture).
- T6 convergence/energy: closed isolated compressed uniform patch dt ladder [4e-4,2e-4,1e-4] s
  (same horizon): explicit Euler expected first order; measured energy error vs dt order
  p>=0.9 and finest |dE| <=1e-3 J (raw values reported; no tolerance loosening after run).
- T7 local CFL: uniform fine/compressed/accelerated fixtures every substep start ratio <=0.8+1e-12
  and post acoustic ratio <=1.0; violent fixture without local CFL (legacy HMax/N-once) exceeds 1
  (reproducer); work budget refusal returns `CFL_WORK_EXHAUSTED` with unchanged state at last
  completed substep.
- T8 determinism: repeated independent runs (and reversed particle input order -> canonical
  id-sorted state) bitwise identical double arrays & state hash; no RNG in Step.
- T9 transitions: static merge/split exact M/P/L (<=1e-12) allowed, delta_U/pressure jump reported,
  compensation=0; moving transverse merge refused invariant violation; mixed-neighbor merge
  refused mixed; input unchanged on refusals.
- T10 REST research (separate report, NOT a pass/fail tolerance change): run production-mirror R0
  and candidate C1/local-CFL columns (with/without baseline tuned viscosity as separate cases),
  report active count, vmax, K/U/gravity/boundary energy trajectory; no zeroing/damping/tolerance
  change; measured facts drive recommendation.
- T11 merge/split Uc jump research: measure uniform coarse 4/4 merge/split Uc/pressure jumps and
  invariant refusals; confirm discretization jump uncompensated; document as owner decision.
- T12 contracts: machine-validated migration contract for MakeWaterProfile (catalog authority,
  versioning, provenance, historical-state compatibility, no silent replacement) + WMS water
  provider contract + ARS read-only visual port + SAR read-only telemetry/budget proposals via
  SimLoadGovernor; schemas/fixtures/validators and negative cases; no foreign repo edits.
- Cross-check: exact SPF pin artifacts/hashes at gate start; SPF C1/C2 formulas copied from
  committed docs/blobs without modifying SPF.
