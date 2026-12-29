# SOURCE_MAP.md — STRUCTURAL-REFERENCE-RD-1 (Gate A)

Access date for all external references: **2026-12-24**. External content is treated as
data/reference only; no external code or assets were copied into this repository.
Class tags: `SOURCE_VERIFIED` (read from pinned source file), `DOCUMENTED` (official
documentation), `OBSERVED` (measured in this workspace), `HYPOTHESIS`, `UNKNOWN`.

## 1. Baseline and workspace state (OBSERVED)

- Repository root: `C:/Users/Hasee/Desktop/projekt/Game`; `git rev-parse HEAD` =
  `edf378e7f6949f5e3a51b5ea863ffaf34461367d` (`master`), 2026-12-24.
- New isolated worktree: `C:/Users/Hasee/Desktop/projekt/Game-Structural-Reference-RD-1`;
  branch `terralab/structural-reference-rd-1` created from `edf378e7...`.
- Main worktree at start was dirty with foreign/untracked files (`Saved/Logs/MonolithCalls.jsonl`,
  `.codex-attachments/`, `.orch/`, `.qwen/tmp/*`, `docs/`, `TERRALAB-VISUAL-*`, `opencode.json`,
  `Game/Plugins/Source`); they were not touched. All changes of this task live only under
  `Game/docs/STRUCTURAL-REFERENCE-RD-1/` in the new worktree.
- Existing RD packages read-only as prior art:
  - `Game/docs/STRUCTURAL-MATTER-RD-1/` @ `f9d4885e6f6010cd467822e34b68e040c920bd8d`
  - `Game/docs/STRUCTURAL-MATTER-RD-2/` @ `cd4ef79000e6faf0c218873d0d374866a318cf06`
  - `Game/docs/STRUCTURAL-MATTER-RD-3/` @ `51b708d01fa02fc25f1c6ddbb5b1da6b23342b49`
  - `Game/docs/SMS-RD1-RD2-REMEDIATION-1/` @ `0313e4eb...` (content `d2152ab1...`)
  - Independent audit: `C:/Users/Hasee/AppData/Local/Temp/opencode/sms-audit/INDEPENDENT-REPORT-SMS-RD1-RD2.md`
    (dated 2026-12-20), verdict `BLOCKED_REVIEW`; findings HIGH-01..07, MED-01..06,
    LOW-01..03, R01..R12. Known defects not repeated here: see SPEC.md §0.
- Environment (OBSERVED): Windows 10, Python 3.14.7, NumPy 2.5.2, SciPy 1.18.1, CPU-only;
  no UE/UBT/Editor/Monolith/GPU/RHI runs; no lease requested.

## 2. Reference projects

### 2.1 Rigs of Rods (node-beam, GPL-3.0)

- Source pin: `RigsOfRods/rigs-of-rods` commit
  `02b1e08a887f1da07250c8e0b5f780d4c0986258` (2026-12-21T01:16:33Z; GitHub API commit
  query; `default_branch=master`; accessed 2026-12-24). URL:
  `https://github.com/RigsOfRods/rigs-of-rods`.
- License (`SOURCE_VERIFIED`): GitHub API license `GPL-3.0`; root `COPYING` contains
  "GNU GENERAL PUBLIC LICENSE Version 3, 29 June 2007"; file headers e.g.
  `source/main/physics/ActorForcesEuler.cpp:1-17` state "Rigs of Rods is free software:
  you can redistribute it and/or modify it under the terms of the GNU General Public
  License version 3".
