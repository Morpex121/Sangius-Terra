# SPH-HYDRODYNAMIC-CORRECTION-RD-2 — frozen SPEC (before fixes/experiments)

Status: **FROZEN_SPEC_V1 (written after baseline reproduction, before candidate fixes/experiments)**.
Base: RD-1 final `1d30178d4d621edb0cf54ff137e4eed317d905ba` (package SPH-ADAPTIVE-WORLD-WATER-RD-1).
Worktree: `C:/Users/Hasee/Desktop/projekt/Game-SPH-HYDRODYNAMIC-CORRECTION-RD-2`
Branch: `terralab/sph-hydrodynamic-correction-rd-2`.

Baseline reproduction in `evidence/rd1-repro/` (old evidence untouched):
- RD-1 tests 18/18, mutations 9/9; Gate B: B2 FAIL vmax 11.4513288987 cm/s,
  bottom-pressure error 0.8755131752; B4 FAIL front 0.0290869254 vs oracle 0.1188545329 m
  (75.527% error); B3 finest L1 0.237149%. Values match RD-1 exactly.

This file freezes units, geometries, BC, EOS, candidate options, tolerances and
holdout before any corrected model is run. Any later change is appended to
`SPEC-CHANGES.md` with old values preserved.

## 0. Scope and status vocabulary

- CPU-only offline Python prototype + independent oracles; no UE/UBT/editor/RHI/GPU/
  Monolith/lease; no production/Config/Content/Codex edits; no merge/push; production
  SPH stepping stays OFF.
- `PASS_SCOPED`, `PARTIAL`, `FAIL`, `BLOCKED`, `NOT_RUN`, `REVIEW_PENDING`.
- Old RD-1 evidence/failures are never overwritten; this package writes only under
  `Game/docs/SPH-HYDRODYNAMIC-CORRECTION-RD-2/`.
- Offline prototype is separate from native UE FCore; `PROPOSED_ADAPTER` labels where
  an extension (periodic planes, ghost box, candidate EOS/kernel) goes beyond current
  production FCore.
- No artificial speed cap, no hidden damping, no front fitting. Physically motivated
  stabilizers (no-tension EOS domain, ghost boundary, Monaghan artificial viscosity)
  are explicit options and are documented with energy/dissipation accounting.

## 1. Frozen physical/numerical frame (candidate and baseline ablations)

Internals follow FCore units: cm, cm/s, cm/s², kg, kg/m³, Pa, J, K; report SI.
`rho0=1000 kg/m³` (catalog Water line `Game/docs/data/materials.csv:3400`),
`gamma=7`, `g=980 cm/s²` (9.81 m/s²), `B_case=2000 Pa` baseline.
Candidate defaults (not yet run):
1. **Kernel**: cubic B-spline `W(q)=1/(π h³)*{1-1.5q²+0.75q³ (q≤1);
   0.25(2-q)³ (1<q≤2)}`, `q=r/h`, support `2h`, `h=r_particle=dx` (support 2dx).
   Gradient uses dW/dr·diff/r; integral normalized to 1. Ablation: RD-1 Poly6
   `H=2dx` (support 2dx, discrete 3-D lattice bias +0.9775%).
2. **Density**: `rho_i=m_i W(0,h_i)+Σ_{j≠i} m_j W(r_ij,h_ij)` with uniform h=dx;
   ghost particles included as kernel mass contributors. Mixed smoothing lengths are
   **refused** (`MIXED_RESOLUTION_UNSUPPORTED`, SPF C2 policy); diagnostic tests
   measure baseline mixed-h/pressure symmetry separately.
3. **EOS**: Tait `P=B((rho/rho0)^gamma-1)`, `B=45000 Pa` candidate derived from the
   frozen weak-compressibility rule `c_s=sqrt(gamma*B/rho0) >= 10*sqrt(g*Hmax)` with
   maximum test depth `Hmax=0.32 m` (`c_s>=17.72 m/s`, `B>=44,857 Pa` -> 45,000 Pa;
   not tuned to dam-break front). `B` sweep diagnostic: {2000, 20000, 45000, 200000}.
   Candidate no-tension EOS: `P=max(0, P_tait)` (free surface/Tait domain rho>=rho0;
   water does not sustain kPa tension in this model). Ablation: unclamped P baseline.
   No background pressure unless tested as explicit ablation.
