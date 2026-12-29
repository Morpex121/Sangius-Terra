# SPEC — ELECTROMAGNETIC-MATTER-INTERACTION-RD-1 (FROZEN before experiments)

Status: FROZEN 2026-12-24. All thresholds below were fixed BEFORE any experiment run.
Any later correction requires CHANGELOG.md entry and keeping old raw results untouched.

## 0. Units and conventions

- Internal SI: C, A, V, ohm, S/m, F/m, H/m, T, Wb, J, W, N, m, s, K.
- UE boundary: cm; `m = cm / 100`. Energy/area scale `1 m^2 = 1e4 cm^2`.
- Vacuum constants: eps0 = 8.8541878128e-12 F/m (SI); mu0 = 1.25663706212e-6 H/m; c = 299792458 m/s.
  Note: production `PhysicalUnits.h` uses eps0 = 8.854e-12 ("game-scale value"). E01/E02 use SI eps0
  and report the relative difference vs production constant in CURRENT_SYSTEM_AUDIT.
- Synthetic fixtures only. No invented material constants: any value used is explicitly marked SYNTHETIC
  and is not written into the catalog or a canon.

## 1. Status vocabulary

Experiment result status: PASS | FAIL | NOT_RUN | OPEN | DEFERRED.
Every check has an explicit numeric criterion. `PASS` means all criteria of that experiment met.
An experiment that does not converge is recorded FAIL and localized; it is never rewritten to PASS.

## 2. Experiments — frozen definitions

Seed: every randomized/perturbed test uses `numpy.random.default_rng(20261224)` and records the seed.
Oracle: independent analytic solution or independent scipy solver (DOP853 / spsolve), never the tested code.

### E01 Coulomb/Poisson
- E01a: Coulomb field of point charge q=1e-9 C at r=1 m: analytic |E|=kq/r^2. Oracle: analytic. Tolerance rel <= 1e-12 (closed form).
- E01b: symmetry: two equal charges +q at (+/-d/2,0,0), field at origin = 0; tolerance |E| <= 1e-9 * kq/d^2.
- E01c: Gauss flux of q over sphere R=1 m by Gauss-Legendre quadrature (Ntheta=24, Nphi=48) vs q/eps0:
  rel <= 1e-8.
- E01d: 2D manufactured Poisson `-div(eps grad phi)=rho`, phi=sin(pi x)sin(pi y), rho=eps*2*pi^2*sin*sin on
  [0,1]^2, zero Dirichlet, 5-point FD, N=16,32,64. Criteria: relative L2 error at N=64 <= 2e-2;
  observed order between N=32 and 64 in [1.7, 2.3]. Singular point self-force not evaluated.
- E01e: FD gradient of Coulomb potential away from charge vs analytic E: rel <= 1e-3 at distance 0.5 m, h=1e-3 m.

### E02 DC conduction
- E02a: 1D layered bar L=1 m, A=1e-2 m^2, 3 layers (L,sigma)=(0.25,5.8e7),(0.5,1e6),(0.25,1e-2), V=1 V.
  Oracle: series R=sum L/(sigma A), I=V/R. Criteria: rel error I <= 1e-10; max node potential rel <= 1e-10;
  scaled Kirchhoff residual max_i |sum G(Vi-Vj)-I_i| / max(|I_i|, I_scale) <= 1e-8.
- E02b: 2D manufactured variable sigma: sigma=sigma0*(1+0.5x), sigma0=1 S/m, u=sin(pi x)sin(pi y),
  conservative FD with harmonic face average, N=16,32,64. Criteria: rel L2 at N=64 <= 2e-2; order(32->64) in [1.6,2.3].
- E02c: normal current continuity across an interior vertical line x=0.5: left/right face current density
  relative mismatch <= 1e-3 on the manufactured solution (smooth row).
- E02d: insulator region sigma=0 (last layer) => total current <= 1e-15 A, all potentials finite.
- E02e: disconnected graph with one fixed reference node: no NaN/Inf, current in disconnected branch = 0.
- E02f: series contact resistance Rc=0.5 ohm inserted at layer interface: I matches V/(R+Rc) rel <= 1e-10.
- E02g (audit evidence, not a model criterion): production-like Gauss-Seidel 8 sweeps on a 64-node chain
  with one grounded end: residual is recorded; criterion PASS of model = direct solve residual <=1e-8.

### E03 MNA circuits
- Elements: R, C, L, independent voltage source, current source. Solver: MNA + backward Euler (and
  trapezoidal variant). Oracle: closed form.
