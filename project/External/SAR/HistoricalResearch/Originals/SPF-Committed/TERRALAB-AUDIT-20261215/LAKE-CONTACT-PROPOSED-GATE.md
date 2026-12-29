# LAKE-CONTACT-PROPOSED-GATE

**Status:** PROPOSAL ONLY — nothing in this document was applied, compiled, or run.
**Parent audit:** `LAKE-CONTACT-AUDIT.md` (same directory).
**Target gate:** `LAKE-CONTACT-1` in `Game/Source/Game/Runes/water-gates.json` (currently `deferred`, reason `D7 verify lake bed collision and contact in runtime.`).
**Scope constraint:** no SPH solver change, no invisible lake-bottom plane, no solid liquid-water surface. The terrain bed (real Near PMC collision) stays the only support for liquid-lake bodies; frozen ice remains the intended `BlockAll` state.

---

## 1. Proposed acceptance contract (to be ratified before coding)

**CONTRACT-LAKE-BED-1**

1. While the player is within the **Near ring** (`<96 m`) of a lake chunk, that chunk's real procedural terrain mesh must have working complex-as-simple collision on every physics tick, including the frame when focus moves, during queued rebuilds, and after a long frame.
2. A solid body released above the lake at ordinary player speeds (drop or cast, initial downward speed up to 8 m/s, cube size 50 cm) must be stopped by the real terrain bed near `z = -600 cm` at lake centre, not pass through to the void. It should settle/rest at the bed (or sleep) within a bounded time (proposal: ≤3 s after first bed contact in 30 fps stepping; Z stays within ±10 cm of the settled bed contact point for 1 s).
3. The same must hold while the pawn approaches the lake on foot at 700 cm/s and while focus changes (including a 1-frame hitch of ≥125 ms in a scripted test) — no frame may contain a collision hole on a lake chunk that the pawn has entered Near range for.
4. Outside the Near ring the world may remain visual-only for collision budget reasons, **provided** the player cannot observe/launch a supported body into an unsupported lake chunk without a defined policy. Proposed policy for acceptance: any body whose simulated footprint enters the lake volume while the pawn is at the shore must either (a) have its chunk promoted to a collision ring, or (b) freeze/despawn with explicit logging so it does not silently fall forever. (b) is not a substitute for (1)-(3) inside Near.
5. `WakeOnBody` / splash / ledger behavior stays as verified by `GEN-2m`: waking is a field response, not support; no mass is invented.
6. Frozen lake (`bFrozen`) keeps `BlockAll` collider behavior; thaw restores `QueryOnly` overlap.
7. Pawn rescue remains an emergency net, not the test for bed support: a successful lake-bed run must show `RescueCount == 0`.

Non-goals: SPH particle dynamics, making the lake liquid surface solid, changing `water.csv`, changing lake visuals, editing `LAKE-CONTACT-1` status without runtime evidence.

---

## 2. Diagnostic first (must run before any fix)

Because the exact hole timing is **NOT PROVEN** (see audit §5.2), the first deliverable is instrumentation, not a speculative rewrite.

### Probe P1 — per-chunk collision state trace (runtime, RHI PIE + automation where possible)

Add a temporary optional log/probe (behind an `#if WITH_DEV_AUTOMATION_TESTS` or console-gated path, removed before acceptance or retained as read-only telemetry) that records per focus update:

- `tick`, `focus`, changed chunk count, queue depth before/after `DrainFocusQueue`;
- for each chunk inside lake footprint (chunk coords whose 32 m bounds intersect circle centre `(0,-26000 cm)`, r=6000 cm):
  - ring, `bCreateCollision` / `SetCollisionEnabled`, `GetBodySetup()` collision geometry presence, `GetNumSections()`, vertex count, whether last rebuild used collision;
  - world sweep at `(lake centre, z=+200→-900 cm)` on `ECC_Visibility`/physics channel returning hit/no-hit and hit Z;
  - count of bodies tracked in lake with `Z < -650 cm`.

