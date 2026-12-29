# INTEGRATION_HANDOFF — Gate G (adaptivity) + Gate I (ownership, options, slices)

Status: **PROPOSED / read-only analysis**. Baseline `7abb51be…`; production untouched.
All native candidates are `NATIVE_SOURCE_CANDIDATE_UNVERIFIED` (source-only, BUILD=NOT_RUN).
Statuses global: `UE_NOT_RUN`, `GPU_NOT_MEASURED`, `RUNTIME_NOT_RUN`,
`PRODUCTION_ACCEPTANCE=false`, `INDEPENDENT_REVIEW_PENDING`.

## 1. Preflight / source SHAs (verified `git rev-parse`)

| Branch / source | Exact SHA | Note |
|---|---|---|
| Central baseline `codex/central-integration-1` | `7abb51be6d543091abc9835c6a63f0f2b225ccae` | ancestor check passed; not replaced |
| This task branch | `terralab/matter-separation-and-biomechanics-rd-1` | worktree `Game-MatterSeparationRD1`; SPEC V1 frozen `a0cba578f2118c36b43155dc45232d0a1dbf3a23` before code |
| `terralab/structural-matter-native-1` | `6f23e8ea053966f849fe56a5455922e5de360998` | source candidate; SMS DTO/kernels source-only |
| `terralab/character-physics-native-1` | `5d6dea12112d840958645c4a3f20b6a023241b51` | character source candidate |
| `terralab/matter-interaction-native-1` | `e781300f8fdd00273754effaecbd5ed22f3efcef` | thermal/gas/chemistry source candidate |
| `terralab/am-numerical-core-native-1` | `72763a869ccb2e389324a36182cabd0811cfb9cf` | AMNumericalCore/AMSphHydroCandidate/AMObserveAdapter |
| `terralab/world-simulation-native-1` | `acce73593d514351014e3eaf91b3cd29ee588485` | lifecycle/journal/handoff candidate |
| `terralab/structural-matter-rd-1` | `f9d4885e6f6010cd467822e34b68e040c920bd8d` | prior RD evidence, FAILs preserved |
| `terralab/structural-matter-rd-2` | `cd4ef79000e6faf0c218873d0d374866a318cf06` | Gate B FAIL preserved |
| `terralab/structural-matter-rd-3` | `51b708d01fa02fc25f1c6ddbb5b1da6b23342b49` | Gate B FAIL, hybrid BLOCKED preserved |
| `terralab/structural-reference-rd-1` | `61db3d35afb327d8b1f58fd684670a540488e424` | E3 FAIL open, E1–E7 |
| `terralab/water-system-comprehensive-rd-1` | `40eb6a52593228ed957c2ec7ef0a656255a2a9ab` | Water RD dependency available |
| `terralab/world-simulation-rd-1` | `f774594c4af94e92050666e9b82e26cc1da8a6f7` | WMS/WGS lifecycle RD |
| `terralab/character-physics-rd-1` | `03fc96a02edade606e3ccca1b7a0670df1194962` | character RD |
| `terralab/matter-interaction-rd-1` | `becf3ed7768305ee001b4a19493574fd937ed30e` | matter RD |
| `CROSS-SYSTEM-COUPLING-NATIVE-1` | **pending (not found in branches)** | do not block; mark open |
| Open sources (pinned) | see `raw/open_source_evidence.json` | SOFA `c40c79f6…`, iMSTK `4e0ae04a…`, FEBio `32f11dd1…`, OpenSim `7e60ab54…`, Chrono `7d1f3b56…`, Overgrowth `245fe482…`, Cataclysm `39571268…`, CGAL `6884afb2…`, libigl `6ef11ac6…`, Manifold `48cd5251…`; geometry-central UNVERIFIED |

## 2. Ownership matrix (verified symbols vs PROPOSED)