- E03a RC step R=1e3 ohm, C=1e-6 F, Vs=1 V, t=5 ms, dt=Ts/200: max |Vc - analytic| <= 1e-3 * Vs.
- E03b RL step R=10 ohm, L=0.1 H, Vs=1 V, t=0.05 s, dt=5e-5: max |I - analytic| <= 5e-3 * (Vs/R).
- E03c RLC series R=10, L=0.1, C=1e-6, Vs=1 V, underdamped, t=5 ms, dt=1e-6:
  max |Vc - analytic| <= 1e-2 * Vs.
- E03d passivity/energy RC: source work integral Vs*i dt vs resistor heat + stored 0.5 C Vc^2:
  rel residual <= 1e-2 at dt=Ts/200 (backward Euler numerical dissipation counted in resistor heat).
- E03e dt convergence: BE error ratio error(dt)/error(dt/2) in [1.7, 2.3] for RC.
- E03f boundary cases: floating node (no DC path, gmin=1e-12) finite; ideal source conflict (two parallel
  ideal voltage sources with different values) -> status CONFLICT and no state mutation; open branch
  -> current 0; ideal 0 V source (short) -> finite current.
- E03g sparse solver vs graph reduction: resistive series-parallel ladder (8 sections), exact
  series/parallel reduction vs sparse MNA: rel <= 1e-10.

### E04 Joule heating
- E04a constant properties: rod L=0.1 m, A=1e-4 m^2, sigma=1e6 S/m, m=0.1 kg, c=400 J/(kg K), I=2 A, t=0.5 s.
  Oracle: R=L/(sigma A), E=I^2 R t, dT=E/(m c). Criteria: rel energy <= 1e-12; |dT - analytic| <= 1e-10 K;
  ledger units check: power W * dt s == J.
- E04b temperature-dependent sigma: sigma(T)=sigma0/(1+alpha(T-T0)), alpha=0.004 /K, sigma0=1e6,
  voltage-driven V=1 V, T0=293.15 K, c=400, m=0.05 kg, t=2 s. Reference: scipy DOP853 reltol=1e-12, atol=1e-14.
  Fixed-step explicit RK2 vs reference at dt=1e-2 s: final T rel error <= 1e-3; dt halving convergence
  error factor in [3.5, 4.5].
- E04c phase transition: enthalpy model with T_melt=600 K, L_f=2e5 J/kg; deposit energy that crosses
  the plateau: temperature pinned at T_melt while liquid fraction moves to analytic value
  abs error <= 1e-9; total enthalpy = deposited energy rel <= 1e-12.
- E04d rollback: transaction with an injected invalid deposit (negative energy or stale generation)
  leaves state bit-identical.
- E04e generation dedup: same event (source_id, generation, step) applied twice -> energy counted once,
  second apply status DUPLICATE, state unchanged.

### E05 magnetostatics
- E05a loop on-axis: R=0.1 m, I=10 A, mu0. Biot-Savart 256 segments vs Bz=mu0 I R^2/(2 (z^2+R^2)^(3/2))
  at z=R: rel <= 1e-4; far z=10R rel <= 1e-3.
- E05b finite solenoid on-axis: R=0.05 m, L=0.2 m, n=1000 /m, I=2 A, Nloops=400 discretized loops vs
  analytic finite-solenoid formula at z=0 and z=0.1 m: rel <= 1e-3.
- E05c div B = 0: dipole field B(r) analytic at off-axis points, central FD divergence with h=1e-4 m:
  |div B| * r / |B| <= 1e-4. Vector potential A=mu0/(4pi) m x rhat / r^2, FD curl A vs analytic B:
  rel <= 1e-3.
- E05d linear permeability: solenoid on-axis field scales exactly linearly with mu_r (synthetic
  mu_r=1,100,1000; linear model only, no B-H saturation claim): rel deviation <= 1e-12.
- E05e nonlinear B-H: NOT_RUN (no validated B-H data in catalog; no invented curve).

### E06 Lorentz force
- E06a Boris in constant B: q=1, m=1, B=1 T, v_perp=1 m/s, dt=1e-2 s, 1000 steps (no E).
  Oracle: r_L=m v/(qB)=1 m, T=2pi m/(qB); criteria: relative energy drift <= 1e-10 over all steps;
  gyroradius rel <= 1e-2; period/phase rel <= 2e-2; return to start position rel <= 2e-2.
- E06b basic integrator comparison: explicit Euler with same dt: energy drift >= 1e-2 (documents need for Boris).
- E06c dt convergence: Boris position error at t=T/4: dt=2e-2,1e-2,5e-3 -> error reduces, order >= 1.5.
- E06d E+B drift: E=0.1 x, B=1 z, v_d = E x B/B^2 = 0.1 y; Boris drift speed rel <= 2e-2; E-field work
  equals kinetic energy change rel <= 1e-2 (magnetic part does zero work).
