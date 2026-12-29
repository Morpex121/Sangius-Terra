# SPEC.md — STRUCTURAL-REFERENCE-RD-1 (FROZEN PRE-EXPERIMENT SPEC)

Status: FROZEN_SPEC_V1, 2026-12-24, frozen before implementation/results.
Baseline: `master` `edf378e7f6949f5e3a51b5ea863ffaf34461367d`; worktree
`C:/Users/Hasee/Desktop/projekt/Game-Structural-Reference-RD-1`; branch
`terralab/structural-reference-rd-1`. Scope: read-only reference study + CPU-only offline
prototype in this directory only. Production Source/Config/Content/Build.cs/uproject,
existing contracts, canon and other worktrees are read-only. UE/UBT/Editor/Monolith/GPU/RHI
are NOT_RUN (no lease requested/used). No merge/push.

Environment target: Windows 10, Python 3.14.7, NumPy 2.5.2, SciPy 1.18.1, CPU only,
fixed seed 20261224 unless a test states another seed. SI units (m, kg, s, N, Pa, J, K).
2D models use unit out-of-plane thickness t = 1 m.

## 0. Rules

- PASS/FAIL is computed from measurements against criteria frozen in this file/SPEC.json.
  Measurement without a threshold is `MEASURED`/`INFO`, never PASS.
- Expected research FAIL is preserved and not renamed. Harness error is distinct from physics
  FAIL. Do not weaken criteria or normalize the primary Gc criterion post-hoc by the actual
  crack path/area; actual geometry is reported separately and never substituted for A_nominal.
- No code/assets are copied from the reference projects (Rigs of Rods GPL-3.0, Cortex Command
  AGPL-3.0, BeamNG/Teardown proprietary). References are documentation/source reading only;
  prototypes here are independent implementations of published principles.
- Independent audit `C:/Users/Hasee/AppData/Local/Temp/opencode/sms-audit/INDEPENDENT-REPORT-SMS-RD1-RD2.md`
  (2026-12-20) and SMS RD-1/RD-2/RD-3/remediation packages are read-only prior art. Known
  mistakes not repeated: EOL-dependent manifest hashes, A_nominal taken from actual lattice
  height, post-fracture overdrive in G_f, D-law without energy-consistent eps_c, tautological
  oracle (same formula both sides), literal hard-coded PASS, mutation on result dicts only,
  absolute residual normalized by zero W_ext.
- Any SPEC change after freeze is a separate commit with reason and old/new results; criteria
  are not retroactively altered.

## 1. Models compared

1. **Node-beam (NB)**: explicit dynamic 2D triangular lattice of point masses and axial beams
   (tension/compression, optional linear damping, brittle or bilinear plastic yielding, bond
   break). Bending stiffness emerges from triangulation (no rotational DOF). RoR/BeamNG
   principle reference in SOURCE_MAP.md. Used for affine patch, cantilever, impact energy
   ledger, fragment split and lifecycle.
2. **Lattice (LAT)**: quasi-static triangular axial-bond lattice with global stiffness solve,
   bond failure at axial strain threshold, brittle break with stored-bond-energy -> E_frac;
   used for affine patch, cantilever, quasi-static fracture Gc(dx) with fixed A_nominal.
3. **FEM crack-band (FEM)**: 2D Q4 plane-stress elements with full 2x2 Gauss integration,
   local scalar damage driven by maximum principal tensile strain history, stress
   sigma = (1-D) C eps, D = clip((kappa-eps0)/(epsc-eps0),0,1), eps0 = sigma0/E,
   exact energy-consistent epsc solved from integral diss density = Gc/h (verified on one
   element). Used for affine patch, cantilever, quasi-static fracture Gc(h).
4. **Peridynamics (PD)**: 2D bond-based central-force PD on a triangular lattice with
   horizon delta = 3 dx, calibrated axial bond stiffness to continuum E at nu = 1/3,
   Dirichlet affine patch with complete-neighborhood boundary ring; interior virial stress
   vs analytic plane-stress reference. Surfaces/boundary layer reported; state-based PD
   affine failure (14.7%) is prior-art from independent audit, not re-implemented here.
5. **Voxel connectivity (VOX)**: solid voxel grid with face (6-neighbor) adjacency;
   component detection under voxel removal. Not an elasticity model: affine/beam are
   NOT_APPLICABLE for VOX; it is compared on topology/split/connectivity cost.

## 2. Common oracles and ledgers

- Affine reference: analytic plane-stress isotropic elasticity with (E*, nu*) declared per
  model. For triangular axial lattices E* = 2*sqrt(3)*k/t, nu* = 1/3, derived independently
  in oracle code from the elastic energy sum (not from the solver). Stress computed from
  solver forces/virial and compared to C(E*,nu*):eps.
- Beam reference: independent Timoshenko cantilever formula
  w_tip = P L^3/(3 E I) + P L/(kappa G A), kappa=5/6, I=t H^3/12, A=H t, G=E/(2(1+nu)),
  plus Euler-Bernoulli value reported separately. Not taken from the solver.