4. **Pressure force**: candidate standard symmetric variational pair
   `a_i -= Σ_j m_j (P_i/rho_i² + P_j/rho_j²) ∇_i W_ij`, `a_j` opposite
   (momentum exact). Ablation: RD-1 R0 `(P_i+P_j)/(rho_i rho_j)`.
5. **Viscosity**: candidate Monaghan artificial viscosity
   `Π_ij=-alpha*c_bar*h*(v_ij·r_ij)/(rho_bar*(r_ij²+eps*h²))`, `c_bar=0.5(c_i+c_j)`,
   `rho_bar=0.5(rho_i+rho_j)`, `eps=0.01`, `alpha=0.05`, `beta=0` (documented
   numerical stabilizer; dissipation written to energy ledger). Ablations:
   alpha∈{0,0.01,0.05,0.1}, baseline RD-1 lumped viscosity `mu=0.018`.
6. **Integrator**: symplectic Euler (`v+=a dt; x+=v dt`) candidate default; velocity
   Verlet ablation. No speed cap.
7. **CFL**: candidate local per-substep bound
   `dt_sub <= min_i min(0.4*h_i/c_i, 0.4*h_i/v_i, 0.125*h_i²/nu_eff,
   sqrt(0.25*h_i/a_i))`, `c_i=c0*(rho_i/rho0)^3`, `c0=sqrt(gamma*B/rho0)`,
   recomputed at every substep from current state; audit stores max ratio of actual
   dt to each bound (must be <=1). Ablation: RD-1 Hmax once per outer step.
8. **Boundary**: candidate ghost particles for static axis-aligned box planes
   (x/z, plus y if box not periodic): for every fluid particle within kernel support
   of a wall, mirror image across each wall and corners (up to 2 wall reflections);
   ghost mass=parent mass, ghost velocity normal mirror, ghost pressure
   `max(0, P_parent + rho_parent * g_vec·(r_ghost-r_parent))` with
   `g_vec=(0,0,-g)` (hydrostatic extrapolation), ghost density=parent density;
   ghost-fluid forces recorded as wall impulse; static wall work = 0. Ablation:
   RD-1 box clamp + restitution; ghost-same-pressure ablation.
   For moving/contact bodies, RD-1 pairwise impulse contact model is reused
   (equal/opposite impulse, torque, contact work only); thin-wall swept collision
   required; synthetic partition removal is `NOT_SMS_FRACTURE`.
9. **Neighbor search**: candidate neighbor list/cell search must equal brute-force
   pair set on all test fixtures (mismatch 0). `y_periodic` / `x_periodic` are
   `PROPOSED_ADAPTER` planes for channel/column validation only, default OFF.

## 2. Frozen diagnostic matrix (Gate C) and criteria

`DIAGNOSTIC-MATRIX.csv` records one-factor ablations vs baseline:
- Kernel normalization/integral (<=1e-4), 3-D lattice discrete bias (cubic |bias|<=1e-4),
  zeroth moment `Σ V_j W` (interior mean error <=5e-3), first moment linear-field
  gradient (rel error <=1e-2).
- Pressure pair antisymmetry/net momentum (<=1e-12) with different masses, equal h;
  mixed-h pressure/density jump measured; candidate policy refuses mixed h
  (`MIXED_RESOLUTION_UNSUPPORTED`).
- Boundary/ghost: hydrostatic interior pressure error (see B), wall impulse ledger
  closure <=1e-9, boundary-layer error reported separately.
- Free surface: negative-pressure particle count (candidate 0), density deficit and
  surface smoothing reported.
- EOS/B/background sweep table (density variation, pressure bias, stability).
- Viscosity/artificial viscosity alpha sweep: KE/dissipation monotone, energy
  ledger closure reported; tensile instability/pressure noise metrics.
- Integrator/CFL: local CFL max ratio <=1, dt convergence (3 dt), acoustic/viscous/
  force bounds per substep reported.
- Initial relaxation: uniform-density start vs relaxed snapshot transient time;
  no fitting of relaxation to front.
- Neighbor completeness: pair set mismatch = 0 vs brute force; neighbors avg/p95/max.