- E06e field momentum: two particles with opposite charge same mass in uniform B, equal/opposite forces:
  total momentum drift <= 1e-10 (source reservoir documented: fixed external B field holds field momentum).

### E07 Induction
- E07a Faraday ramp: dPhi/dt=-0.5 V, R=2 ohm, L=1 H, I(0)=0, t=3 s, dt=1e-3; analytic
  I=(0.5/R)(1-exp(-R t/L)). Criteria: max abs error <= 5e-3 A; Lenz sign: emf opposes flux decrease;
  energy: source work = R heat + 0.5 L I^2 rel <= 1e-2.
- E07b mutual inductance: coaxial loops a=0.1,b=0.15,d=0.2 m; Neumann integral (Gauss quadrature 96x96)
  M12 vs M21 rel <= 1e-10; far-field d=2 m vs M_far=mu0*pi*a^2*b^2/(2 d^3) rel <= 1e-2.
- E07c magnetic diffusion: 1D slab, D=1/(mu0*sigma), sigma=1e6 S/m, omega=2pi*50 rad/s,
  delta=sqrt(2D/omega). Crank-Nicolson with boundary B(0,t)=B0 sin(omega t), domain L=10*delta,
  t_end=1 period; manufactured/analytic B(x,t)=B0 exp(-x/delta) sin(omega t - x/delta).
  Criteria: max error at x<=3*delta <= 5e-3 * B0 for dx=delta/20, dt=T/400; error decreases when
  dx,dt halved; skin depth scaling delta(4*omega)/delta(omega)=0.5 rel <= 1e-12.

### E08 Electromechanics
- Transducer: L(x)=L0*(1+x/a), L0=0.01 H, a=0.05 m, R=1 ohm, m=0.01 kg.
  Coenergy W'=0.5 L(x) I^2; force F=+0.5 I^2 dL/dx (constant I); back-EMF e=-(L dI/dt + I dL/dx v).
  Simulate circuit + motion with V=1 V step, t=1 ms, dt=1e-6, damping b=0 (or small), compare force
  with independent central FD of coenergy: rel <= 1e-6.
  Criteria: energy ledger V I dt = R I^2 dt + d(0.5 L I^2) + d(0.5 m v^2) rel residual <= 2e-2;
  sign: x increases for positive I; closed-cycle no free work: over x return to start, electrical
  work - mechanical output work >= 0 (losses), rel check <= 1e-9. DTO for SMS/Chaos is documented only.

### E09 Electrochemistry
- E09a diffusion: 1D c_t=D c_xx, D=1e-9 m^2/s, [0,1] mm domain (L=1e-3), Neumann, c=1+0.5 cos(pi x/L),
  analytic c=1+0.5 cos(pi x/L) exp(-D (pi/L)^2 t), t=1 s, conservative FV, N=32,64,128,256.
  Criteria: rel L2 at N=256 <= 1e-3; order(128->256) in [1.8,2.2]; mass drift <= 1e-12;
  min(c)>=0; positivity.
- E09b electroneutral Nernst-Planck: steady state constant flux J=-D(c_x + z c phi_x), z=1,
  phi_x=10 V/m equivalent dimensionless psi_x=10 (SYNTHETIC), c(0)=1 -> analytic c(x)=
  (c0 + J/(D k)) e^{-k x} - J/(D k), choose J from c(L)=cL. Simulation flux conserved: inlet/outlet
  rel mismatch <= 1e-6; equilibrium Boltzmann c(x)/c(0)=exp(-z(phi-phi0)) rel <= 1e-6.
- E09c stoichiometry: A+ + B- -> AB, integrate reaction with stoich 1:1: atom conservation rel <= 1e-12,
  non-negative concentrations; no claim of real reaction accuracy.

### E10 Breakdown/plasma (GAMEPLAY_ABSTRACT)
- Model is explicitly gameplay-abstract threshold channel, not validated ionization physics.
- E10a: field E>E_bd=5e5 V/m initiates channel (sigma_ch=100 S/m from sigma_ins=1e-6); below threshold
  with hysteresis E_ext<2e5 extinguishes back. Criteria: threshold crossing transition True/False;
  hysteresis loop finite; deterministic seed (same seed -> identical channel timeline hash);
  total system energy (source reservoir + field + heat) <= initial energy + numerical tol 1e-9;
  finite values. PIC/FDTD not required for first alpha (documented).