- Gc reference: synthetic material Gc = 300e3 J/m^2, E = 30e9 Pa, sigma0 = 30e6 Pa
  (crack-band intrinsic length l_ch = E Gc/sigma0^2 = 10 m >> h; eps0=1e-3).
  Geometry: SENT 0.6 m x 0.3 m x t=1 m with vertical notch at x=0.3 from top y=0.3 to
  y_tip=0.15; loading along x; nominal ligament area A_nominal = (0.3 - 0.15)*1 = 0.15 m^2
  (same for every dx/h). Primary G_f = E_frac/A_nominal. Actual crack/damage geometry is
  reported separately (not used for PASS).
  - LAT: bond failure energy calibrated ONCE per dx from independent crossing-density oracle
    n_c (undirected bonds crossing the pre-declared nominal vertical plane x=0.3, averaged
    over shifts and 0/45/90 degree orientations reported separately; primary uses vertical
    plane crossing density at the nominal ligament), e_b = Gc*t/n_c, k fixed from E, so
    failure strain s_c = sqrt(2 e_b/(k L0^2)). No post-hoc rescale by observed crack.
  - FEM: exact energy-consistent epsc for implemented law; element characteristic length
    h = element side; crack-band width h.
- Dynamic impact ledger: E_total = K + U_el + E_plast + E_frac + E_damp + E_num where
  W_ext=0 for free-free impact; E_num is the residual after separately accumulated
  E_plast (yield work), E_frac (stored elastic energy removed at break), E_damp
  (sum c*v_rel^2*dt) and elastic strain energy U_el from the current bond state.
  Initial E0=K0+U0. Residual reported absolute and normalized on E0.
- Fragment/lifecycle reference: total mass, COM, linear momentum, angular momentum about
  origin are summed from particle states before/after split and compared; rigid fragment
  aggregation uses only sums of particle m, m*v, r x m*v. Collision restitution oracle:
  p_before=p_after, KE_loss=(1-e^2)/2 * m_eff * v_rel_n^2.

## 3. Experiments and frozen criteria

### E1 affine patch (all models except VOX N/A)
- Node-beam, lattice, FEM, PD: Dirichlet boundary ring prescribed to affine u = eps*x,
  free interior solved/checked; relative displacement error vs affine; stress/virial error
  vs analytic C:eps; rigid-motion invariance (translation/rotation) error.
- PASS: displacement rel error <= 1e-10, stress rel error <= 1e-8 (node-beam/lattice/FEM/PD
  respective; for PD measured with complete-neighborhood ring and reported separately for
  free-surface boundary), rigid-motion error <=1e-12. Report effective E,nu; note where a
  model cannot represent arbitrary Poisson ratio (NB/LAT/PD bond-based fixed nu=1/3).
- VOX: `NOT_APPLICABLE_CONTINUUM`.

### E2 beam under load (cantilever)
- L=0.5 m, H=0.05 m, t=1 m, P=1000 N at tip, E=30e9 Pa, nu=1/3 (synthetic), clamped x=0.
- Three resolutions (mesh spacing/beam spacing 0.0125, 0.00625, 0.003125 or feasible
  equivalent node/element counts; exact grids recorded in results). NB/LAT/FEM/PD tip
  deflection vs Timoshenko oracle; also Timoshenko vs Euler-Bernoulli difference reported.
- PASS: finest grid relative error vs Timoshenko <= 5% for NB/LAT/FEM, <= 15% for PD, AND
  error at finest < error at coarsest (convergence direction). If a model cannot reach grid
  in budget or fails monotonicity, record FAIL/BUDGET_BLOCKED with actual data, no retune.

### E3 fracture Gc(dx) with fixed A_nominal
- LAT dx in {0.04, 0.025, 0.02} m; FEM h in {0.05, 0.03, 0.02} m.
- Quasi-static displacement-controlled until left/right boundary node groups disconnect
  through the ligament (through-crack) or max displacement guard. Report G_f_nom =
  E_frac/A_nominal per dx/h, spread = (max-min)/mean, mean deviation from Gc; through-crack
  status; actual damage/crack geometry separately; energy ledger closure vs applied work;
  convergence/iterations.
- PASS: through-crack reached for every resolution AND each |G_f_nom/Gc - 1| <= 0.10 AND
  spread <= 0.10. Otherwise FAIL preserved. Failure is an admissible research result.

### E4 impact reaching fracture with energy balance
- Free-free 2D triangular NB bar/strip, E=30e9, rho=2500 kg/m^3, brittle bonds (s_break
  fixed from a predeclared impact velocity), left striker segment initialized with velocity
  v_impact (impact by velocity discontinuity/flyer), no external forces, velocity-Verlet.
- Baseline dt from CFL (0.3*dx/c) and refined dt/2, dt/4. Must actually fracture:
  bonds_broken > 0, fragments >= 2, E_frac > 0; report max strain, fragments, energy split.
- Ductile variant with yield threshold shows E_plast > 0; damped variant separates E_damp.
- PASS: fracture reached in baseline; no-damping brittle baseline closure residual
  |E_total-E0|/E0 <= 1e-3, E_num/E0 <= 1e-3 (residual after fracture bookkeeping), energy
  components non-negative, and dt refinement does not worsen closure beyond tolerance.
  If impact does not reach fracture at the declared velocity, status NOT_REACHED/FAIL with
  data (no silent velocity retune; any exploratory velocity documented separately).

