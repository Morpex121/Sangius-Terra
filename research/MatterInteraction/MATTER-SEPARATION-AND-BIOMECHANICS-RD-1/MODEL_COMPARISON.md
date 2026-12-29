# MODEL_COMPARISON — Gate C (representation choice, no pre-declared winner)

Scope: compare physical structural representations for matter separation in TerraLab.
Evidence: baseline audit (`CURRENT_SYSTEM_AUDIT.md`), prior RD results read at exact SHAs
(`STRUCTURAL-MATTER-RD-1 f9d4885e`, `RD-2 cd4ef790`, `RD-3 51b708d0`,
`STRUCTURAL-REFERENCE-RD-1 61db3d35`), and our CPU experiments F01–F13 in `raw/`.
Synthetic fixtures only; no real-human medical thresholds.

## 1. Separation of concerns (mandatory)

| Layer | Responsibility | Candidate owner (proposed) | Not responsible for |
|---|---|---|---|
| Material model | constitutive law/allowed damage mode (`FMaterialModel`: elastic, hyperelastic, plastic, brittle, thermal, liquid), catalog properties, MaterialId | SPF/Matter (extend existing `FMaterialProfile`, data catalog) | solving contacts or mesh topology |
| Solver | integrate stress/strain/damage/contact over bodies on a time step | SMS (structural solver) for continuum/bonds; Chaos for rigid contacts; AM/SPH for liquid | visual mesh or functional graph |
| Topology | geometric split/merge/component extraction, closedness, caps, collision/visual mapping | topology backend (UE GeometryFramework/ProceduralMesh scoped; optional Manifold later) | physical truth (must consume solver plan + ledger) |
| Visualization | mesh/UV/material slots/decorative VFX | ARS/visual layer (read-only from authoritative state) | authoritative state/physics |
| Functional graph | control signal, actuator, support, resource reachability; functional consequences | new functional layer (proposal in F08/C++); owned by gameplay/organism system | geometry or stress values |

**Unified MaterialId / DTO proposal** (`proposed`, not yet ratified):
`FMatterMaterialId { uint32 CatalogRowId; uint32 Revision; FName StableAssetId; }` plus
`FMatterPhaseState { double TemperatureK; double EnthalpyJ; double SolidFraction; uint8 Phase; }`
and `FMatterMechanicalState { FMatterMaterialId; double MassKg; FVec3 COM_M; FVec3 P_Ns; FVec3 L_Nms; inertia tensor; double FractureEnergyJ; double PlasticEnergyJ; ... }`
(`MatterSeparationRd::FMaterialProfile/FLedger` in `src/cpp/` is a minimal starting DTO).
One ID resolves to catalog row + revision; no lookup-by-name in tick; `FName` used only
at asset import. Local per-solver state may differ (e.g., PD bonds vs FEM elements);
the ledger and MaterialId are shared, not the solver.

## 2. Representation matrix

Scores: ++ good, + acceptable, 0 conditional, − weak, n/a. Cost is relative CPU/engineering.

| Criterion | Graph / node-beam | Lattice spring | Cohesive FEM (crack-band/cohesive) | Peridynamics (bond/state) | XPBD / PBD | Voxel / SDF | Surface mesh cutting | Volumetric tetrahedral cutting | MPM | Hybrid (proposed primary) |
|---|---|---|---|---|---|---|---|---|---|---|
| Elasticity (general ν/E) | + (axial ν≈1/3; bending needs extra) | − (axial ν=1/3) | ++ | + (bond-based ν constrains; state-based better) | + | n/a (geometry/topology only; mechanics separate) | n/a | + | ++ (fluid/solid, need care) | ++ (solver chosen per material kind) |
| Plasticity | + (member yield; RD-1 J2 FEM/PD) | 0 | + (J2 FEM RD-1) | + (PD plastic bonds) | + (constraints) | n/a | n/a | + | ++ | + |
| Anisotropy (wood/fiber) | + (directional members) | + (directional bonds) | ++ (HGO fiber F02) | + (bond stiffness directions) | 0 | n/a | n/a | + | + | ++ |
| Fracture/separation | ++ discrete bonds/fragments | + (mechanisms after break; E3 FAIL) | 0 (RD-2/RD-3 objective G_f FAIL; snapping) | 0 (RD-1/2/3 resolution/horizon FAIL) | 0 (cut is constraint deletion without stress criterion) | + only as topological removal (no stress unless coupled) | + geometry cut only | + geometry cut only | 0 (needs damage) | 0 until objective fracture PASS |
| Resolution / mesh dependence | + (calibration still needed) | − (E3 spread) | 0 (internal length ℓ; RD-3 spread 20.7%, peak −52%) | − (horizon/δ/dx effects; RD-2 spread 31%) | − (constraint count dependent) | + geometry exact per grid | ++ geometry exact for closed convex | + (quality/boundary) | + (particles/size) | depends on solver; topology side exact for scoped class |
| Cost | + cheap | + cheap | ++ sparse FEM solves (expensive large 3D) | − many bonds | + fast explicit | + cheap connectivity; memory O(voxels) | + plane clip fast | 0 | − heavy | 0 (tiered: coarse cheap, fine local) |
| Stability | + explicit needs dt care; implicit stable | + | ++ implicit | + CFL | + generally stable | n/a | n/a | n/a | 0 CFL/transfer | + (use proven solver per tier) |
| Locality of change | ++ | ++ | 0 (solve global/mesh) | ++ | + | ++ | ++ | + | + | ++ local topology + solver region |
| Arbitrary geometry | + (graph can be generated) | + | ++ | ++ | ++ | + (volume grid) | − (closed mesh; open/non-manifold issues) | + | + | primary: closed convex/procedural scoped; future Manifold/robust backend |
| GPU suitability | + | ++ | 0 (sparse direct not trivially GPU) | ++ | ++ | + (voxel ops) | 0 | 0 | ++ | GPU NOT_MEASURED; CPU-first |
| Adaptation coarse↔fine | ++ (graph coarsen) | + | 0 | + | 0 | + | n/a | 0 | 0 | ++ representation ladder with explicit residual contract (F09) |
| Baseline match | closest to `RuneRoomSparseVoxel/Fracture` graph + `SmsNodeBeam` native | RD-1/2/Reference prototypes | RD-1/2/3 | RD-1/2/3 | iMSTK (reference) | baseline `RuneRoomSparseVoxel`, terrain voxel blocks | baseline SLICE (`SliceGeometry`/`RuneHybridPlaneCut`), GC | none in baseline (`RuneHybridVoxelSource` approximates) | none | combines baseline SLICE topology + SMS native ledger + Chaos rigid |