| State / interface | Authoritative owner | Real symbol / file @ baseline or PROPOSED | Units | Timestep / exchange order | Generation / failure |
|---|---|---|---|---|---|
| MaterialId + catalog profile | SPF/Matter | `FMaterialProfile` `Materials/MaterialProfile.h:27`, catalog `Data/MaterialData.*`; unified ID **PROPOSED** (`FMatterMaterialId`) | SI accessors; stored fields GPa/MPa/float | read-only at spawn/import; immutable per revision | revision check; cannot special-case by name in tick (remove `EMaterialType::Wood` branch from geometry logic, move to explicit material field) |
| Topology (geometry) | topology backend (UE GeometryFramework/ProceduralMesh scoped) | `Runes/SliceGeometry.*`, `SliceRouter.*`, `RuneHybridPlaneCut.*`; contract **PROPOSED** `TOPOLOGY_CONTRACT.md` | m double in contract; convert cm at boundary | plan→validate→commit after solver request; event-driven | typed `EFailure`, snapshot rollback, stable IDs |
| Mechanical state / ledger | SMS (structural model) | **native candidate** `SMS/*` @ `6f23e8ea` (not in baseline); baseline closest `Runes/RuneRoomRigidBody.*` (test-room) + `SliceField::ComputeMassProps` | MSI (m,kg,s,N) | fixed/substepped solver step; single writer per body; consume contact/field proposals before commit | `FSmsLedger`/`FChannels`; fail-closed; **PROPOSED** production DTO |
| Thermal / chemical state | SPF/Matter | `UMaterialStateComponent` (`Materials/MaterialStateComponent.h`), `FMaterialProfile` enthalpy, `ThermalPropagationSubsystem`, `MaterialContactReactions` | J, K, kg, W/mK; current contact `ApplyPair` uses `ThermalConductionScale` gameplay float — must be SI-aligned in future adapter | thermal tick 0.25 s today; exchange heat before fracture decision in same tick | explicit ledger channels; no double count with RunePhysics heat; `ApplyHeatEnergy` failure/no mutation |
| Contact / rigid lifecycle | Chaos + Character | `URunePhysicsComponent`, `RuneRoomRigidBody`, `RuneRoomContact`; character native candidate `CharacterPhysics/...` @ `5d6dea12` PROPOSED adapters | Chaos cm vs SI kernel m | Chaos step; contact proposals event-id dedup; equal-opposite; apply once (F11) | proposal id dedup; passive energy creation reject; `UnfundedCorrection` |
| Fluid / SPH / AM | AM/SPH core | `Runes/WaterSphCore.*`, `WaterSphNeighbors.h`, `WaterSphCoarsen.cpp`, `Terrain/StTerrainLakeVolume.*`; **native** `AMNumericalCore`, `AMSphHydroCandidate`, `AMObserveAdapter` @ `72763a86` | FVolume.MassKg double; SI façade | SPH substeps CFL; production stepping **OFF** | `PROPERTY_SOURCE_SPLIT` open; SPH PRESSURE-SI-1 BLOCKED; `PROPERTY_SOURCE_SPLIT`; no direct structural ledger merge |
| Functional graph | organism/gameplay (new layer, PROPOSED) | `FUNCTIONAL_GRAPH_CONTRACT.md`; `src/cpp/MatterSeparationFunctionalGraph.*` (static only) | J, counts | evaluated on structural/topology events + resource tick; before AI availability | node-local state preserved; no auto-heal; no scripted immunity |
| Visual mesh / presentation | ARS visual layer (read-only) | `ARS/ArsContracts.h`, `ArsMutableVisualBackend.*`; `UDynamicMeshComponent`/`UProceduralMeshComponent`; `UMaterialStatePresentationComponent` | render units | after authoritative commit, same/next frame; never writes physics | stale/retired state rejected; visual failure non-authoritative |
| Collision proxy | physics/topology adapter | Chaos convex `FKConvexElem`/BodySetup; `RuneHybridBodyReplacement.*`; **PROPOSED** proxy DTO in topology commit | m/cm at boundary | rebuild before `SetSimulatePhysics` (AGENTS: transform/rescale before attach/sim) | invalid/empty proxy fails plan validation |
| WMS identity / durable state | WMS | baseline `ZoneSaveGame.h` `FZoneBodyRecord`, `ZoneBodyPersistence.*` (**Copper only**), `WmsCopperRuntime.*`; **native proposal** `WorldSimNative*` @ `acce7359`; **PROPOSED** structural provider | record cm/float; future SI DTO | commit after ledger validation, before parent retire/child publish; journal order | stable IDs/lineage/generation/dedup/hash; rollback on provider failure; crash recovery (F10) |
| ARS representation | ARS | `ARS/ArsContracts.h` shadow-only, `ArsSpatialPolicy.*`, `ArsVisualCostContract.*`; **PROPOSED** structural LOD selector | telemetry ms/MB/schema | read-only observe; selects tier proposal | schema pin mismatch blocked; no actuator write |
| SAR budget | SAR/SimLoadGovernor | `World/SimLoadGovernor.*` (3-level cap ladder), `RuneActiveBodyBudget.*`; `SliceRouterMaxPiecesPerRoom=200` implementation cap; **PROPOSED** backlog/continuation token | counts/ms/MB | per frame/pump; proposal validation before apply | explicit backlog/refusal; no silent matter deletion; v2/v2.1 mismatch not bypassed |

