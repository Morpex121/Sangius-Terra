# LAKE-CONTACT-AUDIT

**Audit type:** independent, READ-ONLY code and evidence review
**Repository:** `C:/Users/Hasee/Desktop/projekt/Game`
**HEAD at audit:** `d268c93d6eef6b95ab1912edb1f7b2675d7947a2` (`d268c93d auto: 2026-12-15 17:32:44`)
**Audit date:** 2026-12-15
**Scope:** why solid bodies do not reliably rest on the TerraLab lake bed, what the terrain/lake code actually does, and which parts are proven versus unproven.

No production files were modified, no build or Unreal run was performed, and no git state was changed. The working tree contained unrelated Codex/Qwen activity and untracked `.orch/` and `.qwen/tmp/` material; none of it was touched or inspected beyond the minimum needed to avoid collision.

---

## 0. Label vocabulary

| Label | Meaning in this audit |
|---|---|
| **CONTRACT** | A rule stated in project canon/docs or asserted by an owning gate/test. |
| **IMPLEMENTED** | Present in source at the audited HEAD; read directly, not runtime-tested here. |
| **VERIFIED** | Proven by a named existing test/gate evidence record, or by direct reproducible facts in source/data. Not re-run in this audit unless stated. |
| **FINDING** | A conclusion supported by code and/or historical evidence. |
| **HYPOTHESIS** | Plausible mechanism, not yet isolated by runtime instrumentation. |
| **NOT PROVEN** | No adequate evidence exists; must not be reported as working. |

Historical gate entries are evidence about the past run, not proof that current HEAD passes. Existing green strings were not trusted as substitutes for code inspection.

---

## 1. Contract as it exists today

**IMPLEMENTED / gate contract**

- Terrain is a disk of 861 procedural chunks with three LOD rings: Near `< 96 m`, Mid `< 256 m`, Far beyond. Only **Near** chunks carry collision (`StTerrainLod.cpp:143-145`, `StTerrainWorld.cpp:652-661`, `GEN-2j/GEN-2g` evidence).
- The lab lake comes from `Game/docs/data/world/water.csv`: centre `(0, -260) m`, radius `60 m`, surface `z=0`, bed `z=-6 m`. The single `AStTerrainLakeVolume` actor is tagged `TerraLake` (`StTerrainLabGameMode.cpp` StartPlay → `LoadLakeFromWaterCsv` → `SpawnLakeVolume`).
- In liquid state the lake volume collider is intentionally **non-solid**: `QueryOnly`, overlap on all channels, `Visibility` block only (`StTerrainLakeVolume.cpp:58-67, 215-223`). In frozen/ice state it switches to `BlockAll` (`StTerrainLakeVolume.cpp:215-219`). Thus for liquid water, the **terrain bed is the only solid support** a falling body can rest on.
- `GEN-2m` void insurance only rescues the **pawn**: a pawn more than 20 m below `ZoneHeightM` at its XY is teleported to spawn (`StTerrainLabGameMode.cpp` `StTerrainLabCheckRescue`; `Game.Terrain.LabRescueFromVoid`). There is no corresponding rescue or support for physics props, cut pieces, trees, or dropped cubes.
- `Runes/water-gates.json` records `LAKE-CONTACT-1` as `status: deferred`, `reason: "D7 verify lake bed collision and contact in runtime."` This is the owning gate for the missing proof.
- `Terrain/terrain-gates.json` keeps `TERRA-VIS`, `TERRA-VIS-2`, `W3b`, `TERRA-GROVE-LAKE`, and `PERF-HITCH` **blocked**. `GEN-2m` is pass only for actor presence, wake-on-body, pawn rescue, and targeted lab tests; it does not claim bed support for non-pawn bodies.
- A written CANON sentence that "all non-pawn bodies must rest on the lake bed everywhere" was not located in this audit. Player-facing expectation, `LAKE-CONTACT-1`, and the observed "bodies on bed" screenshot in `SIMLOAD-RHI` create that requirement; `LAKE-CONTACT-PROPOSED-GATE.md` turns it into an explicit proposed acceptance contract.

---

## 2. Terrain collision lifecycle (source facts)

### 2.1 Build

**IMPLEMENTED / VERIFIED by source and `GEN-2g/GEN-2i` evidence**

