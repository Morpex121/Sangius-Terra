# SPEC — MATTER-SEPARATION-AND-BIOMECHANICS-RD-1

Version: **SPEC V1 (frozen 2026-12-24, before implementation)**.
Seed: `20261224`. Units: SI (m, kg, s, K, J, Pa, N, m/s, kg·m²/s).
This is a synthetic research specification for fictional game objects. It does not define
medical injury thresholds for real humans and must not be used to optimize real harm.
Material names in experiments (`S_STRUCT`, `S_SOFT`, `S_PHASE`, …) are synthetic fixtures,
not player/weapon/material ids. Separation decisions must depend on physical fields and
material properties, never on weapon/character names or author-scripted cut lines.

Frozen rule: criteria below are fixed before results exist. Any later change requires a
new version in `CHANGELOG.md` with justification; old results stay recorded and are not
renamed. No post-hoc normalization, no weakening thresholds, no hiding FAIL/NOT_RUN.
Statuses are separate: `SOURCE_VERIFIED`, `CPU_EXPERIMENT_VERIFIED` (only actually run),
`PASS_STATIC`, `NATIVE_SOURCE_CANDIDATE_UNVERIFIED`, `BUILD=NOT_RUN`,
`TEST_EXECUTION_CPP=NOT_RUN`, `UE_NOT_RUN`, `GPU_NOT_MEASURED`, `RUNTIME_NOT_RUN`,
`PRODUCTION_ACCEPTANCE=false`, `INDEPENDENT_REVIEW_PENDING`.

## 0. Shared conventions

- Relative error of scalar `a` against `b`: `|a-b| / max(|b|, eps_scale)` with declared
  per-test `eps_scale`; absolute residuals reported alongside.
- Random numbers: deterministic 64-bit LCG (explicit in code), never `random` module state.
- Each experiment stores `status` ∈ {`PASS`, `FAIL`, `NOT_RUN`}, `criteria` list with
  `id`, `metric`, `value`, `op`, `threshold`, `ok`, `oracle_kind` ∈ {`analytic`,
  `independent_numerical`, `self_consistency`, `negative_control`}.
- An experiment is PASS only if every declared criterion is `ok=true`. FAIL is preserved.
- Time measured with `time.perf_counter`; report p50/p95 over listed samples, never FPS.

## F01 — affine patch and elastic response

Fixture: 2D plane-stress Q4 mesh on `[0,1]×[0,1]`, synthetic `E=30e9 Pa`, `ν=0.3`.
Affine displacement `u(x) = A x`, `A=[[2e-3, 5e-4],[-3e-4, 1e-3]]`.
Analytic stress `σ = C:ε`, plane-stress `C`.
Criteria:
- resolutions `n=4,8,16`: max nodal displacement error / max|u| ≤ `1e-10`;
  max element stress error / max|σ| ≤ `1e-8` against analytic `C:ε`.
- uniaxial tension strip `[0,1]×[0,0.2]`, traction `σ_xx=1e6 Pa`, roller left,
  `u_x(L) = σL/E` (plane stress, lateral free): rel error ≤ `1e-8`; monotone refine n=2,4,8.
- rigid rotation displacement field `u = (R-I)x` on constrained-boundary patch:
  strain energy / (E V) ≤ `1e-12` (objectivity/no spurious strain).
Oracle: analytic closed-form constitutive response and affine solution.

## F02 — hyperelastic / anisotropic model

Model: compressible Neo-Hookean in 3D
`Ψ_NH(F) = μ/2 (tr(FᵀF)-3) - μ ln J + λ/2 (ln J)²`, `J=det F`,
`P = μ(F - F⁻ᵀ) + λ ln J F⁻ᵀ`.
Anisotropic family term along unit `a0`:
`Ψ_f = (k1/(2k2))(exp(k2 (I4-1)²)-1)`, `I4 = a0·C·a0`, `C=FᵀF`;
`P_f = 2 (∂Ψ_f/∂I4) F a0⊗a0`, `∂Ψ_f/∂I4 = k1 (I4-1) exp(k2 (I4-1)²)`.
Fixtures: `μ=1e6 Pa`, `λ=1e6 Pa`; 3 seeded invertible matrices with `J∈[0.8,1.3]`.
Criteria:
- analytic vs central finite difference (h=`1e-7` relative) of `Ψ` wrt all 9 `F_ij`:
  max rel err ≤ `1e-6` (NH and NH+fiber separately).