Expected probe output: on the failing run, at least one tick must show `ring == Near && collision flag == QueryAndPhysics && (no cooked collision geometry || sweep misses)` or `ring != Near` for chunks containing the dropped body while the pawn is near the lake. If that never occurs, H1 is refuted and H2/H3 (tunneling) become primary.

### Probe P2 — deterministic automation reproductions

Candidate tests (names proposed; must be added only in the production session that owns the gate, not applied by this audit):

1. **`Game.Terrain.LakeBedSettlesBody`**
   - Create lab game world via `AStTerrainLabGameMode`, spawn pawn at lake centre (or walk/teleport using production `UpdateFocus` path), pump frames until queue drains.
   - Spawn a 50 cm cube at lake centre `z=SurfaceZ+250` with `SimulatePhysics=true`, `PhysicsLinearVelocity=(0,0,-800)`, collision QueryAndPhysics/BlockAll.
   - Tick 120+ frames with `++GFrameCounter` before each `World->Tick` (and physics scene setup as in existing fixtures).
   - Assert: cube has hit/come to rest with Z in `[-610, -540] cm` (bed `-600`, resting contact tolerance), never went below `-650 cm`, `|velocity.Z| < 10 cm/s` over last 30 frames, not hidden.
   - This is the core missing assertion; existing `LabLakeWakesOnBody` does not check final position.

2. **`Game.Terrain.LakeBedSupportsBodyDuringFocusApproach`**
   - Start pawn at spawn `(0,0,200)`. Drop a cube at lake centre (or place it at bed + small drop) and move the pawn toward the lake via `SetActorLocation` at 700 cm/s in fixed dt (e.g. 1/30 s) while pumping `AStTerrainLabGameMode::Tick` / `UpdateFocus` so production focus streaming runs.
   - Every tick record the bed sweep at lake centre and cube Z. Assert: cube never loses support after first bed contact; `Z >= -650 cm`; no more than a bounded number of consecutive misses in sweep after the pawn enters the lake Near region; `RescueCount` unchanged if pawn enters water.
   - Caveat: existing `Lab*` tests construct worlds without full RHI; if streaming tests are flaky under fixture, split the deterministic queue-order assertion from the real PIE runtime gate.

3. **`Game.Terrain.FocusRingHandoffNoCollisionGap`**
   - Place a body resting on a chunk at the Near/Mid boundary; move focus across the boundary so the chunk changes Near→Mid and another changes Mid→Near.
   - Assert invariant at every tick (before and after rebuild): no chunk that contains a currently simulated body and is within the pawn's Near radius has `NoCollision`; if new Near collision cannot be guaranteed immediately, old collision must remain until replacement collision is cooked (see §3).
   - Assert queue drains and collision chunk count never exceeds the 40/45000 budget.

4. **`Game.Terrain.LakeBedSurvivesLongFrame`**
   - Repeat test 1 with one injected frame Δt ≥ 125 ms (or a scripted multi-step skip) and a body falling at ~8 m/s.
   - Assert no tunnel below `-650 cm`. This will likely fail on current code if Chaos CCD/step size is inadequate; keep it as a separate gate from streaming so the fix can be scoped.

5. **`Game.Terrain.LakeContactRuntimeRHI`** (RHI PIE manual/automation, extends `SIMLOAD-RHI` lake phase)
   - 30 s at lake: 200 × 50 cm physics cubes dropped over 5 s, camera/look-at verified with dot ≥0.99 from live pawn/camera, no pins that bypass production focus.
   - Metrics: count of cubes below `-700 cm` (must be 0); count of cubes resting within bed tolerance; pawn `RescueCount`; per-frame real-clock p50/p95/max; VRAM peak; log has zero `below the terrain` warnings; screenshot showing bodies on bed through water surface if water disc is present.
   - Keep performance criterion separate (§5) so a physics pass is not confused with a frame-budget pass.

### Gate decision rule