- `StTerrainWorld.cpp` `BuildWorld()` creates one `UProceduralMeshComponent` per chunk. Ring assignment at default focus `(0,0)` is `Near=25`, `Mid=168`, `Far=668`; only Near receives `bCreateCollision=true` / `QueryAndPhysics` (`StTerrainWorld.cpp:60-80, 161-163`). Visual geometry and collision are the same PMC; there is no separate collision proxy.
- The lake centre is 260 m from the spawn origin, so at spawn **all lake chunks are Mid or Far and have `NoCollision`**. This is directly the historical `TERRA-VIS` failure: a 50 cm simulated cube dropped at `(0, -26000, 200)` fell to `z=-219638`, because the lake was Far/NoCollision and the REST volume has no blocking body (`terrain-gates.json`, `TERRA-VIS` evidence).
- `TERRA-VIS-2` later walked a pawn toward the lake; after focus followed, a sphere sweep over the lake centre hit `StTerrainChunk_-1_-9` at `z=-599.999 cm` (the bed), and the world had 26 collision chunks. That proves bed collision **can** exist once chunks become Near; it does not prove continuous support or settling.

### 2.2 Focus update

**IMPLEMENTED (`StTerrainWorld.cpp:488-633`, `StTerrainLabGameMode.cpp` Tick)**

- GameMode ticks every `0.25 s`, calls `TerrainWorld->UpdateFocus(Pawn->GetActorLocation())`, then `ActivateSpawnGrove`, then `StTerrainLabCheckRescue`.
- `UpdateFocus` calls `EnqueueFocusRebuilds()` and then drains at most `MaxChunkRebuildsPerCall=4` queued chunks per call. Queue includes every changed chunk plus its four cardinal neighbours (seam re-stitch).
- **Critical ordering in `EnqueueFocusRebuilds()`:** for every ring-changed chunk, collision flags switch **immediately, before any mesh is rebuilt**:
  - old Near → new Mid/Far: `SetCollisionEnabled(NoCollision)` immediately;
  - new Near (previously Mid/Far): `SetCollisionEnabled(QueryAndPhysics)`, `ECC_WorldStatic`, block all, immediately — but its PMC still holds the old Mid/Far section built with `bCreateCollision=false`, and its Near mesh/collision is only cooked later when `RebuildChunkAt(Coord)` is drained from the queue (`DrainFocusQueue`, `RebuildChunkAt`, `StTerrainMaterial.cpp ApplyZoneSections`).
- `ApplyZoneSections` calls `ProcMesh.ClearAllMeshSections()` before recreating sections with `bCreateCollision` and `bUseComplexAsSimpleCollision=true` (`StTerrainMaterial.cpp:128-156`). Within one rebuild call this is synchronous, but it means the collision object is destroyed/recreated each time the chunk is rebuilt.
- Budget: queue drain is 4 chunks per `0.25 s` GameMode tick at most (and only while pawn exists). A teleport/run to the lake re-rings many chunks at once; each tick drains four, including seam neighbours. There is therefore a multi-tick window in which newly Near lake chunks have the collision flag set but have not yet produced cooked Near collision geometry. During the same window, previously Near chunks behind the player lose collision immediately.
- In addition, a chunk remains Mid/Far with **no collision at all** whenever the pawn is beyond the 96 m Near radius from it. The lake has radius 60 m; standing on one shore leaves a large part of the lake outside the Near ring, and any thrown/falling body there has no bed collision.

### 2.3 What "collision" on a PMC means here

**IMPLEMENTED (`StTerrainMaterial.cpp` `ApplyZoneSections`, `StTerrainLod` comments)**

- Near chunks use complex-as-simple collision on the procedural mesh (`bUseComplexAsSimpleCollision=true`, `CreateMeshSection(..., bCreateCollision=true)`). Non-Near chunks set `bCreateCollision=false` and `NoCollision`.
- No separate simplified collision mesh or collision-only lake proxy was found in the audited code. The visible procedural terrain is the intended collider.

---

## 3. Lake volume behavior

**IMPLEMENTED / VERIFIED by `GEN-2l/GEN-2m` and `StTerrainLabWaterTests.cpp`**