- rigid rotation objectivity: `|Ψ(FQ)-Ψ(F)|/max(|Ψ|,1) ≤ 1e-10` for random `Q∈SO(3)`.
- near-incompressibility: `λ=1e4 μ`, uniaxial stress solution `P_xx=P_yy=0`
  at `λ_z=1.10`; compare against incompressible analytic
  `λ_lat=λ_z^-0.5`, `σ_eng=μ(λ_z-λ_z^-2)`; rel err in `λ_lat` ≤ `1e-3`,
  stress rel err ≤ `1e-3`, `|J-1| ≤ 1e-2`; and isochoric energy independent of `λ`:
  `|Ψ(J=1,λ=1e4μ)-Ψ(J=1,λ=1e6μ)| ≤ 1e-9 * μ`.
- anisotropy control: at `λ=1.05` along fiber vs transverse (k1=0.2μ,k2=4),
  `Ψ_along > Ψ_transverse` and fiber contribution > 0.
Oracle: analytic derivative formulas; closed-form incompressible limit.

## F03 — bond break and component separation

Graph: random geometric graph `N=200`, radius chosen for mean degree ~6; 30 seeded trials,
remove 15% of edges; chain `N=2048`; grid-like 3D voxel test optional.
Criteria:
- local two-sided BFS component labels equal full BFS canonical labels in 30/30 trials;
  union-find (independent oracle) equal too; 0 mismatches.
- chain middle-edge removal: exactly 2 components of 1024/1024; local examined nodes
  ≤ 1028 and < full examined nodes 2048.
- worst-case counter: local BFS visits > full/2 when removal forces large side — recorded
  and asserted honest O(component), no O(1) claim.
- timing p50 local vs full recorded (measured only, no UE claim).
Self-consistency + independent union-find oracle.

## F04 — geometric splitting (cube / tetrahedron / compound)

Scope: strictly closed convex polyhedra with outward-oriented faces, zero kerf. Plane
split `{x: n·x ≤ d}` / `{n·x ≥ d}`, clip each face, build cap polygon sorted around
centroid of section, triangulate fan; degenerate triangles rejected fail-closed.
Criteria:
- unit cube: plane through origin `n=(1,1,1)/√3`: `|V_A-0.5|≤1e-10`, same B,
  `V_A+V_B=1` rel ≤1e-10; independent `scipy.spatial.ConvexHull` volume agrees ≤1e-9.
- regular tetrahedron (`edge=1`): plane parallel to base at half height: small tetra
  volume `1/8` of total (independent analytic), other `7/8`, both closed/oriented.
- 20 seeded random planes crossing cube: rel volume sum residual ≤1e-10; centroid
  moment `V_A c_A + V_B c_B = V c` rel ≤1e-10; both closed (every directed edge once,
  reverse once) and ConvexHull volume agrees ≤1e-9.
- compound: two boxes (disjoint union as a compound of parts), cut plane crossing both;
  side volumes equal sum of clipped parts; total conserved.
- sequential cuts: split one side again; 3 pieces volumes sum to 1, all closed, lineage
  parent/child stable.
- fail-closed: plane outside solid, tangent at one vertex, coplanar with a face:
  returns `NoSplit/NoSplitDegenerate`, outputs unchanged (snapshot equality).
- transaction: injected commit validation failure rolls back snapshot exactly; original
  polyhedron/ledger hash unchanged; no orphan child committed.
Oracle: analytic cube/tetra volumes + independent ConvexHull integration + edge-pairing.

## F05 — state transfer to fragments

Fixture: homogeneous cube `ρ=2500 kg/m³`, `V=1 m³`, `m=2500 kg`, parent velocity
`v=(1,-2,0.5) m/s`, `ω=(0.2,-0.1,0.3) rad/s`, temperature `320 K`, composition
`{A:0.7,B:0.3}`. Cut plane through offset; children exact mass/inertia/centroid from
polyhedron integration (divergence theorem).
Criteria:
- mass sum rel ≤ `1e-12`; momentum sum abs ≤ `1e-9 kg·m/s`; angular momentum sum about
  chosen origin abs ≤ `1e-9 kg·m²/s`; enthalpy sum rel ≤ `1e-12`; composition sum abs
  ≤ `1e-12`; inertia (parallel-axis reconstruction about parent COM) rel ≤ `1e-10`.