Roles verified against actual code: SMS is **not** in baseline production (native
candidate branch only; baseline structural math lives in `RuneRoom*` test-room and
`Slice*`); SPF/Matter owns `FMaterialProfile`/enthalpy/contact graph; AM/SPH owns water
facade; Character owns movement/HP/Sword but not structural bodies; WMS is Copper-scoped;
WGS has procedural tree/lab shapes but no ratified structural generator; ARS/SAR are
read-only/shadow.

## 3. Adaptivity (Gate G) proposal

Representation ladder: L0 aggregate/functional → L1 reduced-order body → L2 local
deformable region → L3 fine topology (`MODEL_COMPARISON.md` §4). ARS chooses tier by
activity, contact, field/error gradients, functional reachability and visible
necessity — **not distance alone**. SAR budget contract:
- coarsening must preserve causal consequences: mass/COM/p/L/H ledger, retained damage
  (no strength restore), broken bonds never auto-restored (F09/F10, RD-1 D2);
- budget exhaustion yields explicit **backlog/continuation** (bounded work token) or
  controlled approximation with recorded residual, or refusal — never silent deletion
  of matter; baseline `SliceRouterMaxPiecesPerRoom=200` silently returns false (not a
  physical law) — replace with reported continuation/refusal in future integration;
- memory estimates: CPU buffer estimate for F12 N=4096/E=6139: measured tracemalloc
  peak 122,920 B vs O(N+E) estimated 212,912 B (Python objects; labelled); GPU/VRAM
  estimates **ESTIMATE_NOT_MEASURED**, 6 GB VRAM shared by whole game; no UE FPS
  extrapolation (F12 Python CPU p50 ≈0.027→2.19 ms across N=64→4096, run-dependent, is
  measured Python CPU only);
- separate cadences: collision rebuild on topology commit; broadphase owned by Chaos
  (do not duplicate); visual update cadence in ARS; async ownership: one writer per
  body state; no cross-thread mutation without event/generation gate.

## 4. Integration options (A–D) and choice