- One actor with tag `TerraLake`, built from the CSV basin recipe. It owns the REST water volume (`mass 67858403.206 kg` for the CSV lake, double ledger) and an engine-Cylinder collider of radius 6000 cm and depth 600 cm, bounds center `Z=-300 cm`.
- Liquid: collider `QueryOnly`, overlaps all channels so `Tick` can detect entering bodies, blocks `Visibility` for cast traces (`StTerrainLakeVolume.cpp:58-67, 215-223`). It does **not** physically support a body. This is deliberate physical-model behavior, not a bug to "fix" by making the liquid surface solid.
- `Tick` queries overlapping bodies (including a column sweep for bodies inside the basin), calls `WakeLakePatchFromBody` for bodies crossing the wake threshold, and drives splash/VFX counters. Freeze/thaw sync toggles the collider to `BlockAll` when `MaterialState` indicates ice and back to `QueryOnly` when liquid.
- `StTerrainLabWaterTests.cpp` `LabLakeWakesOnBody` spawns a gravity cube at lake centre at `SurfaceZ+250` with initial velocity `(0,0,-800)` and tests that the local patch wakes (512 grains / ledger closure). It does **not** assert the cube's final Z, settling time, or that it stays on the bed. The test fixture creates a synthetic world and does not prove the PIE streaming lifecycle.
- `StTerrainHotLakeContactTests.cpp` places a rock at a lake coordinate and ticks lake thermal contact; it does not assert falling or bed support either.
- `LabRuneTargets` / `LabRuneLake` test thermal and freeze/phase behavior of targets and the lake volume, not a dropped body's resting position.

---

## 4. Historical runtime evidence (read from gate JSON, not re-run)

These are the strongest records found; the original logs referenced under `C:/Temp/ue-runs/` and `Game/Saved/` were not all present/verified in this read-only pass, so cite the gate text as historical evidence, not as a fresh run.

1. **`TERRA-VIS` (blocked)** — cube dropped at lake falls to `z=-219638` because lake is Far/NoCollision and REST volume has no physical body; `WakeOnBody` not triggered. This is a direct consequence of collision being Near-only.
2. **`TERRA-VIS-2` (blocked)** — after focus moves to the lake, sweep over lake centre hits `StTerrainChunk_-1_-9` at `z=-599.999 cm`; 26 collision chunks. It also records a large frame hitch (`p95=125 ms`, engine delta clamp) and states "falls of 125 ms let the pawn tunnel through terrain, no CCD". The screenshot set shows the lake bed painted but no water surface mesh at that time.
3. **`TERRA-GROVE-LAKE` (blocked, 2026-12-12)** — PIE log `C:/Temp/ue-runs/grove-115718.log` (not found on disk during this audit) recorded after a Claw cut `Actor_6 Z390.76->101.51`, `Actor_7 impact fracture`, and **`Actor_8/9 below -1657 cm after 2s. Only spawn terrace physical, wider ISM decorative.`** This is direct historical evidence that cut/fracture pieces near the lake were not supported.
4. **`SIMLOAD-RHI` (blocked, 2026-12-12)** — RHI PIE `L_TerraLab`, RTX 3060 Laptop, GI/reflection off, pawn pinned near lake, 200 simulated 50 cm cubes dropped over the lake. Both valid attempts tracked cubes falling from `Z 450` to `Z -384041.95 cm` and `Z -187712.23 cm` despite bed at `-600 cm`. Lake windows were invalidated by other issues too, but the fall-through is unambiguous for that run. The same entry notes "diagnose bed contact and streaming before remeasure."
5. **`W3b` (blocked)** — RHI proof that the flat water disc is visual-only and liquid volume wake works for a `PhysicsActor` cube; walk frame budget fails (grass ISM cost, fixed later by `PERF-ISM`). Not a bed-proof entry.
6. **`PERF-HITCH` (blocked)** — `Game.Terrain.PerfRebuildCost` measured synchronous PMC collision cook per chunk at `ApplyToProcMesh` avg 0.614 ms / max 0.937 ms (nullrhi), so 4-chunk renewal ≈ 7 ms avg / 12.4 ms worst case. It refuted PMC cooking as the cause of the 125 ms hitch, but confirms per-chunk rebuild ordering/cost and that nullrhi omits render-side upload.
7. **`RENDER-BUDGET` (pass, 2026-12-08)** — RHI PIE with GI and reflections off measured walk p95 27.4 ms, lake 19.8–23.6 ms on the reference 3060 Laptop; VRAM peak 5440 MiB. `SIMLOAD-RHI` later failed p95 and lake contact before the `PERF-ISM` fix; post-`PERF-ISM` RHI remeasure is not in the audited evidence.

**FINDING (evidence gap):** no existing test or gate proves a **non-pawn** body settles on the lake bed at current HEAD. The passing `GEN-2m` tests prove wake/splash and pawn rescue, not bed support. The group's own gate `LAKE-CONTACT-1` remains `deferred`, and the blocked `TERRA-GROVE-LAKE` / `SIMLOAD-RHI` entries contradict any claim that the issue is closed.

---

## 5. Root-cause analysis

