# INTEGRATION_HANDOFF.md — STRUCTURAL-REFERENCE-RD-1 (Gate D/E)

Status: proposal/handoff only; production Source/Config/Content/Contracts were NOT changed.
Baseline `edf378e7f6949f5e3a51b5ea863ffaf34461367d`; branch
`terralab/structural-reference-rd-1`. Gate D status: **PASS (mapping only)**;
production integration **NOT DONE**; independent review **REVIEW_PENDING**.

## 1. Comparison result that drives the architecture

| Model | Affine patch | Cantilever (finest error vs Timoshenko) | Fracture Gc(dx), fixed A_nom=0.15 | Cost / failure mode |
|---|---|---|---|---|
| Node-beam (explicit axial triangular network) | PASS (3.6e-16 u, 3.4e-16 stress) | PASS 1.01% (11859 nodes / 34862 bonds); coarse 19.8% | not primary; dynamic impact separately | per-step cost linear-ish in bonds (measured loglog slope 0.41 over 62..516 nodes, vectorized Python; not UE timing); local O(bonds) update; break is local flag; fixed nu=1/3; central-force truss can form mechanisms after bond loss |
| Lattice (quasi-static axial triangular network) | PASS (3.6e-16 / 3.4e-16) | PASS 1.01% (same elastic operator) | FAIL: mechanism after first crack events; partial G_f/Gc 0.683/0.767/0.812 for dx .04/.025/.02 (spread 17.1%, not through-crack) | global sparse solve per bond event; zero-tangent mechanism is a genuine limitation of axial-only truss; needs bending/angular stiffness or dynamic relaxation |
| FEM crack-band Q4 | PASS (7.8e-17 / 0.0) | PASS 0.43% (2560 elems) | FAIL: frozen V1 law stops at limit point/snap; partial G_f/Gc 0.546/0.387/0.334 for h .05/.03/.02, not through-crack; ledger residual <=4.6e-5 at stop | dense/sparse solves; local damage; strain-softening snap needs arc-length/cohesive/PF or smaller intrinsic length; remesh/contact not included |
| Peridynamics (bond-based, horizon 3dx) | PASS (1.4e-16 / 4.6e-16) with complete-neighborhood ring | PASS 5.9% (3050 nodes / 49959 bonds), non-monotone (37.9→3.34→5.9%) | not re-run (prior SMS RD FAIL/PARTIAL preserved; audit corrections cited) | pair/horizon bond count grows with horizon; naive pair loops O(N^2) without neighbor list; fixed nu=1/3; boundary/horizon effects; explicit internal length is natural for fracture |
| Voxel connectivity (face adjacency) | N/A (not elasticity) | N/A | not a stress model; supplies post-fracture connectivity/fragment IDs | typical interior removal local p50 0.15-0.30 ms vs full traversal (up to ~579x at 32^3); worst-case split is O(component) BFS (plane cut local max 2.25 ms; chain middle-break local ~N work); memory O(voxels) |

Full numbers: `results/raw/E1..E7*.json`, `results/summary.csv`. Observed in this
environment: CPU-only, Python 3.14.7/NumPy 2.5.2/SciPy 1.18.1; no GPU/UE measurements.
Not post-normalized: primary Gc metric always `E_frac/A_nominal` with fixed A_nominal=0.15;
actual broken-bond geometry is stored separately and never substituted.

## 2. Where each model is NOT suitable for arbitrary materials

- **Node-beam/lattice (central-force axial bonds)**: Cauchy relation forces nu=1/3 in 2D
  (E1/E2 oracle constants); cannot represent arbitrary Poisson ratio, anisotropy,
  compressibility, viscoelasticity or arbitrary plastic yield surfaces without extra
  interactions (angular/bending terms, multi-body/stiffness matrices, state-based
  peridynamics or FEM). Shear/bending stiffness is emergent and mesh/anisotropy dependent;
  axial truss loses positive-definite tangent (mechanism) after local bond loss (E3 LAT).
- **FEM crack-band (V1 local scalar damage)**: local softening needs an internal length
  and energy-consistent calibration; the tested V1 law with sigma0=30 MPa and l_ch=10 m
  has a limit point (snap) before through-crack, so Gc objectivity was not demonstrated;
  it also does not naturally provide collision fragments, large deformation, contact,
  anisotropic/nonlocal damage or arbitrary inelasticity; mesh-dependent unless regularized.