## 3. Frozen experiments (Gate D) and criteria

### H — hydrostatic column (calibration/resolution)
Geometry: vertical column, cubic lattice dx=2 cm, lateral periodic x/y (period dx,
`PROPOSED_ADAPTER`), box floor z=0 with ghost boundary, free surface top open;
N layers = 8, 12, 16 (depths 0.16, 0.24, 0.32 m), mass `rho0 dx³` per particle,
initial uniform lattice at rest, gravity 980 cm/s². Run t_end=1.5 s with candidate
defaults; primary N=12, holdout depths N=8/16 not used for tuning.
Criteria:
- mass drift <=1e-12 relative; no particle below floor/NaN; max speed at t_end
  <=1.0 cm/s (rest); wall impulse ledger known.
- interior (depth >= 2*dx from free surface and floor) mean pressure relative error
  vs `rho0*g*depth` <=5%; boundary-layer pressure error reported separately;
  linear fit p/(rho0*g*depth) slope error <=3%; density variation vs hydrostatic
  Tait profile reported (B=45000 expected <1% at 0.32 m).
- Run also old RD-1 3x3x3 resting-bath fixture unchanged for direct comparison
  (baseline 11.45 cm/s reproduced; candidate value/status reported; not retuned).

### D — dam break dry bed (Ritter applicability)
Geometry: 2-D x-z slab, y-periodic period dx (`PROPOSED_ADAPTER`), tank
[0,1.2]×[0,0.4] m, left wall x=0 (ghost), floor z=0 (ghost), free surface open,
initial block x∈[0,0.20] m (dam at 0.20 m), H0=0.10 m, dx∈{4,2,1} cm
(N = 15/50/200 particles), rest initial uniform density, gravity 9.81 m/s².
Fixed-substep dt∈{1/240, 1/480, 1/960} s, t_end=0.15 s (before rarefaction reaches
left wall and far right wall; domain 1.2 m). Evaluate depth-averaged profile in
2 cm x-bins (bin h = mass/(rho0*bin*dy_period)); Ritter analytic only in
`x_rel∈[-c0*t*0.98, 2*c0*t*0.98]`, `c0=sqrt(g*H0)`.
Criteria at finest (dx=1 cm, dt=1/960):
- mass drift <=1e-12; no leak/NaN; energy ledger reported (KE+PE+Uc, dissipation).
- L1 relative depth error vs Ritter <=10%; front error <=10%, where front is
  the x where binned h crosses `0.001*h0` compared to `ritter_front_at_depth`.
- convergence: L1 decreases monotonically from dx=4→2→1 cm at finest dt and
  from dt=1/240→1/480→1/960 at dx=1 cm (allow saturation only if difference <=0.5%
  with documented explanation); max error reported.
- holdout geometry (not used to tune): tank 1.5 m, block width 0.16 m, H0=0.15 m,
  dx=2 cm, dt=1/480, t=0.14 s (before reflection), same criteria <=15% L1/front.

### W — wave and reflection
Closed 2-D slab tank x∈[0,0.8]m, H0=0.10m, block x∈[0,0.10]m, dx=2cm, dt=1/480,
t_end=0.60s (wave reflects from right wall); compare depth-averaged profile to
independent RD-1 SWE MUSCL HLL reference on the same domain/time (no tuning);
criteria: mass closure <=1e-9, reflection observed (wall depth increases >10% of
H0 above initial right depth), depth L1 vs SWE <=20% at t_end; otherwise FAIL/PARTIAL.

### O — obstacle / thin wall / partition
- Thin wall: corrected-SPH contact impulse model, wall thickness 2mm, speeds
  0.5..10 m/s, dt=1/60; swept collision 0 tunnels, naive clamp >=1 tunnel;
  particle count/mass conserved; no game speed cap.
- Obstacle: fixed box obstacle (width 0.04m, height 0.05m at x=0.40m) in dam-break
  slab (dx=2cm, H0=0.10m, t=0.25s); criteria: mass drift <=1e-12, no particle
  center strictly inside obstacle beyond 1mm tolerance, particles pass downstream
  (x>0.50m) and obstacle reduces downstream mass vs no-obstacle run (>=1%);
  synthetic partition removal `NOT_SMS_FRACTURE` (RD-1 SWE evidence reusable).