`LAKE-CONTACT-1` may move from `deferred` to pass only when:
- Probe P1 shows no collision hole for lake chunks in Near range during the tested approach, **and**
- tests 1–3 pass (and test 4 either passes or is explicitly recorded as a separate blocked tunneling gate), **and**
- test 5 passes in RHI PIE with `0` bodies below `-700 cm` and exact evidence paths/line numbers recorded.

Two failed attempts of the same check ⇒ stop and record both attempts per project `ANTI-LOOP` rule; do not iterate a third variation in one session.

---

## 3. Candidate fix directions (not applied; choose after P1)

These are options to evaluate in a future production session, in order of contract fit. None touches SPH or fakes water collision.

### Option A (preferred if P1 confirms rebuild-ordering hole): collision-safe ring handoff

Goal: never expose a window where a chunk that is Near (or about to serve a simulated body) has flag-collision but no cooked collision geometry, and never strip old collision before replacement is ready.

Candidate changes in `Terrain/StTerrainWorld.cpp` (proposal, not a patch):

1. In `EnqueueFocusRebuilds`, stop switching collision flags for ring-changed chunks immediately for the **new Near** direction. Instead:
   - for Near→Mid/Far: keep existing collision until the queued Mid/Far rebuild has completed (`RebuildChunkAt` sets `NoCollision` after `ApplyChunkMesh` with `bCollision=false`), or until a safe delayed release;
   - for Mid/Far→Near: build/cook the Near mesh+collision first (or in the same call) before reporting collision active; do not set `QueryAndPhysics` on an old collisionless section as if valid.
   - Budget interaction: this temporarily increases collision chunk count above the 40 chunk budget if many chunks change at once. To respect the any-moment 45000 verts / 40 collision chunks budget, prefer a **prebuilt collision swap**: queue Near rebuilds with priority (chunks whose bounds intersect the lake and/or body locations first), drain at least the changed collision chunks in the same `UpdateFocus` call (or raise per-call budget for collision essential chunks while shrinking worker set), and only strip the old ring after the new one is in place. If the budget truly forbids overlap, add an explicit short-lived collision proxy derived from the **same** terrain chunk mesh (not a fake plane) — but only if Option A ordering cannot satisfy budget; that proxy must be validated against bed Z by the same tests.
2. In `ApplyZoneSections` (`StTerrainMaterial.cpp`), evaluate whether `ClearAllMeshSections` + recreate can be replaced with in-place section update or a double-buffer swap so collision is never absent during rebuild. Verify PMC API support; if not possible, ensure the chunk is considered "not yet collision-ready" until the call completes, and never release old collision before it.
3. Make collision readiness explicit: track per-chunk `bCollisionCooked`/last collision mesh generation; make `NumCollisionChunks` and the budget log count only actually cooked collision; never log a ring as collision-ready when only the flag changed.

Potential risk: more memory/complexity; must keep `GEN-2j/GEN-2k` determinism hashes and budgets green (world hash, chunk hash, vertex budget 45000, collision chunk limit 40). If Option A requires exceeding 40 collision chunks during handoff, the design owner must approve the budget change; do not silently violate the budget.

### Option B (if P1 shows player only sees lake from within Near, but queue lag is main): prioritize essential chunks

In `DrainFocusQueue`, sort by importance:
1. chunks intersecting the lake volume footprint or containing awake simulated bodies near the focus;
2. chunks within Near ring closest to focus;
3. seam neighbours;
4. rest.
Raise `MaxChunkRebuildsPerCall` only if measured cost (`PerfRebuildCost` max ~0.94 ms/chunk collision cook + mesh ~2.15 ms) stays within frame headroom; otherwise keep 4 and combine with Option A's delayed collision release so a 2–4 tick drain is invisible. Also ensure `UpdateFocus` drains at least once on the same call as the focus move for newly Near essential chunks.

### Option C (if test 4 shows tunneling): physics step / CCD for fast bodies near terrain