- Claims (all `SOURCE_VERIFIED` at the pinned commit; file/line from `raw.githubusercontent.com`):
  - Soft-body model = nodes + beams: `source/main/physics/Actor.h:50` "Softbody object;
    can be anything from soda can to a space shuttle"; `:384` `beam_t* ar_beams`;
    `:412` `ar_node_to_beam_connections`; `doc/angelscript/` beam class references.
  - Beam state: `source/main/physics/SimData.h:304` `struct beam_t`; `:311` `float k`
    (tensile spring); `:312` `float d` (damping factor); `:317` `float strength`;
    `:334-335` `initial_beam_strength`, `default_beam_deform`.
  - Per-step force order: `source/main/physics/ActorForcesEuler.cpp:46`
    `Actor::CalcForcesEulerCompute`; `:63` `this->CalcBeams(doUpdate)`.
  - Beam axial force, damping, plasticity/deformation, break threshold:
    `ActorForcesEuler.cpp:1211` `Actor::CalcBeams`; `:1218` relative beam vector;
    `:1226` `difftoBeamL = dislen - ar_beams[i].L`; `:1232` relative velocity;
    `:1382` `if (len > ar_beams[i].strength)`; `:1395-1396` `bm_broken = true;
    bm_disabled = true`; `:1408-1425` detacher group cascade; `:1464-1465`
    equal/opposite node forces `p1->Forces += f; p2->Forces -= f`.
  - Sleep/wake of whole actors: `source/main/physics/ActorManager.cpp:844`
    `ActorManager::UpdateSleepingState`; `:854-866` velocity squared threshold 0.01
    and 10 s sleep counter -> `LOCAL_SLEEPING`; `:874-886` `RecursiveActivation`;
    `:889` `WakeUpAllActors`; `:676` `CheckActorCollAabbIntersect`; `:1248`
    `UpdatePhysicsSimulation` with per-step force/collision tasks.
  - Flexbody is CPU mesh deformation separate from beam physics:
    `source/main/physics/flex/FlexBody.h:43` `class FlexBody`; `:85`
    `computeFlexbody()` "Updates mesh deformation; works on CPU using local copy of
    vertex data".
- `DOCUMENTED`/`OBSERVED`: physics timestep is fixed (`PHYSICS_DT`) and steps are run in
  multiple iterations inside `UpdatePhysicsSimulation` (`ActorManager.cpp:1254`).
- `HYPOTHESIS` (our interpretation, not a code claim): the RoR break rule is local to
  each beam plus a detacher-group cascade, and fragment separation is implicit: broken
  beams stay in the array as `bm_broken/bm_disabled`, while whole-actor sleep is not a
  per-fragment rigid-body lifecycle. Our prototype therefore adds explicit fragment
  and collision-proxy lifecycle for comparison.

### 2.2 BeamNG.drive (node-beam, closed source, proprietary)

- Product documentation pinned only by access date (no source repository, commit/tag
  unknown): `https://documentation.beamng.com/modding/vehicle/intro_jbeam/` (accessed
  2026-12-24; page header observed "Patch Notes 0.40.2.0").
  - `DOCUMENTED`: "Unlike most games, which use 'RigidBody' physics simulation, BeamNG
    is a 'SoftBody' physics simulator... This is achieved through 'Node and Beam'
    structures... Nodes can be thought of as particles, each node has mass, and can move
    freely in space. Beams..." (JBeam introduction page, accessed 2026-12-24).
- `https://documentation.beamng.com/beamng_tech/architecture/` (accessed 2026-12-24):
  - `DOCUMENTED`: "Physics Calculations: Run at 2000 updates per second, enabling
    real-time soft-body physics, precise collisions and accurate vehicle handling."
- `https://documentation.beamng.com/beamng_tech/deterministic_mode/` (accessed
  2026-12-24):
  - `DOCUMENTED`: deterministic mode bypasses nondeterminism from hardware-related
    computation-time variations; simulation is advanced based on time between frames,
    deterministic mode makes the rate constant.
- `UNKNOWN`: internal beam constitutive law, break/plasticity rules, solver, sleep/wake
  thresholds, collision shape rebuild, and license-incompatible source are not public;
  nothing from BeamNG was reconstructed as fact. License: proprietary/commercial
  (closed source); no code/assets copied.

### 2.3 Teardown (voxel shapes/bodies, closed source, proprietary)

- Official site `https://teardowngame.com/` (accessed 2026-12-24) and official scripting
  API `https://teardowngame.com/modding/api.html`, page title "Teardown scripting API
  (2.3.0)" (accessed 2026-12-24). No public source repository; code closed.
- `DOCUMENTED` API facts (symbols/sections read from the API page, no line numbers in
  HTML; section headings/symbol names):
  - "Shape: A shape is a voxel object and always owned by a body. A single body may
    contain multiple shapes. The transform of shape is expressed in the parent body
    coordinate system."
  - Shape voxel operations listed in API: `GetShapeSize` (returns xsize, ysize, zsize,
    scale; docs text "with default scale it is 0.1 [m]"), `GetShapeVoxelCount`,
    `GetShapeMaterialAtPosition`, `GetShapeMaterialAtIndex`, `CreateShape`, `ClearShape`,
    `ResizeShape`, `CopyShapeContent`, `SetShapeBody`, `SetShapeDensity`,
    `DrawShapeLine`, `DrawShapeBox`, `SetBrush`, `ExtrudeShape`, `TrimShape`, `SplitShape`,
    `MergeShape`, `IsShapeDynamic`/`IsBodyDynamic`, `SetBodyDynamic`,
    `SetBodyActive`, `ApplyBodyImpulse`, `MakeHole`, `Explosion`.
  - Body separation: `Shape` belongs to a `Body`; `SetBodyDynamic`, `IsBodyDynamic`,
    `SetBodyVelocity`, `GetBodyVelocity`, `SetBodyActive`, `ApplyBodyImpulse`,
    `IsBodyJointedToStatic`, `GetBodyJoints` are exposed; `SplitShape`/`MergeShape` and
    `MakeHole`/`Explosion` change voxel content.