- Different masses/h: momentum closure <=1e-12 (different masses, equal h);
  mixed-h candidate refusal verified.

### C — dynamic two-way contact and buoyancy
- Fixed wall/moving plate with corrected-SPH contact: particle+wall impulse
  closure <=1e-9; moving plate work = ΔKE + contact dissipation residual <=1e-6;
  torque/angular momentum closure <=1e-8 (same non-interacting fixtures as RD-1).
- Static Archimedes: pressure integral over submerged rectangle = rho*g*V_sub
  relative error <=1e-12 (volume/pressure proxy).
- Floating/immersed full SPH: rigid box in hydrostatic corrected-SPH tank;
  equilibrium vertical acceleration small, steady contact impulse/time vs
  `rho*g*V_sub` relative error <=15% (report draft/oscillation; if not converged
  report FAIL/PARTIAL; no scripted fluid push).

### L — long run / leak
Dam break slab dx=4cm or 2cm to t=1.0s closed tank; mass drift <=1e-12, particle
count constant, positions within box, finite values; energy bounded/reported.

## 4. FP64/FP32 and adaptive transfer (Gate E)

- Same candidate task in FP64 and FP32 (`dtype` option): hydrostatic N=12 final
  pressure profile and dam-break dx=4cm at t=0.15s. Criteria: relative interior
  pressure difference <=0.5%; front difference <=2% of front advance; depth L1
  difference <=2%; model/discretization/arithmetic/transition errors reported
  separately. Quantized/mixed storage only after model validation.
- Moving-wave adaptation: take corrected-SPH dam-break state at t=0.10s (moving
  wave with nonzero x/z momentum), convert a spatial zone (bins dx=2cm) to RD-1
  SWE 1-D representation and back to SPH particles:
  - mass, x-momentum, enthalpy exact <=1e-9 (rel/abs); volume reference exact;
  - x-COM error <= bin/2; reconstructed surface error reported;
  - lost y/z momentum recorded equals actual loss <=1e-9, and after reverse
    conversion SPH vertical/y momentum is 0 (not recovered; recorded loss is not
    a physical recovery); lost vertical KE recorded;
  - reconstruction cost wall p50/p95 measured; no hidden copy (SWE state holds
    only h/q; particle array released);
  - REST unload of moving zone refused; quiescent zone aggregate reload mass/H/
    volume/COM exact <=1e-9, no water created/lost.
- `PROPERTY_SOURCE_SPLIT`: catalog Water line 3400 is used; no new thermal
  constants asserted. WGS water shape and WMS water native remain BLOCKED/NOT_RUN;
  SMS ice load not ratified.

## 5. Benchmarks and mutations (Gate F)

- CPU candidate vs baseline, identical workload: SPH N=64/216/512 (same dx,
  dt, EOS, gravity=0, B/g candidate vs baseline? "identical workload" = same
  particle op counts/domain; record physical params), 3 repeats; wall p50/p95,
  RAM peak (tracemalloc), serialized bytes, neighbors avg/p95/max, mass drift,
  error metric; also SWE/volume reference rows from RD-1 read-only and adaptive
  transfer cost. No GPU/UE/FPS prediction.
- Real mutations (candidate code flags, default OFF), 3 repeats each: wrong
  pressure sign; skipped pair; wrong h/dx; boundary condition error/leak; mass
  loss; broken CFL (substep count/limit violation); hidden clamp; lost momentum
  on transition; plus no-op baseline green. Every mutation must be detected by a
  named test (baseline green, mutated red).

## 6. Calibration/holdout freeze

Candidate constants: cubic kernel h=dx; B=45000 Pa from frozen weak-compressibility
rule; alpha=0.05 standard Monaghan; no fitted coefficient for front. Calibration
fixtures: hydrostatic N=12, dam break dx=2cm, dt=1/480, contact/adaptation fixtures.
Holdout: hydrostatic N=8/16, dam break dx=4/1cm and dt sweep, holdout aspect-ratio
geometry, FP32, wave reflection. Thresholds above are frozen; any change goes to
`SPEC-CHANGES.md` with old values preserved. Statuses are honest; FAIL/PARTIAL/
BLOCKED are acceptable outcomes, not hidden by weakening tests.