- rigid-frame invariance: apply arbitrary rotation R and boost u to the same split;
  residuals change ≤ `1e-11` relative to scales.
- work/energy: child translational+rotational KE ≤ parent KE + `1e-9`; residual
  `E_res = K_parent - ΣK_child` recorded as `E_internal_or_limit_J` (not assumed zero);
  declared channel energy balance closes with that residual.
- bad transfer control (drop 1% mass / wrong angular momentum sign): validator rejects.
Oracle: exact polyhedron integrals + rigid-body identities.

## F06 — resolution sweep and fracture energy (E3 stays OPEN/FAIL)

Fixture synthetic `S_STRUCT`: 2D triangular spring lattice SENT specimen `0.6×0.3 m`,
centre notch from `x=0.3` to top? Use a horizontal slit from left? Fixed convention:
notch from `x=0.30` at `y=0.15` to right edge? Prior E3: SENT 0.6×0.3, notch x=0.3 from
y=0.15 to top, load by x; `Gc=300 kJ/m²`, `A_nominal=0.15 m²` fixed for ALL resolutions.
Resolutions `dx=0.10, 0.075, 0.05 m` (scaled coarse for CPU budget; explicitly NOT the
prior `.04/.025/.02` grid — declared CHANGED_MODEL analogue). Axial triangular bonds with
`E=30 GPa`, `ν=1/3` central-force constraint, brittle threshold calibrated from
independent crossing density oracle `n_c` over the notch ligament:
`e_b = Gc * t * dx / n_c? ` Exact formula is recorded in code from enumerated crossing
bonds: each broken bond dissipates `e_b = Gc * (A_nominal / n_bonds_crossing_ligament)`,
`k = E * t`? Use per-bond `k = E * A_bond / L0` with `A_bond = dx * t` (t=1 m thickness
in-plane t dropped; SI per thickness 1 m). `A_nominal=0.15 m²` divided by crossing count
`n_c(90°)` enumerated independently.
Criteria:
- resolution sweep completes (or solver limit recorded); `G_f_nom = E_frac / A_nominal`;
  PASS requires EVERY resolution: through-crack (2 components across ligament) AND
  `|G_f_nom/Gc - 1| ≤ 0.10` AND spread(max-min)/mean ≤ 0.10 AND no solver limit.
- If any criterion fails -> `F06 = FAIL` and `E3_OPEN_BLOCKER=true`; never normalized by
  actual cracked area, never partial crack declared PASS, never solver limit hidden.
- separately record stable post-peak path with displacement continuation; report max load
  and whether it reached through-crack.
- prior E3 FAIL evidence from `STRUCTURAL-REFERENCE-RD-1` (commit `61db3d35…`) and
  `STRUCTURAL-MATTER-RD-2` (`cd4ef790…`) / RD-3 (`51b708d0…`) remains referenced as FAIL;
  this experiment does not close it.

## F07 — thermal multilayer sample

Fixtures: (a) conduction slab `L=0.1 m`, `k=2 W/(m·K)`, `ρ=2500 kg/m³`, `cp=840 J/(kg·K)`,
insulated ends, `T(x,0)=293.15 + 40 cos(πx/L)`; Crank–Nicolson `N=50`, `dt` chosen so
`α dt/dx² = 0.02`, `t=20 s`. (b) synthetic phase material `S_PHASE`: `cp_s=2217`,
`cp_l=4217`, `Tm=273.15`, `Lf=350016 J/kg`, `cp_g=2067`, `Tb=373.15`, `Lv=2350080 J/kg`;
1 kg, heat from 260 K to 300 K, then cycle to 240 K and back 50 times. (c) expansion bar
`L=1 m`, `A=1e-2 m²`, `E=30 GPa`, `α=1e-5 /K`, `ΔT=50 K`.
Criteria:
- (a) relative L2 error vs analytic cosine decay ≤ `1e-4`; total enthalpy conserved in
  closed slab rel ≤ `1e-12`; zero-flux boundary residual ≤ `1e-12`.