Do not change SPH. Options to test in isolation:
- enable CCD on falling/cut bodies or use `SetUseCCD(true)` / continuous collision for fast small pieces;
- substep/increase solver iterations for large dt or clamp physics dt on hitches;
- ensure pawn movement sweeps/doesn't rely on rescue only.
This is a separate gate from lake streaming; keep it independent so a tuning change is not credited as fixing bed collision.

### Option D (outside-Near policy): active-body collision ring promotion

When a simulated body or cast is near the lake while the pawn is at shore but some lake chunks are Mid/Far, promote the needed chunk(s) to Near collision (prioritized) until bodies settle/sleep, then release. This avoids "invisible plane" and keeps real terrain as collider. It couples focus LOD to simulation locality; measure cost and budget before adopting.

### Explicitly rejected

- Solidifying liquid lake surface (`BlockAll` on liquid) — breaks water model.
- Invisible flat plane under lake — fake collider, hides streaming bug.
- SPH changes to lift bodies — wrong layer and out of scope.
- Only moving `LAKE-CONTACT-1` to pass because `LabLakeWakesOnBody` is green — violates evidence rule.

---

## 4. Suggested minimal code touch list (future session, not applied)

Only after P1 confirms the mechanism:

- `Game/Source/Game/Terrain/StTerrainWorld.cpp`: `EnqueueFocusRebuilds`, `DrainFocusQueue`, `RebuildChunkAt`, `NumCollisionChunks` — collision handoff ordering/readiness/priority.
- `Game/Source/Game/Terrain/StTerrainMaterial.cpp`: `ApplyZoneSections` — clear/recreate window if in-place swap is feasible.
- `Game/Source/Game/Terrain/StTerrainLabWaterTests.cpp` or new `StTerrainLakeContactTests.cpp`: bed-settle and focus-handoff automation tests (use `LoadObject`, no `FObjectFinder`; test fixture with `++GFrameCounter` before `World->Tick`; squat world fixture as existing terrain tests).
- `Game/Source/Game/Terrain/StTerrainLabGameMode.cpp` — only if an outside-Near active-body policy is chosen; pawn rescue stays unchanged.
- `Game/Source/Game/Terrain/terrain-gates.json` / `Game/Source/Game/Runes/water-gates.json` — update only with exact test names, log paths, and line/evidence after runtime proof. Do not touch `RuneMatrix.cpp` pairs/triples or `RuneFieldChaos`; no SPH solver edits.

No file in the production repository was touched by this proposal.

---

## 5. Acceptance criteria for this gate (hand-off checklist)

- [ ] `LAKE-CONTACT-1` unblocked by owner decision if new tests/code go to production.
- [ ] P1 probe recorded: no `Near + flag-on + no cooked collision` window for lake chunks during approach; queue depth/lake chunk list attached to evidence.
- [ ] `Game.Terrain.LakeBedSettlesBody` passes: cube rests at `-600 ± 10 cm`, never `< -650 cm`, `RescueCount == 0`.
- [ ] `Game.Terrain.LakeBedSupportsBodyDuringFocusApproach` passes with continuous bed sweep after pawn enters Near; no body below bed tolerance.
- [ ] `Game.Terrain.FocusRingHandoffNoCollisionGap` passes; budgets `<=40` collision chunks, `<=45000` verts; hashes/determinism untouched.
- [ ] Long-frame test either passes or remains a separately documented blocked tunneling gate with its own evidence.
- [ ] RHI PIE lake run on reference machine (RTX 3060 Laptop, GI/reflection off, throttle off): 200 cubes, 0 below `-700 cm`, screenshot with verified camera look-at dot, log paths.
- [ ] Frame performance measured as its own protocol (`TERRALAB-ACCEPTANCE.md`); do not claim performance pass from physics-only run.
- [ ] Evidence fields contain real existing paths, exact test names, commit hash, build log, test log, and decisive line. If a log is absent, do not cite it.