| Option | Scope | License | Risks / accuracy / perf / rollback | Verdict |
|---|---|---|---|---|
| A: extend existing SMS/structural candidate + baseline SLICE | adopt native SMS DTO/kernels (`6f23e8ea`) into `Game/Source/Game/SMS/` only after build; keep SLICE topology for closed convex/procedural; wire ledger validator into `SliceRouter::FinishCut`/`ZoneBodyPersistence`; replace gameplay thresholds with material model field | project code + MIT-formula reimplementation; UE license | Medium change; preserves existing gameplay/tests; rollback = feature flag off (keep old GC/SLICE paths); accuracy scoped convex + validated ledger; perf unmeasured `BUILD=NOT_RUN` | **Primary** (Option C hybrid described below is the target form) |
| B: reuse open geometry/topology component (Manifold Apache-2.0; CGAL/libigl-cgal excluded by GPL; SOFA/iMSTK too heavy) | external topology backend behind proposed interface, offline/CPU or plugin | Manifold Apache-2.0 compatible with notices; CGAL GPL not allowed | Adds dependency/build/UE conversion cost; still needs our ledger/contract; rollback via backend flag; perf unmeasured | **Fallback only if arbitrary non-convex topology becomes hard requirement** |
| C: hybrid structural solver + separate geometry backend | SMS structural authority/ledger (mechanics/thermal/chemistry via SPF) + UE GeometryFramework scoped topology (closed convex/procedural; future Manifold interface) + Chaos rigid contact/lifecycle + separate functional graph | project + UE; external only if chosen | Most faithful to R3 ownership; needs adapter contracts, SI boundary, event ordering, WMS provider; medium-high engineering; incremental slices with rollback flags; accuracy scoped per solver | **Selected primary** |
| D: alternative (e.g., pure voxel/MPM/gameplay graph) | uniform voxel/XPBD/MPM solve all substances | mixed | Discards proven rigid/thermal/contact baseline; E3/PD/XPBD unproven; high cost; GPU unmeasured | Not selected; keep as research fallback for fluid/soft only if future evidence |

## 5. Minimal TerraLab slice (demonstrable increment, not full organism)

Synthetic closed convex/procedural body (e.g., lab box/compound, `FMatterMaterialId`
synthetic brittle solid with catalog-like fields) →
1) contact/impact proposal from Character/Chaos equals equal/opposite impulse (F11) →
2) structural planner computes plane split from aim/field (no weapon-name rule; physical
threshold contract from material field) and validates closed/oriented/mass/COM/p/L/H/
inertia/work (F04/F05) →
3) commit via topology transaction: children with stable IDs/lineage, retired parent,
collision proxies, visual meshes (UE DynamicMesh/ProceduralMesh scoped) →
4) thermal contact interaction updates child enthalpy/phase without double-counting
(F07 ledger separation; Matter adapter extends `UMaterialStateComponent`) →
5) WMS-style save/replay with generation/dedup/rollback/crash fixtures (F10) →
6) ARS/SAR read-only: tier/LOD telemetry, budget refusal/backlog reported. No full
organism claim. Production acceptance requires future build + authorized UE test run
(NOT_RUN here).

## 6. Long-term organism model

Layered synthetic composite (`FUNCTIONAL_GRAPH_CONTRACT.md`) with soft shell/matrix/
fibers/rigid elements/fluid reservoirs; L0 functional graph always present; L1 reduced
body + L2 local deformable patch around damage; topology changes only at L3 when budget
allows; necromantic/external work source as separate nullable signal/power edge; AI uses
observable availability only. No mandatory stamina gates; two dashes/double jump
untouched. Medical realism explicitly out of scope.

## 7. Handoff for Qwen (short, read-only audit priority)