- (b) enthalpy heater `ΔH = m*(h(T2)-h(T1))` matches analytic enthalpy (including latent
  plateaus) rel ≤ `1e-12`; plateau temperature `Tm` within `1e-12` while solid fraction in
  (0,1); partial fraction at `T=273.15` with known Q exact ≤ `1e-12`; 50-cycle hysteresis
  enthalpy residual ≤ `1e-9 J`; heat ledger `Q_external = ΔH` and fracture ledger `E_frac=0`
  separate keys (no double count); negative enthalpy attempt rejected.
- (c) free expansion `ΔL=αLΔT` rel ≤ `1e-12`, `W_ext=0`; constrained stress
  `σ=-E α ΔT` rel ≤ `1e-12`; elastic energy `U=½ σ (-ε) V` matches external work rel
  ≤ `1e-10`; total energy closure `Q_heat = ΔU + W_out` ≤ `1e-10`.
Oracle: analytic Fourier series, exact enthalpy integrals, thermoelastic closed form.

## F08 — functional graph of synthetic organism

Nodes with typed edges `support`, `signal`, `resource`, `actuator`; two independent
control sources (`biological`, `necromantic` via external work). Synthetic organism:
core, left/right actuators, soft layer, reservoir, sensor; functional state per node
(`charge_j`, `temp_k`, `resource_j`, `local_state_hash`).
Criteria (independent BFS oracle):
- baseline: both actuators available from biological source.
- remove one `support` edge: separated component detected, actuator in it unavailable
  (`available=false`), its local state hash unchanged bit-for-bit; no auto-heal after 100
  ticks; no scripted exception node (same rule evaluated for all nodes).
- remove signal edge only: structure intact (`component_count` unchanged), actuator
  unavailable; reconnect signal restores availability without restoring structure state
  changes (structure unchanged).
- necromantic source: provides signal/work to disconnected component; actuator becomes
  signal-reachable and controllable ONLY where structural support to its own actuated
  load path exists within the component (e.g., isolated limb actuator needs local support
  path; if none, availability remains false). It never restores removed support edges.
- resource depletion disables resource-dependent actuator; resource resupply restores.
- mutation auto-heal/ignoring-support must be caught (covered in F13 and local control).

## F09 — reduced-order / volumetric handoff

Fixture: 1D chain of 8 point masses connected by springs, fine state `(x_i, v_i)`;
reduced-order state = rigid aggregate `(M, COM, P, L) + 2 retained modal coordinates`
(first two eigenmodes of free-free chain); withheld modes = remaining modes.
Criteria:
- conservation on fine→reduced and reduced→fine: mass/p abs ≤ `1e-12`; angular
  momentum about origin abs ≤ `1e-12`.
- lost local deformation energy fraction `E_lost/E_internal` measured and reported;
  must be finite and in [0,1]; if > declared contract tolerance (0.5 for this fixture)
  handoff must refuse with `EnergyResidualExceeded` (not silently proceed).
- 20 cycles of handoff: no energy/mass/momentum drift beyond `1e-10`; no state creation
  (final fine energy ≤ initial fine energy + `1e-10`); hysteresis recorded.
- invalid transition: stale generation, mass mismatch > `1e-9`, NaN state, missing
  retained-mode payload -> fail-closed, outputs unchanged.
- functional state (a scalar carried per node) preserved exactly through handoff.
Oracle: analytic free-free chain eigenmodes (independent tridiagonal solution) and
closed-form conservation identities.

## F10 — WMS-style save/replay/rollback

Event-sourced body ledger: stable body ids, monotonically increasing generations, event
ids, canonical JSON hash (sorted keys, separators=(',',':'), ASCII). Plan/validate/commit
transaction; crash fixtures at 4 boundaries.
Criteria:
- duplicate event id -> no state change, idempotent, final hash identical;
- out-of-order/stale generation -> rejected, state unchanged;
- allowed order permutations of commuting independent events (heat A, heat B, split C)
  produce identical final canonical hash;
- injected crash at each of 4 points -> reload equals last committed generation exactly
  (hash equal), no partial write visible;