- `UNKNOWN`: internal connectivity/fragment algorithm, collision rebuild, sleep/wake
  criteria, and exact stress/fracture mechanics; source closed. License: proprietary,
  EULA; public API docs referenced only, no code/assets copied.

### 2.4 Cortex Command (open source, AGPL-3.0)

- Source pin: `cortex-command-community/Cortex-Command-Community-Project-Source` commit
  `6537c94eb3b0c60c7e93dc3a200cc4b75cecd819` (2024-01-05T01:47:31Z; GitHub API commit
  query; default branch `development`; accessed 2026-12-24). URL:
  `https://github.com/cortex-command-community/Cortex-Command-Community-Project-Source`.
- License (`SOURCE_VERIFIED`): GitHub API `AGPL-3.0`; root `LICENSE` contains "GNU AFFERO
  GENERAL PUBLIC LICENSE Version 3, 19 November 2007"; third-party licenses separately
  under `Licences/` and `external/sources/*` (e.g. SDL2, libpng, zlib-ng, tracy).
- Claims (`SOURCE_VERIFIED` at pinned commit):
  - Atom-based movable collision model: `System/Atom.h:19` `struct HitData`;
    `:37-38` `PreImpulse[2]`, `ResImpulse[2]`; `:41` `ImpulseFactor[2]`;
    `:71` `class Atom : public Serializable`.
  - Collision impulse and terrain penetration: `System/Atom.cpp:404` impulse formula
    `ResImpulse[HITOR] = hitAcc / ((1/mass) + (MIhandle^2 / MomInertia))`;
    `:744` and `:883` `g_SceneMan.TryPenetrate(...)` calls with velocity/mass/sharpness.
  - Terrain/MO collision phases: `Entities/AtomGroup.cpp:476` "SCENE COLLISION
    DETECTION", `:547` "TERRAIN COLLISION RESPONSE", `:699` "APPLY COLLISION RESPONSES";
    `Entities/AtomGroup.h:14` `class AtomGroup` ("A group of Atoms that move and interact
    with the terrain in unison").
  - Pixel/bitmap terrain: `Entities/SLTerrain.cpp:14` `ConcreteClassInfo(SLTerrain,
    SceneLayer, 0)`, `:34` `SLTerrain::Create()`; terrain layer is a bitmap/pixel scene
    layer (destructible via scene terrain operations in `Atom.cpp` `TryPenetrate`).
  - Gibs/fragments as pre-authored objects: `Entities/Gib.h:13` `class Gib : public
    Serializable`; `:58-64` particle preset/count; `:142` `m_GibParticle`.
  - Grid pathfinding on scene: `System/PathFinder.h:76` `class PathFinder : public
    Graph`; `:124` `CalculatePath`; `PathFinder.cpp:51` `Create(nodeDimension)`;
    `:140` `CalculatePath`; `:238` `RecalculateAllCosts` (A* via `micropather`).
- `DOCUMENTED`/`OBSERVED`: terrain destruction is bitmap/pixel based rather than a
  voxel material lattice with mechanical bonds; fragments are spawned from pre-authored
  Gib presets, not computed by splitting an elastic network. Our comparison therefore
  treats Cortex Command as a **reference for pixel/bitmap collision, gib spawning and
  grid connectivity/pathfinding**, not as a bond-mechanics model.

## 3. Project map (read-only, baseline `edf378e7...`)

| Interface | Verified file:line | Relevance / boundary |
|---|---|---|
| Geometry cut (production) | `Game/Source/Game/Runes/SliceRouter.h:25` `TrySlice` | geometric planar cut; separate from SMS bond/continuum model; not modified |
| Geometry cut/continuation | `Game/Source/Game/Runes/SliceRouter.h` (read); `Materials/FractureGC.h:69,90` `FFractureGCPlanarCutResult`, `FractureGCPlanarCut` | fragment halves inherit T/Phase/Charge; mass/volume accounting |
| Runtime GC fracture | `Materials/FractureGC.h:20` `MaxFragmentsPerObject = WorldRules::FragmentCap`; `:140` `FractureGCRuntimeCut`; `:153` `FractureGCProductionFracture`; `:47` `FractureGCEnsureBreakableCollection`; `:52` `FractureGCSpawnFragments` | Chaos GC/connection-graph path; cap 32 (`WorldRulesData.h:44`); not SMS state authority |
| Impact/trigger | `Runes/RunePhysicsComponent.h:449,451` `bAsleep` sleep flag; `:235` `IsAsleep()`; contract notes `RunePhysicsComponent.cpp:1044-1199` impact/closing speed | impact package; production has no structural element strength; `ActiveBodyBudget=350` (`WorldRulesData.h:43`) is runtime budget, not material law |
| Hard material properties | `Materials/MaterialProfile.h` fields (YoungModulus_GPa, ThermalExpansion_1perK, Porosity, TensileStrength_MPa) | catalog-derived properties; SMSS must not hardcode; PROPERTY_SOURCE_SPLIT open (water) |
| Water/SPH (AM) | `Runes/WaterSphCore.h:59,96-108,123` FCore fields/wake-sleep thresholds/events; `Terrain/StTerrainLakeVolume.h:52,53` lake wake; `Runes/RuneShallowWaterSubsystem.h:189` `WakeOnBody` | water owns its grains/volume/ledger; production stepping OFF per NEXT/STATUS; no double authority |
| Sim budget | `World/SimLoadGovernor.h:44` `FrameBudgetMs=33.3`; `:45` `CalmP95Ms=28.f`; `:149,152` budgets | local budget authority; SAR observe-only; not a structural material law |
| Durable storage | WMS contract only (TT5 Copper; no water/structural provider) per `docs/AM-SPH-INTEGRATION-PREFLIGHT-1/GATE-D.md` and `DEPENDENCY-MAP.json` | SMS save/restore must go through future WMS provider; none implemented |
| Visual | ARS render-only, DefaultOff, NoCollision per preflight/GATE-D.md | SMS may only emit read-only invalidation; no collider writes |
| SPF | `SangiusPhysicsFramework` read-only observed head in preflight; no runtime link in Game source | SPF owns laws/admissibility; SMS must not duplicate |
| Existing RD contract candidate | `Game/docs/STRUCTURAL-MATTER-RD-1/STRUCTURAL-MATTER-CONTRACT-CANDIDATE.md` (PROPOSAL ONLY) | SMS state ownership/invariants baseline; no ratified new contract |
| Existing SMS RD reports | `STRUCTURAL-MATTER-RD-{1,2,3}/REPORT.md`, `SMS-RD1-RD2-REMEDIATION-1/REPORT.md` | prior FAIL/PARTIAL preserved; this task does not edit them |

## 4. Special-task principle extraction (with evidence class)

| Principle | Class | Evidence |
|---|---|---|
| Node-beam = point masses + axial beams; bending emerges from topology, not beam rotational DOF | `SOURCE_VERIFIED` (RoR), `DOCUMENTED` (BeamNG) | RoR `SimData.h:304-317`, `ActorForcesEuler.cpp:1211-1465`; BeamNG JBeam intro |
| Local beam update is O(bond) per step; break is a local flag + optional detacher cascade | `SOURCE_VERIFIED` | RoR `ActorForcesEuler.cpp:1211-1465`; `ActorManager.cpp:1248-1309` |
| RoR sleep is per-actor velocity+dwell; wake via recursive activation/AABB | `SOURCE_VERIFIED` | `ActorManager.cpp:844-899`, `676`, `734` |
| Voxel shapes owned by rigid bodies; hole/explosion/split operations edit voxel content | `DOCUMENTED` | Teardown API 2.3.0 (`Shape`, `MakeHole`, `Explosion`, `SplitShape`, `SetBodyDynamic`, `ApplyBodyImpulse`) |
| Pixel/atom terrain and gibs are collision objects, not a restorative elastic continuum | `SOURCE_VERIFIED` | Cortex `System/Atom.cpp:404,744,883`; `Entities/AtomGroup.cpp:476,547,699`; `Entities/Gib.h:13`; `SLTerrain.cpp:14,34` |
| Grid A* connectivity/pathfinding is separate from local physical collision | `SOURCE_VERIFIED` | Cortex `System/PathFinder.h:76,124`; `PathFinder.cpp:51,140,238` |
| Closed engines' internal constitutive/fracture/sleep criteria | `UNKNOWN` | no source; not reconstructed |