- **Bond-based peridynamics**: fixed nu=1/3, horizon-dependent surface/corner effects
  and bond-count cost; prior RD-2/RD-3/remediation showed G_f spread/mean failures even
  with state-based and phase-field candidates; not a drop-in arbitrary material law.
- **Voxel connectivity**: topology only; no stress, stiffness, inertia or energy law;
  treating voxels as rigid cells over-stiffens arbitrary continua; heavy memory for high
  resolution; local deletion maintenance is worst-case O(component) on bridge cuts.
- **Arbitrary materials require**: SPF-owned constitutive/admissibility selection with
  catalog properties, validated material-specific model (elastic/plastic/damage/phase),
  explicit internal length/regularization where softening exists, and a stated validity
  domain (small strain, isotropic, brittle/ductile etc). No single prototype here is a
  universal material model.

## 3. Proposed ownership (no duplicated state authority)

| State | Authoritative owner | SMS relation |
|---|---|---|
| Structural material state: recipe vs state, stable region/body IDs, rest geometry, bond/region topology, damage/plasticity/broken bonds, lineage, revision | **SMS** (proposed new owner decision; not ratified) | single source for structural state; checkpoint quiescent snapshots |
| Physical laws, constitutive admissibility, catalog properties | **SPF** (SangiusPhysicsFramework) | SMS requests/validates law+parameters through SPF; SPF does not own runtime bond arrays; no runtime link exists today (`Game/Source/Game` has 0 SPF references per preflight) |
| Water/ice/SPH grains, volumes, latent ledger, wake/sleep thresholds | **AM water** (`URuneShallowWaterSubsystem`/`FCore`; `WaterSphCore.h`) | explicit exchange package only (impulse/heat/mass ledger); never copy/duplicate grain state into SMS; production SPH stepping OFF |
| Rigid contacts, collision shapes/proxies, engine stepping of dynamic bodies | **UE/Chaos** (via existing `SliceRouter`/`FractureGC`/`RunePhysicsComponent` paths) | SMS emits approved fragment recipes/proxy bounds after split; Chaos owns contact impulses/lifecycle; Chaos must not own bond topology or damage state; SMS consumes contact impulse/impact packages |
| Durable envelopes/revisions/CAS/tombstone/lineage | **WMS** (TT5 Copper scope today; no structural provider) | SMS persists only via a future WMS structural provider; WMS owns transaction/revision/HEAD; SMS owns payload schema semantics. No provider exists now -> BLOCKED for persistence |
| Render-only visuals | **ARS** (render-only, DefaultOff, NoCollision) | SMS publishes read-only invalidation tokens (entity_id, generation, visual_revision, bounds); ARS never changes collider/state |
| Budgets/telemetry | **SimLoadGovernor** local budget; **SAR** observe-only proposals | SMS exports measured counters (nodes/bonds/dof/step_ms/bytes) read-only; no actuator; SAR_SCHEMA_MATCH=false |

## 4. Minimal adapters (proposed only; NOT existing APIs)

Existing verified interfaces to reuse (read-only references in SOURCE_MAP §3):
- Cut/GC: `Runes/SliceRouter.h:25 TrySlice`; `Materials/FractureGC.h:69,90,140,153`
  (`PlanarCut`, `RuntimeCut`, `ProductionFracture`), `:20 MaxFragmentsPerObject`.
- Impact/physics: `Runes/RunePhysicsComponent.h:235 IsAsleep`, `:449,451 bAsleep`;
  impact/contact block in `RunePhysicsComponent.cpp` (contract lines 1044-1199).
- Water: `Runes/RuneShallowWaterSubsystem.h:189 WakeOnBody`;
  `Terrain/StTerrainLakeVolume.h:52-53`; `Runes/WaterSphCore.h:59,96-108,123`.
- Budget: `World/SimLoadGovernor.h:44-45 FrameBudgetMs/CalmP95Ms`.
- Properties: `Materials/MaterialProfile.h:74,80,121,122 GetYoungModulusPa/
  GetTensileStrengthPa`.