- rollback after validation failure restores previous hash exactly and leaves parent
  body present / no orphan children;
- stable child ids derived from parent id + split ordinal + generation, lineage
  parent→child preserved, no dangling references;
- NaN/negative mass/invalid phase rejected fail-closed.
Self-consistency (hash equality) + negative controls.

## F11 — two-way Character/SMS contact proposal

Fixture: spheres/discs 1D normal contact `m1=2 kg, m2=1 kg, v1=5 m/s, v2=-3 m/s, e=0.8`.
Criteria:
- impulse `J=-(1+e)(v1-v2)/(1/m1+1/m2)` rel ≤ `1e-12`; equal/opposite impulses;
  momentum before/after abs ≤ `1e-12`; total KE after ≤ before + `1e-12`, loss matches
  analytic `(1-e²)/2 · μ v_rel²` rel ≤ `1e-12`.
- proposal event-id idempotency: second application of same event rejected, state hash
  unchanged (no double apply), whether proposal arrives from Character or SMS side.
- Character side is observe/proposal only (`bAppliedByRuntime=false`); Matter/SPH
  handoff is `PROPOSED_ONLY`, not executed in runtime. No active runtime change.
- non-finite/negative mass rejected fail-closed.

## F12 — scaling and memory (measured vs estimated)

Benchmarks: connectivity local vs full on chain/random graph/3D grid at
`N=64,256,1024,4096`; topology split small mesh; state ledger size.
Criteria:
- record p50/p95 wall ms (Python CPU, measured) and tracemalloc peak bytes (measured)
  separately from O(N) analytical buffer estimates (labelled `estimated`);
- assert measured p50>0, p95≥p50, memory peak increases with N for full recompute;
- no extrapolation to UE FPS; GPU NOT_MEASURED. PASS is "measurement performed and
  internally consistent", not a performance target.

## F13 — negative tests and real mutation controls

Mutate real source files (text replacement in module source, executed in a fresh module
namespace; original test predicate run against mutated implementation). Required
mutations (each must be CAUGHT):
M01 geometry volume omits one piece; M02 topology ledger loses mass; M03 F05 angular
momentum sign/flip; M04 F07 latent heat set to zero; M05 F08 auto-restores removed
support; M06 F11 applies impulse twice; M07 F10 skips generation check; M08 F09 drops
momentum on coarse→fine; M09 F06 normalizes G_f by actual area post hoc; M10 F03 local
BFS returns wrong label; M11 F04 accepts tangent/no-split as valid output; M12 F02
uses wrong sign in hyperelastic pressure term.
Plus negative input tests: NaN, degenerate/zero-volume geometry, duplicate event,
missing generation, wrong-sign energy, double impulse, invalid topology commit.
Criteria: 12/12 mutations CAUGHT, all negative controls rejected with state unchanged.
Not a compiler test; Python CPU only.

## Gate G requirements (analysis, not a numerical test)

Representation ladder proposal (aggregate state/functional graph → reduced-order body →
local deformable region → fine topology), ARS selection signals (activity, error,
gradient, contact, field), SAR budget policy (explicit backlog/continuation/refusal; no
silent matter deletion; no arbitrary global fragment cap as physical law), memory
estimates CPU/GPU labelled `ESTIMATE_NOT_MEASURED`, 6 GB VRAM shared context, separate
collision rebuild/broadphase/visual cadence/async ownership note.

## Gate H (experimental C++)

Isolated research files only under `src/cpp/`; no Build.cs/production changes; static
checks only; all C++ test execution = NOT_RUN; no compile claim.

## Gate I (integration)

Ownership matrix for MaterialId, topology, mechanical, thermal/chemical, functional
graph, visual mesh, collision proxy, WMS identity, ARS representation, SAR budget;
options A (extend SMS), B (reuse open geometry backend), C (hybrid structural solver +
geometry backend), D (alternative); primary + fallback; minimal TerraLab slice and
long-term organism model.

## Out of scope

Real medical thresholds, real human harm optimization, GPU/RHI/UE execution, native
candidate compilation, runtime call-site changes, merging/pushing, independent acceptance
(this document can only produce self-review evidence; `INDEPENDENT_REVIEW_PENDING`).