Check urgently (within limited budget):
1. **Risky places / exact SHAs**: `SliceRouter.cpp:60-83` rollback order; `ZoneBodyPersistence.cpp:154-255` Copper-only validation; `ThermalPropagationSubsystem.cpp:555-574` float/gameplay heat vs SI enthalpy; `MaterialProfile.h:278-294` Ice `LatentHeatFusion_JPerKg=334000` vs `TerraWaterCatalog::latent_fusion` (350016) — duplicate constant risk; `RuneRoomSparseFracture.h:30` declarative coefficients; `SliceRouter.cpp:26` cap 200; `FractureGC.h:173` shock-unit bridge; `RunePhysicsComponent.cpp:1122-1135` impact gameplay load; baseline `7abb51be…`.
2. **Independent oracles**: analytic plane-stress C matrix & affine displacement (F01); NH/HGO analytic PK1 + incompressible closed-form (F02); union-find/full BFS (F03); ConvexHull volume + analytic cube/tetra (F04); exact polyhedron integrals + rigid identities/frame invariance (F05); analytic Fourier cosine decay/enthalpy integral/thermoelastic (F07); BFS oracle/F08; analytic free-free chain modes (F09); canonical SHA-256 hashes F10; analytic impulse/KE loss F11. Do not accept F06 as PASS; E3 stays FAIL/open.
3. **Mutations**: 12 real source mutations M01–M12 all CAUGHT (`raw/F13.json`); inspect mutation list in `src/matter_rd/mutations.py`; negative controls N01–N09 all rejected unchanged.
4. **Provenance**: every open source commit/file/SHA-256/line is in `raw/open_source_evidence.json`; no code copied; check `LICENSE_MATRIX.md` (CGAL GPL, Cataclysm CC-BY-SA, geometry-central UNVERIFIED).
5. **Scope/blockers**: F06 FAIL; E3 open; HIGH-04 dynamic PD ledger not transferred/closed; native candidates unbuilt/unverified; WMS structural provider absent; SPH stepping OFF; arbitrary non-convex topology unsupported; BUILD/TEST_CPP/UE/GPU/RUNTIME NOT_RUN; `INDEPENDENT_REVIEW_PENDING`; do not ask Qwen to repeat the whole review.

## 8. Handoff for Codex (future authorized build/runtime stage)

Patch points (when authorized; not done here):
- **Keep** Chaos rigid contact/lifecycle, SLICE convex/compound cutting for procedural
  bodies, thermal enthalpy model/contact graph, WMS copper scope, ARS shadow contracts.
- **Add** `Game/Source/Game/SMS/` from native candidate `6f23e8ea` only after source
  review/build permission; add adapter boundary (cm↔m, kg·cm/s↔N·s, float→double ledger)
  between `URunePhysicsComponent`/`UProceduralMeshComponent` and SMS ledger/validator.
- **Replace/extend**: `SliceRouter::FinishCut`/`SliceContinuation::Transfer` to call
  unified validation (mass/p/L/H/composition/inertia within contract, rollback);
  `ZoneBodyPersistence::CommitCut` general provider/generation/event-id dedup, not
  Copper-only early return; remove material-name branch `SliceRouterField` Wood
  density trick into explicit data/profile field; route material thresholds from
  `FMaterialProfile`/SPF instead of gameplay shock constants or declare them explicitly
  as gameplay and stop claiming physical stress.
- **Dependencies**: none added in this RD; if external topology backend needed evaluate
  Manifold (Apache-2.0) behind interface; never link CGAL/liblg-cgal/GPL or copy
  CC-BY-SA code. Do not change Build.cs until approved.
- **Test commands (future, only when build allowed)**:
  `powershell -ExecutionPolicy Bypass -File tools\ue\build_ue.ps1`;
  exact names after adding tests, e.g. `build_ue.ps1 -Tests "Game.SMS.Native.<TestName>"`
  (no wildcard; read actual list first); current C++ research tests are standalone
  `src/cpp/MatterSeparationTests.cpp` (NOT_RUN; not registered in UE).
- **Rollback**: feature flags default OFF; keep old SLICE/GC path intact; atomic
  transaction snapshot/rollback; WMS provider disable returns previous state; revert
  branches without merge/push; baseline `7abb51be…` preserved.
- **Production acceptance (future, not claimed)**: independent reviewer accepts exact
  final SHA, build+UE tests pass with exact names, F04/F05/F10/F11 criteria run at
  runtime with SI ledger, E3 status decided separately (do not close by partial crack/
  post-hoc area/solver_limit), safe for gameplay R3 behavior unchanged, all statuses
  updated honestly.

## 9. Known dependencies / open blockers

Water RD-1 `40eb6a52…` available; `water-system-comprehensive-rd-2` shares baseline
HEAD (`7abb51be` in worktree list); `CROSS-SYSTEM-COUPLING-NATIVE-1` pending. See
`OPEN_BLOCKERS.json`.