Proposed adapter surfaces (names are proposals, do not assume them in production):
1. `SmsStructuralProvider` (SMS-owned): `CaptureQuiescent() -> SmsStateBlob` (canonical
   stable IDs, SI, bond/region topology, damage/plastic state, revision), `ValidateAndStage
   (ImpactPackage|ThermalPackage|CutRequest) -> Draft`, `Commit(tx_id, base_revision)`.
2. `SmsChaosBridge` (Game/Chaos owner): receives only committed fragment descriptors
   (`parent_id`, children IDs, convex hull/proxy bounds, mass, COM, inertia, velocity,
   visual revision) and emits measured contact impulse/energy packages back to SMS.
   Collision proxy rebuild happens once per committed split, not every tick.
3. `SmsWmsProvider` (future WMS provider): only when WMS owner accepts a structural
   envelope outside TT5 Copper scope; capture quiescent, CAS commit, tombstone/lineage.
4. `SmsWaterExchange` (AM water owner): explicit impulse/heat/mass ledger exchange; no
   shared particle arrays; water remains authoritative for its grains/volume.
5. `SmsTelemetryPort` (read-only): counters to SimLoadGovernor/SAR; ARS visual tokens.

## 5. Lifecycle, event order, determinism, failure handling

1. **Observe/Plan** (read-only): external cast/impact/field builds a package with source,
   SI units, impulse/work/energy and target stable ID.
2. **Validate**: finite values, units, stable ID/revision, mass/momentum/energy checks,
   material admissibility from SPF/catalog, capacity/lease; fail-closed refusal before
   publication (like WMS typed refusals).
3. **Stage draft**: structural update (bond break, split, damage, fragment aggregation)
   in a draft; compute connectivity with local maintenance for typical events and full
   traversal/canonical check at quiescent commit boundaries; compute collision proxies
   from committed particle/region state.
4. **Commit**: atomic structural revision (WMS CAS when persistence is in scope), ledger
   entry for elastic/plastic/fracture/damping/numerical terms; no partial topology.
5. **Publish to Chaos/ARS**: spawn/update fragments/colliders with committed IDs and
   proxy bounds; ARS gets read-only visual revision; Chaos contact results are new
   external packages in the next Observe/Plan (never silently mutate SMS state).
6. **Telemetry**: read-only counts/timing; no actuator writes.

- **Determinism**: fixed order arrays, stable string IDs (not array indices), fixed seed
  for offline tests; canonical JSON/LF hashing; floating reductions in deterministic order.
  UE/Chaos parallel contacts are not guaranteed bit-deterministic; therefore acceptance
  must use tolerances and ordered recorded event streams, with deterministic offline core
  as reference (not proof of UE determinism).
- **Sleep/wake/static↔dynamic**: SMS stores structural sleep/active state and wake
  reasons; Chaos owns rigid sleep. Adapter rule: a structural change (break/split/wake
  impulse above threshold) wakes the Chaos body and invalidates visual revision; a Chaos
  sleeping fragment receives no stepping updates; sleep dwell/threshold values are
  configuration, not hardcoded in SMS core.
- **Rollback/migration**: keep existing `SliceRouter`/`FractureGC`/`RunePhysicsComponent`
  paths authoritative until owner ratification and UE acceptance; SMS integration behind
  default-off feature flag and shadow/observe mode first (compare mass/COM/energy/IDs
  without changing production bodies). Commit failed validation -> no publication;
  WMS revisions monotonic, never auto-rollback over a newer revision, never resurrect
  tombstone. Migration of existing cut/GC bodies: emit read-only capture of
  mass/COM/inertia/volume and compare against SMS canonical state before any switch.

## 6. Open blockers and non-claims

- UE/UBT/Editor/Monolith/GPU/RHI lease NOT_RUN -> no engine integration/performance claim.
- No ratified SMS contract; no WMS structural provider; WMS scope remains TT5 Copper.
- SPF runtime link absent; PROPERTY_SOURCE_SPLIT remains open.
- Production SPH stepping OFF; water coupling only proposal.
- E3 fracture Gc objectivity FAIL for both implemented candidates (LAT mechanism;
  FEM limit-point/snap); do not ship either as an objective fracture law.
- Independent read-only review of frozen candidate: **REVIEW_PENDING**; no self-acceptance.