### 5.1 Findings (code-level, high confidence)

**FINDING L1 — collision is intentionally absent outside the Near ring.**
Any body at the lake while the pawn is not within ~96 m of that lake chunk finds no terrain collision. At spawn, the entire lake is 260 m away and has zero collision. If a player drops/launches an object toward the lake from outside the Near ring, or walks only partway, the bed is not solid there. This is by design of the LOD collision budget, not a random physics glitch.

**FINDING L2 — collision handoff across ring changes is not overlap-safe.**
`EnqueueFocusRebuilds` sets new ring collision flags immediately and strips old Near collision immediately, while actual Near geometry/collision is only created later when `RebuildChunkAt` drains at ≤4 chunks per 0.25 s. Thus:
- newly Near chunks can be flagged `QueryAndPhysics` before their Near collision mesh exists (old Mid/Far section was created with `bCreateCollision=false` and `bUseComplexAsSimpleCollision` false);
- old Near chunks lose collision before their replacement ring is ready;
- a burst of ring changes (sprint, dash, grapple, teleport, or a hitch skipping updates) creates a queue backlog measured in ticks, not frames.

**FINDING L3 — `ApplyZoneSections` clears then recreates PMC sections.**
Every rebuild destroys all mesh sections (`ClearAllMeshSections`) before recreating them with collision. This is synchronous inside one game-thread call, so it is probably not the dominant multi-frame hole, but it is an additional destruction/recreation point and a risk if physics queries overlap the call. **NOT PROVEN** as a standalone cause.

**FINDING L4 — the only safety net is pawn-only.**
`StTerrainLabCheckRescue` teleports only the pawn when `Z < GroundCm - 2000`. Cut pieces, trees, rocks, dropped cubes, and rubble have no rescue, no sleep/settle check, and Chaos keeps simulating awake bodies with no floor once they pass the bed.

**FINDING L5 — liquid lake collider is correctly non-solid.**
`QueryOnly` + overlap + Foundation/Visibility block is intended: liquid water must not behave like a solid floor. Frozen ice switching to `BlockAll` is the designed solid state. Therefore "add collision to the water surface" would break the physical model and is explicitly rejected as a fix candidate.

### 5.2 Hypotheses (need runtime isolation)

**HYPOTHESIS H1 — the dominant cause of `SIMLOAD-RHI` cube fall-through is the rebuild queue lag after the pawn/pin focus move.** Dropping 200 cubes immediately after moving focus to the lake can occur while many lake chunks are still queued (only 4 rebuilt per 0.25 s tick), so cubes begin falling through flagged-but-not-yet-cooked chunks. A secondary contribution could be the focus pin/harness or a large first frame.

**HYPOTHESIS H2 — long frames (≥125 ms) let fast bodies tunnel through thin terrain collision.** `TERRA-VIS-2` explicitly names pawn tunneling at the 125 ms clamp; Chaos default CCD is off. Even after the queue is drained, a 50 cm cube at fall speed or a Claw piece born with high velocity can cross the complex-as-simple surface in one Chaos step if stepping is coarse. This is not specific to the lake; it applies to all Near terrain and the pawn.

**HYPOTHESIS H3 — `ApplyZoneSections` clear/recreate can produce a visible frame gap if a physics step/query interleaves.** Low confidence in single-threaded game tick, but worth instrumenting rather than assuming.

**NOT PROVEN — exact per-frame chunk collision state during `ApplyZoneSections` and during the 0.25 s tick in a real RHI PIE session.** No runtime probe was attached in this read-only audit. A proposed runtime gate and probe are in `LAKE-CONTACT-PROPOSED-GATE.md`.

---

## 6. Non-solutions explicitly rejected

1. **Do not change the SPH solver** to make it push bodies upward. The SPH/unified-volume model is a research surface with its own gates; bed contact is a terrain-collision and simulation-support contract.
2. **Do not add an invisible collision plane under the lake.** It would be a fake collider unrelated to terrain geometry, would desync from slopes/zone changes, and would hide the streaming defect instead of fixing collision ownership. The real procedural terrain must provide the support.
3. **Do not make the liquid water surface a solid collider.** The liquid volume is deliberately `QueryOnly`/overlap; blocking at the surface would break swimming/wading, cast traces, splash/wake semantics, and freeze/thaw. Only ice (`bFrozen`) is allowed to block.
4. **Do not weaken `LAKE-CONTACT-1` or mark `W3b`/`SIMLOAD-RHI` pass without runtime settling evidence.** Passing wake/splash tests is not bed support.