### E11 MHD (low magnetic Reynolds)
- Plane Hartmann flow: rho=1000, nu=1e-6, sigma=10, B0=0.01 T, h=0.01 m, dp/dx=-1 Pa/m,
  Ha=B0 h sqrt(sigma/(rho nu)) = 0.1. Analytic u(y)=G h^2/(rho nu Ha^2)*(1-cosh(Ha y/h)/cosh(Ha)),
  G=-dp/dx. Discretize 1D NS with low-Rm Lorentz and zero net current constraint; N=200.
  Criteria: profile rel L2 <= 1e-4; energy balance pressure work = viscous + Joule dissipation
  rel <= 1e-4; induced current net: |integral J dy| / rms(J) * h <= 1e-8; zero B0 limit matches
  Poiseuille rel <= 1e-6. DFSPH/REST adapter documented only.

### E12 Wave mode (DEFERRED for production; 1D Yee FDTD reference)
- E12a 1D Yee FDTD periodic domain, E0 pulse, c=1 normalized (or SI with c), CFL S=c dt/dx=0.9:
  discrete energy drift over 2000 steps rel <= 1e-10; propagation speed rel <= 1e-3.
- E12b PEC reflection: reflected E sign flips; reflection coefficient magnitude rel <= 1e-6.
- E12c Mur first-order absorbing boundary: residual reflection energy <= 1e-2 of incident.
- E12d CFL>1 (mutant) shows growth (documented failure mode). Production alpha: DEFERRED with contract.

### E13 Adaptive representation
- 1D electro-thermal slab: circuit lumped resistor at x=0 injects current into a 1D distributed conductor
  [0,L], L=0.1 m, sigma=1e5 S/m, k_th=1 W/(m K), C_v=1e6 J/(m^3 K) (SYNTHETIC), localized Joule source near
  x=0.05 m; reference fine N=512 uniform Crank-Nicolson. Adaptive: base N=32 with local refinement (m=4)
  around gradient region, conservative interface flux, hysteresis refine/coarsen thresholds.
  Criteria: adaptive max error vs reference <= 2e-3 * peak; same-error comparison: adaptive cell count
  <= 0.5 * uniform cell count achieving <= same error; energy conservation across refinement/coarsening
  rel drift <= 1e-9; conservative interface current rel mismatch <= 1e-8; no cell owned by two levels;
  moving source patch follows; handoff under budget pressure defers without state loss.
- Circuit <-> field patch current/energy conservative coupling checked by ledger residual <= 1e-8.

### E14 Coupled scenario
- Rune source (ledgered) -> 1D inhomogeneous sample (8 segments, one low-melting segment) -> current ->
  Joule heat with sigma(T) -> phase plateau -> expansion strain/stress with modulus softening ->
  mechanical work proxy. Rune source energy budget E_src(t) with external work ledger.
  Criteria: closed ledger E_source = Joule cumulative + stored sensible + latent + mechanical work +
  boundary loss rel residual <= 1e-6; determinism: two runs same hash; snapshot/replay equal;
  save/load candidate roundtrip equal; stale epoch event rejected with status STALE and state unchanged;
  duplicate event rejected status DUPLICATE and state unchanged; event order strictly non-decreasing t;
  no double heat (Joule sum matches E_source - others exactly once).

### E15 Negative / mutation
- >= 12 real mutants altering executed code paths (list M01..M17 in scripts/em_core.py and raw JSON);
  each mutant must be KILLED by its target experiment test (test status FAIL under mutant while base PASS).
- Negative controls (>= 10): NaN, Inf, dt<=0, sigma<0, eps<=0, invalid B-H, singular graph, overflow,
  invalid boundary, duplicate source, wrong units, stale epoch, nonconvergent solver. Requirement:
  every negative control returns explicit error status and leaves state hash unchanged (no NaN mutation).
- Negative controls PASS when rejected safely; if one is not rejected, record FAIL.

## 3. Gate F benchmark protocol (frozen)

- Warmup 2 iterations, measured repeats 15 (or >=7 if slow), same machine, Python 3.14 CPU only.
- Report p50, p95 (ms), problem size, operation count estimate, peak memory (tracemalloc), scaling, error.
- >= 3 approaches at same physical time/accuracy/load: (A) sparse direct (scipy spsolve) MNA/Laplacian,
  (B) Gauss-Seidel fixed sweeps (production approach), (C) preconditioned CG / graph reduction.
- Python timing is NOT C++/GPU timing; clearly labelled.

## 4. Frozen acceptance summary

PASS per experiment requires ALL listed criteria. FAIL/NOT_RUN/OPEN/DEFERRED kept explicit in raw and
ACCEPTANCE_MATRIX.json. No threshold may be weakened after first run.