## 3. Readings that must not be overclaimed

- **Surface/topology cut is not physics.** Our F04/C++ prove robust zero-kerf convex
  splitting and closedness for scoped geometry, not that such a cut is physically
  admissible. Energy/material contract (F05, `TOPOLOGY_CONTRACT.md`) must gate any
  commit.
- **E3/objective fracture is not closed.** Prior evidence at `cd4ef790`, `51b708d0`,
  `61db3d35` and our F06 all remain FAIL/open: fixed `A_nominal`; no post-hoc actual
  area normalization; no partial-crack PASS; solver_limit not hidden. Our F06 analogue
  (coarse grids `dx=0.10/0.075/0.05`) produced `G_f_nom = 330.0/369.2/347.4 kJ/m²`
  (Gc 300), spread 11.2%, max dev 23.1%, through-crack false for all, solver_limit
  true for 8×8 and 12×12 -> honest `FAIL`, `E3_OPEN_BLOCKER=true`.
- **Voxel/SDF** is a topology/connectivity accelerator, not a stress model. F03 local
  BFS matches full BFS/union-find (0 mismatches) and chain local examined 1024 vs 2048;
  worst case is still O(component) (no O(1) claim).
- **PD/lattice** prior results: bond-based fixes ν, horizon dependence, surface layer;
  state-based affine patch fail ~14.7% (HIGH-05 from SMS RD audit, native report),
  phase-field/state-based RD-3 failed peak+G_f simultaneous calibration.
- **XPBD/PBD** (iMSTK) is attractive for deformable real-time but cutting is discrete
  constraint removal; stress-based separation criterion and energy ledger must be added
  by us — not free.
- **MPM** not implemented in baseline or in our experiments; GPU/CPU cost not measured;
  listed for completeness, not recommended now.

## 4. Coarse proxy vs fine representation

| Tier | Representation | Accuracy / error contract | Cost | Use |
|---|---|---|---|---|
| L0 aggregate / functional | functional graph + aggregate state (mass, COM, P, L, H, phase, availability) | no local deformation; mass/p/L/H exact within ledger tolerances; functional state bit-exact | tiny | distant bodies, dead/resting components, organism when not interacting |
| L1 reduced-order body | rigid body + retained modes (e.g., 2 modes in F09) / reduced constraints | measured lost internal energy fraction; refuse if > contract (F09: 1.06% lost in fixture, high-mode fixture refused) | low | whole-body motion/contact before local deformation matters |
| L2 local deformable region | FEM/PD/lattice/XPBD patch around contact/field gradient, boundary coupled to L1 | solution-dependent; must declare solver & convergence/error; F01/F02 cover elastic/hyperelastic patch only | medium | cut area, thermal shock zone, impact site |
| L3 fine topology | scoped convex/procedural split (F04), future robust non-convex backend | exact for closed convex zero-kerf; unsupported geometry fail-closed | high | actual release of fragments/new bodies, visual/collision geometry |

ARS representation selection (proposal): activity, contact, field gradient/error,
visible proximity, functional reachability — **not distance only**. SAR/budget: budget
exhaustion must produce explicit backlog/continuation or controlled approximation/
refusal; never silent matter deletion; no arbitrary global fragment cap as a physical
law (baseline `SliceRouterMaxPiecesPerRoom=200` is an implementation cap, must be
reported as refusal/backlog in future integration, not physics). GPU memory numbers:
**ESTIMATE_NOT_MEASURED**; 6 GB VRAM is shared by entire game; no claim made.

## 5. Recommended architecture direction (not a winner by fiat)

- **Primary (Option C hybrid):** keep Chaos for rigid contacts/lifecycle; keep/extend
  **existing SMS structural layer** (SI ledger/validation from
  `RuneRoomRigidBody`/native `SMS` DTOs) as single structural authority; use **UE
  GeometryFramework/ProceduralMesh scoped topology backend** for closed convex/procedural
  splitting with strict fail-closed policy; material laws from SPF/Matter; functional
  graph separate; WMS/ARS/SAR consume read-only snapshots.
- **Fallback (Option B / D):** if arbitrary non-convex/self-intersecting volumetric
  topology becomes a hard requirement, evaluate Apache-2.0 **Manifold** behind a
  topology-backend interface (offline oracle first; license clean; no integration
  claimed), or restrict bodies to procedural closed compound class. Not CGAL/liblg-cgal
  (GPL), not Cataclysm code (CC-BY-SA), not SOFA/iMSTK frameworks wholesale.
- **Explicit non-goal:** one solver for all substances. Different material classes
  (brittle solid, ductile metal, wood anisotropic, layered soft organism, fluid/water,
  gas/fire) use appropriate constitution/solver under one MaterialId + ledger +
  topology contract.