### E5 fragment separation, collision rebuild, sleep/wake, static<->dynamic
- From E4 (and a dedicated split test): components of intact-bond graph via full traversal
  oracle; aggregate mass/COM/linear momentum/angular momentum; conservation rel error
  <=1e-12 for mass/p/L; fragment count equals oracle; rigid-body kinetic decomposition
  K = sum(0.5 m v_com^2) + K_internal reported.
- Collision proxy rebuild: per-fragment AABB/radius computed from member particles equals
  direct oracle; collision between two rigid fragments (disks) with restitution e=0.8:
  momentum rel error <=1e-12, KE loss matches analytic within 1e-10; no penetration >1e-9.
- Lifecycle state machine: static fragment -> dynamic on support/bond loss; sleep after
  velocity below SleepSpeed for SleepDwell steps; wake on impulse above WakeImpulse or on
  neighbor break; verify event log and that sleeping fragments incur zero stepping work
  (update count). PASS: all invariants and state transitions observed as specified.
- Also test mass/p/L conservation across NB dynamic fracture (no external force).

### E6 local connectivity vs full traversal
- Algorithms: full union-find/BFS from scratch vs local split maintenance (on bond removal,
  search from endpoints/neighbors and relabel the smaller side; identical component
  partition modulo labels). Applied to (a) random graph bond deletions and NB fracture
  graph, (b) voxel 3D face-adjacency removal, (c) worst cases: chain of N nodes with
  middle breaks, chain end breaks, grid crack cut.
- PASS: partition equality on all correctness seeds/events (no mismatch); performance
  reported as p50/p95 wall per event and total; claim is scoped: local is expected faster
  on sparse/typical events, worst-case remains O(N+M) per event (no universal speedup
  claimed). Correctness PASS is mandatory; perf is MEASURED with explicit ratios and a
  PASS_SCOPED only if typical large-grid/local median speedup >=2x AND worst-case cost is
  reported honestly.

### E7 cost scaling
- NB per-step time vs N nodes/bonds; LAT/FEM factor+solve time vs dof; PD affine residual
  vs N; connectivity local/full vs N (2D/3D voxels and chain). Record p50/p95, memory
  (tracemalloc), slopes/ratios. Status MEASURED/INFO (no universal threshold); report any
  superlinear behavior (e.g., PD pair loop O(N^2) without neighbor list).

## 4. Gate statuses

- Gate A sources/license/project map: PASS if every claim in SOURCE_MAP/LICENSE_MATRIX has
  class (SOURCE_VERIFIED/DOCUMENTED/OBSERVED/HYPOTHESIS/UNKNOWN), URL/access date/pin/path/
  symbol/line where code exists, and project interfaces read-only mapped.
- Gate B spec freeze: PASS if this SPEC is committed before src/results (separate commit).
- Gate C experiments: per-experiment computed PASS/FAIL/MEASURED/PASS_SCOPED; overall Gate C
  = PASS only if E1,E2,E4,E5,E6 correctness pass and E3 meets frozen Gc criterion; else
  FAIL/PARTIAL with preserved evidence. Expected research FAIL does not block handoff.
- Gate D integration mapping: PASS (proposal-only, no production changes; explicit
  ownership/lifecycle/rollback/blockers).
- Gate E handoff: PASS_LOCAL if deliverables exist, manifest hashes verify independently,
  mutation tests catch injected defects, commands reproduce; independent read-only review
  requested; otherwise REVIEW_PENDING. No self-acceptance.

## 5. Deliverables (Gate E)

REPORT.md (Russian final report), SOURCE_MAP.md, LICENSE_MATRIX.md, SPEC.json, this SPEC.md,
scripts/run_all.py (+ .cmd), tests/ (oracles + mutations), results/ (raw JSON/CSV/logs),
ACCEPTANCE_MATRIX.json, OPEN_BLOCKERS.json, INTEGRATION_HANDOFF.md, manifest.json,
tools/gen_manifest.py, tools/verify_manifest.py, src/structural_ref/*.

## 6. Change log

- 2026-12-24: V1 frozen before implementation. No changes after freeze unless separate
  changelog commit.
- 2026-12-24: V2 (post-freeze method change, criteria unchanged): E4 no-damping dynamics uses
  4th-order symmetric Yoshida composition of the same velocity-independent NB Hamiltonian
  instead of velocity-Verlet. Reason: V1 velocity-Verlet at dt=0.3*dx/c has measured
  omega_bond*dt=0.3 and closure residual 1.67e-3 (baseline) / 2.78e-3 (no-break control),
  exceeding the predeclared 1e-3 threshold due to integrator error, not physics; V1 raw
  diagnostic preserved in `results/raw/E4_v1_verlet_diagnostic.json`; V2 baseline closure
  1.98e-4. No criterion/threshold was changed; damped variants retain velocity-Verlet and
  are reported with separate E_damp and residual. All other V1 definitions unchanged.