---

## 7. What is proven vs not proven (summary table)

| Claim | Status | Basis |
|---|---|---|
| Lake chunks at spawn are Mid/Far with NoCollision | **VERIFIED / IMPLEMENTED** | Ring math + `BuildWorld` + `TERRA-VIS` cube `z=-219638` |
| Collision is Near-only (`<96 m`) | **IMPLEMENTED / VERIFIED** | `StTerrainLod.cpp:143-145`, `StTerrainWorld.cpp`; gates `GEN-2j/GEN-2k/GEN-2m` |
| Focus ring flags change before queued rebuild | **IMPLEMENTED / FINDING** | `StTerrainWorld.cpp:538-562`, `DrainFocusQueue` budget 4, `RebuildChunkAt` |
| `ApplyZoneSections` clears/recreates collision | **IMPLEMENTED / FINDING** | `StTerrainMaterial.cpp:128-156` |
| Liquid lake collider is `QueryOnly` overlap; ice `BlockAll` | **IMPLEMENTED / VERIFIED** | `StTerrainLakeVolume.cpp`, `GEN-2l/GEN-2m` |
| Wake/splash works for a dropped body in a test fixture | **VERIFIED (fixture)** | `Game.Terrain.LabLakeWakesOnBody`, `GEN-2m` |
| Pawn is rescued below terrain | **VERIFIED (fixture)** | `Game.Terrain.LabRescueFromVoid`, `GEN-2m` |
| Non-pawn body settles on lake bed in current PIE | **NOT PROVEN / contradicted** | `TERRA-GROVE-LAKE Actor_8/9`, `SIMLOAD-RHI` cubes; `LAKE-CONTACT-1 deferred` |
| Bed sweep exists once a chunk is Near | **VERIFIED (historical)** | `TERRA-VIS-2` hit at `z=-599.999 cm` after focus moves |
| Collision continuous during focus move | **NOT PROVEN / suspect** | queue ordering + `SIMLOAD-RHI` fall-through |
| Long-frame tunneling | **HYPOTHESIS** | `TERRA-VIS-2` note; not isolated |
| Exact state during `ApplyZoneSections` in PIE | **NOT PROVEN** | needs runtime instrumentation |

---

## 8. Evidence pointers (paths)

- `Game/Source/Game/Terrain/StTerrainWorld.cpp` — `BuildWorld`, `UpdateFocus`, `EnqueueFocusRebuilds`, `DrainFocusQueue`, `RebuildChunkAt`, `NumCollisionChunks`, budgets (`MaxChunkRebuildsPerCall=4`, 40 collision chunks, 45000 verts).
- `Game/Source/Game/Terrain/StTerrainLod.cpp` / `.h` — `StTerrainLodNearMaxM=96`, `StTerrainLodMidMaxM=256`, `RingHasCollision(Ring) => Ring==Near`.
- `Game/Source/Game/Terrain/StTerrainMaterial.cpp` — `ApplyZoneSections` clear/create with `bCreateCollision`.
- `Game/Source/Game/Terrain/StTerrainLabGameMode.cpp` — `StartPlay` world/lake/spawn, `Tick` 0.25 s focus/grove/rescue, `StTerrainLabCheckRescue` pawn-only.
- `Game/Source/Game/Terrain/StTerrainLakeVolume.cpp` — liquid `QueryOnly`/overlap/Visibility block, ice `BlockAll`, wake tick.
- `Game/Source/Game/Terrain/StTerrainLabWaterTests.cpp` — `LabLakeActorPresent`, `LabLakeWakesOnBody`, `LabRescueFromVoid`, `LabNoRescueOnGround`; no final-Z settle assert.
- `Game/Source/Game/Terrain/StTerrainHotLakeContactTests.cpp` — hot rock/lake thermal contact only.
- `Game/Source/Game/Terrain/terrain-gates.json` — `TERRA-VIS`, `TERRA-VIS-2`, `TERRA-GROVE-LAKE`, `GEN-2m`, `PERF-HITCH`, `PERF-ISM`, `W3b`.
- `Game/Source/Game/Runes/water-gates.json` — `LAKE-CONTACT-1` deferred, water gates.
- `Game/Source/Game/World/simload-gates.json` — `RENDER-BUDGET`, `SIMLOAD-RHI`, `PERF-ISM`.
- `Game/docs/data/world/water.csv` — lake `(0,-260) r=60 surface 0 bed -6`.
- `Game/docs/AM-03B.md` — notes RHI verification left to `LAKE-CONTACT-1`.
