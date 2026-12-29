# TERRALAB-ACCEPTANCE

**Audit type:** independent READ-ONLY verification protocol design
**HEAD:** `d268c93d6eef6b95ab1912edb1f7b2675d7947a2`
**Date:** 2026-12-15
**Purpose:** define concrete Unreal acceptance scenarios (A–J), a separate performance measurement protocol, and a 30–60 minute human acceptance run that prove whether a person can launch TerraLab and enjoy its developed systemic magic — with honest evidence, no NULL-RHI flag illusions, no trusting green gate strings.

Nothing here was executed in this audit. The protocol is meant for the next production verification session (with UE runs allowed). Every gate update must cite real existing paths, exact command, commit, build log, test log, and decisive line; absent logs must not be cited.

---

## 0. Rules for all acceptance runs

- **RHI, not `-nullrhi`:** visual claims require a rendered frame (RHI) + screenshot with the object in frame. `PIE-CLAW-DIAG` and `AGENTS.md` record that flag-grade visual gates passed under `-nullrhi` while nothing rendered; a flag or `!bHidden` is not visual acceptance.
- **Camera proof first:** before claiming "object invisible/visible", prove the camera is aimed at the target from the live position (`dot(look_dir, normalize(target-cam)) >= 0.99`) and the target is in frame; do not reuse a stale pose.
- **Real-clock frame metric:** measure frame time with real wall clock on the game thread/PIE; `FApp::GetDeltaTime` is clamped to 125 ms and window without focus throttles to 333 ms. Prove window focused/throttle off (record cvar/baseline plateau) before timing.
- **Reference hardware/software:** RTX 3060 Laptop 6144 MiB, driver 621.47 (as in `RENDER-BUDGET`), UE 5.8.4 RHI editor build. Record actual GPU/driver/UE build and whether editor viewport/standalone/PIE.
- **Settings:** GI and reflections off (cel stack, per `AGENTS.md` / `RENDER-BUDGET`; Lumen caused GPU crash on older driver and big cost; do not enable to "make it prettier" during acceptance). Record every non-default cvar touched.
- **30 FPS target:** p95 frame time ≤ 33.3 ms; report p50/p95/max, sample count, scene, sustained window.
- **No production edits in the same session without snapshot:** project `AGENTS.md` requires `tools/ue/snapshot.ps1` before builds/after edits; use `build_ue.ps1 -Tests "Exact.Name+..."` with exact names (wildcard yields NO_TESTS); test names on this project are exact and case-sensitive.
- **ANTI-LOOP:** two failed attempts of the same check ⇒ record both, stop, do not try a third variation in the same session.
- **Labels:** each result is PASS (evidence attached), FAIL (evidence attached), BLOCKED (cannot run; why), or NOT RUN. Never write pass from memory.

---

## 1. Acceptance scenarios A–J (RHI PIE / standalone, human playtest)

Each scenario is sized for one tester session. Record: date/time, commit, launch method, video/screenshots, log path, measured numbers.

### Scenario A — Launch & entry (non-technical path)
**Goal:** a person can get into TerraLab without developer console commands.
**Steps:**
1. Fresh launch of the project (standalone/game target if one exists, or editor PIE if that is the chosen shipping flow).
2. Observe the first level/screen.
3. Determine minimum steps a non-technical player must take to reach `L_TerraLab` and spawn.

**Current expectation at HEAD:** **FAIL/BLOCKED** — default map is `/Game/DemoTemplate/_Core/Lvl_IntroRoom` with `BP_FirstPersonGameMode_C`, not TerraLab; no menu/launcher found. This scenario documents the gap; it becomes pass only after a player-facing entry exists.
**Evidence to capture:** startup screenshot; map/gamemode names from log; list of steps; whether spawn occurs on spawn terrace with HUD visible and grove targets present within ~2 s.

### Scenario B — Spawn, world coherence, movement (walk/sprint/jump)
**Goal:** spawn on solid ground, look around, walk/sprint/jump near the grove and toward the lake; no falling through ground, no unexpected rescue.
**Steps:**
1. In `L_TerraLab` with `StTerrainLabGameMode`, PIE/standalone.
2. At spawn: verify HUD visible, 6 targets visible within ~11 m, ground cover present, no visible holes. Record startup time to first playable frame and initial frame hitches (first 10 s).
3. Move around spawn terrace, sprint 50 m toward lake along the cleared corridor, return; jump repeatedly.
4. Record `RescueCount` (log `below the terrain` occurrences) and final positions.

**Pass criteria:** pawn stays on terrain; no pawn rescue during normal walking/sprinting/jumping on Near chunks; frame stable (>30 fps target separately in §2); no visible missing-terrain holes inside the corridor when standing within 96 m; spawn-to-play time recorded.
**Known risk:** at spawn all lake/land beyond ~96 m is visual-only; long frames can tunnel (see §2/E). Document any occurrence with per-frame data.

### Scenario C — Effective HUD & controls comprehension (first-time player test)
**Goal:** without code knowledge, can a new player discover how to cast, what the sockets/chain/speed/resonance/void mean, and why nothing happens on failure?
**Steps:**
1. Give a fresh tester only the game window. Ask them to "make magic happen on the rock/tree".
2. Observe whether they find `Q`, `Tab`, socket picker, `Backspace`, `Apply`.
3. Ask them afterwards to explain the HUD readouts and what the default 5 sockets do.

**Pass criteria (proposed):** tester performs an accepted cast on a target within 2 minutes unaided; tester can correctly explain why default Q did not use Claw/Gebo (or an updated UX makes it moot); any failed cast gives visible feedback; Socket picker changes are deliberate and understandable.
**At HEAD expected:** **PARTIAL/FAIL** — silent rejection, default Q uses only first 3 sockets, `Apply` disabled when chain empty, Fehu/Isa VFX on non-admitted casts. This scenario measures the gap and verifies fixes.

### Scenario D — Thermal magic on grove targets (Fehu/Isa, area effect, phase/quench)
**Goal:** player can heat, cool, quench, and cause thermal-shock fracture on the spawn targets with clear visual/readout feedback.
**Steps:**
1. Aim at Granite: `Q` (default chain) and Tab-built pure Fehu chain (within 3 runes base or after unlocking 5).
2. Observe: fire VFX, HUD `Target:` temperature/phase change, target visuals (color/glow if designed), cast log `RUNECAST ... effect>0`, chain cleared, resonance increase visible.
3. Aim at Basalt: cold chain; observe cooling/shock/fracture visuals; check Shock/fracture warning.
4. Stand so Granite and another tagged target are within 500 cm; cast at one; verify area retarget effect/log.
5. Optional: cast at empty ground/sky; confirm expected behaviour and whether feedback exists.

**Pass criteria:** visible temperature/state change on target after cast; HUD readout reflects change; target fracture produces visible fragments when threshold crossed; `RUNECAST` log evidence; failure/no-hit/no-effect distinguishable to the player; `effect=0` cast does not secretly spend or clear chain (except documented VFX caveat fixed or clearly explained).
**Evidence:** screenshots before/after, log lines, measured temp delta from HUD/log.

### Scenario E — Chain Builder UX and progression
**Goal:** build chains, preview, cast, learn progression; failures explained.
**Steps:**
1. New PIE session at base resonance 10. Press Tab: menu opens; verify Q is blocked while open.
2. Click a chain grid rune → adds socket rune; observe preview Temperature/Entropy/Void/ThermalShock/Fracture.
3. Press Apply with empty chain → confirm disabled; then build chain and Apply on a target → cast succeeds, menu closes, chain cleared.
4. Apply on no-hit/sky/too-long chain: verify rejection feedback in UI (currently missing — record FAIL if still silent).
5. Select socket, use 7×7 picker to set socket 1 = Claw, cast via Q; verify intended semantics.
6. Cast accepted chains repeatedly; verify `Resonance:` increases by chain length; at 100 verify Cast unlock (max chain 5) and Q includes all 5 sockets; at 200/400 check behavior; measure actual casts to reach 100.
7. Keyboard slot keys 1–5: add 4 runes at base; observe rejection (currently only log warning — record).

**Pass criteria:** preview values match outcome within tolerance; Apply/Close/Clear behave as labelled; rejection visible in UI; progression thresholds reachable and shown; no accidental debug/unsafe behavior (e.g., picker click mutates sockets — either intended and documented in UI or fixed).
**Evidence:** screenshots of menu/preview/readouts at each stage, cast count/resonance values, log.

### Scenario F — Claw cut (SLICE) on Copper, rocks, and Acacia tree
**Goal:** cutting works in live RHI: no huge stall, correct mass ledger, pieces visible and settle on the ground, no fall-through.
**Steps:**
1. Set socket 1 = Claw or build a Claw-lead chain in Tab (≤3 runes at base).
2. Aim at trunk/rock (not foliage; foliage is NoCollision and trace passes through). Cast Claw.
3. Record wall-clock duration of the cut frame(s); note any hitch.
4. Verify visible split pieces, kerf chips, piece transform changes (settling) over 1–3 s, and screenshot with pieces in frame (camera look-at verified).
5. Repeat for Granite/Basalt/Copper and Acacia. Log spawn mass vs router mass and any `below -1657`/fall warnings.
6. **Lake-adjacent cut (after lake fix):** cut a tree/rock near shore into the lake, verify pieces land on bed (ties to scenario G).

**Pass criteria:** no stall > 1 s for a single cut on reference machine; mass conservation within tolerance recorded by ledger; pieces visible and physically settle; zero pieces below terrain; cast accepted once and paid; new session persists result (ties to J).
**Known HEAD status:** BLOCKED by `TERRA-GROVE-LAKE` historical 20.8 s stall, mass mismatch, pieces below −1657 cm. Must be re-run.

### Scenario G — Lake contact, wake/splash, frozen lake
**Goal:** bodies dropped/cast into the liquid lake splash and rest on the real bed near −600 cm; ice freezes/thaws locally without runaway energy; pawn is supported by ice; fluid surface stays non-solid.
**Steps (lake contact, ties to `LAKE-CONTACT-PROPOSED-GATE.md`):**
1. Fresh PIE. Walk from spawn to lake along corridor at normal speed (no teleport/pin that bypasses production focus, unless testing focus explicitly — document).
2. Once at shore and focus settled (wait until queue drained), verify a sweep downward at lake centre hits bed near −600 cm; then drop bodies: use existing available physics props/cut chips (e.g., Claw-cut chips near shore or spawned via dev command only for the test, exactly like `SIMLOAD-RHI` harness, recording it) — drop 20–50 and separately a 200-cube stress batch over 5 s.
3. Record each body's Z over 10 s; count bodies that ever go below −650 cm/−700 cm; count resting near bed; `RescueCount` (pawn).
4. Try cutting/launching bodies into the lake while standing at shore; walk along the whole shore (focus shifts) and repeat; repeat with an injected long frame (or real hitch during walk) and a fast projectile.
5. Verify splash/wake counters/VFX on entry; ledger/DrainSph no mass error; liquid collider does not block walking/swimming/falling through surface; pawn rescue only below terrain.

**Pass criteria:** 0 bodies below −700 cm; bodies settle/rest at bed; no collision hole on lake chunks once pawn within Near range (including during focus approach and a 125 ms frame); `RescueCount == 0`; wake/splash telemetry counted; no ledger mismatch.

**Steps (frozen lake):**
6. At shore/over lake, cast Isa chain onto lake; record `charged` vs injection energy, temperature/phase, frozen region extent, collider state (`BlockAll`), ability to walk on ice, thaw back.
7. Verify local patch freezing is bounded/deterministic per design (not entire lake from one cast, no astronomical energy numbers); check log for `434988`-style anomalies.

**Pass criteria:** bounded local freeze matching energy/ledger expectations; visual ice; pawn/bodies supported on ice; thaw restores liquid overlap; no SPH solver modification used to fake support. **Known HEAD status:** BLOCKED/deferred `LAKE-CONTACT-1`; freeze anomaly in `TERRA-GROVE-LAKE`; `AM-03B` blocked.

### Scenario H — World manifestations: gravity well / star / black hole
**Goal:** a player can cast Gebo/TheOne/Cosmos from base progression (with discoverable steps), see the field, and observe it move loose bodies without crashing or tanking frames.
**Steps:**
1. In Tab, set socket 1 to Gebo, then TheOne, then Cosmos (or build single-rune chain); close, aim at open ground between target cluster, cast.
2. Verify VFX visible (screenshot), lifetime matches config (Gebo 10 s; cosmic `CosmicLife`), radius/strength feel.
3. First cut a tree/rock to create loose pieces (or use existing loose chips) then cast well nearby; verify pieces move toward well; verify static/compound targets behavior is as designed (document).
4. Measure frame time during well with 200 loose bodies (ties §2 load).
5. Verify cast admission/payment on ground (bWorldEffect true), resonance/void change, no duplicate effects.

**Pass criteria:** visible field, correct lifetime/radius scaling with resonance, physically moves intended dynamic bodies, no crash, frame within §2 budget, cast paid once.
**Known status:** code READY; no RHI acceptance evidence found at HEAD.

### Scenario I — Emergent systemic combo (player-authored experiment)
**Goal:** prove the systems interact meaningfully in one sympathetic chain, the "enjoy the developed systemic magic" test.
**Suggested combo (pick 1–2):**
- **Freeze → shatter → well:** heat/cool a tree/rock to fracture or Claw-cut it near spawn; cast Gebo/gravity well to pull the debris; observe chips orbiting/falling into well.
- **Cut → freeze → throw into lake:** cut pieces, freeze them, push/pull with well toward lake; verify pieces splash, sink, rest on bed (after lake fix).
- **Area thermal chain:** position between two targets, cast once, observe both react; combine with lead Claw cut on one and fire on the other.
- **Grove harvest loop:** cut Copper, confirm persistence, restart, cut remaining source, observe resonance growth across runs.

**Pass criteria:** each constituent system visibly works; interactions are deterministic enough to repeat; no crash; frame stays within budget; player can describe what happened causally. Record video/screenshots and timeline.
**Known status:** partially READY for thermal + wells; blocked where cut/lake involved until Stage B/C fixes.

### Scenario J — Session persistence & replay
**Goal:** world remembers changes across a fresh session and the loop still works.
**Steps:**
1. In session 1: cut Copper (or burn/cut a target), wait for save, note zone `TerraLab`.
2. Exit to desktop/stop PIE, restart fresh PIE; walk to grove; verify harness: destroyed target not respawned; cut body restored per policy; flare/visual state as designed.
3. Check logs for warnings (`AM02 grove blocked`, save failures); verify HUD/world still coherent; verify performance isn't degraded by restored bodies.
4. Repeat for a tree target and a thermal-state target if those are claimed persistent.

**Pass criteria:** saved changes restore exactly per contract, no grove spawn block from save errors, no duplicate/invisible bodies affecting physics; evidence log paths.
**Known status:** only Copper `AM-02` recorded; broader persistence NOT PROVEN.

---

## 2. Performance measurement protocol (separate from physics/visual pass)

Frame-pass and physics-pass must be reported **separately**; a physics-correct run with bad p95 is still a perf fail and vice versa.

### Reference setup
- Hardware/software exactly as recorded in `RENDER-BUDGET`: UE 5.8.4 RHI editor build, RTX 3060 Laptop 6144 MiB, driver 621.47; record CPU/RAM/resolution/window mode; record if PIE vs standalone (both if both are shipping paths).
- GI/reflections off (cel stack), default shadow CSM; record all cvar changes (`r.DynamicGlobalIlluminationMethod=0`, `r.ReflectionMethod=0` or project equivalents), screen percentage, VSync, frame cap, editor throttle off (prove no 333 ms unfocused throttle plateau).
- Real wall-clock timing: e.g. per-frame `FPlatformTime::Seconds()` deltas with true `FApp::GetDeltaTime` clamp bypassed where possible, or an external frame-time capture (PresentMon/stat unit wall); record method. Sample at least 300 frames (≥10 s) per phase after warm-up; compute p50/p95/max; discard warm-up explicitly and state it.

### Test scenes (all on `L_TerraLab`, fresh PIE each unless stated)
1. **S1 Spawn idle/grove** — player stands at spawn looking at 6-target grove; 15 s capture after 5 s warm-up.
2. **S2 Walk route** — spawn → lake corridor (260 m) at sprint speed, 30 s capture; includes focus streaming/rebuild frames; separately note worst-frame hitch and which chunk rebuilt.
3. **S3 Lake shore/look** — pinned at lake shore (with verified camera look-at dot ≥0.99), 15 s capture.
4. **S4 Lake contact batch** — 200 × 50 cm physics cubes dropped over 5 s at the lake after focus settled; capture 20 s including settle; record bodies below bed, resting, and frame stats. This doubles as lake physics acceptance evidence (G).
5. **S5 Cast burst** — at grove, perform 10 accepted casts over ~15 s across Fehu/Isa/Claw/wells (order fixed); capture frame stats and log `RUNECAST`.
6. **S6 Cut** — single Claw cut of tree/rock at grove; measure cut-frame time separately (stall check), plus 5 s after.
7. **S7 Well + debris** — gravity well active over 100–200 loose pieces; 15 s capture.
8. **S8 Persistence reload** — after S6/S10, fresh session at grove with restored/destroyed targets; 10 s capture and verify no duplicate bodies.

### Budgets (proposal, aligned with project 30 fps canon)
- Target: **p95 ≤ 33.3 ms** for all S1–S3 and S5–S8; S4/S7 (stress) target **p95 ≤ 33.3 ms** on reference machine, or if stress scenario allowed to exceed, record separately with owner-approved exception and prove S1–S3/S5/S6 pass. Report p50/p95/max and 1% low if available.
- Worst single frame (hitch): record; propose no > 100 ms hitch outside load transitions; any frame ≥ 125 ms must be investigated against tunneling risk (see `TERRA-VIS-2`).
- VRAM peak ≤ ~6 GiB usable with margin (previous peak 5440 MiB); record via `stat memory`/RHI stats.
- Entry time spawn→playable ≤ ~5–10 s (measure, agree threshold with owner).
- Build/test evidence: record build log path, test log path, commit (`d268c93d...` or later), exact commands.

### Reporting table template

| Scene | p50 ms | p95 ms | max ms | Frames | Pass? | Notes (cvars, hitch cause) |
|---|---|---|---|---|---|---|

Plus separate table:

| Physics/visual check | Result | Evidence path/line |
|---|---|---|

---

## 3. 30–60 minute acceptance run script (single tester, RHI)

**0–3 min — Setup:** fresh editor/standalone launch, confirm commit hash, snapshot/dirty state (should be clean), close background apps, attach frame-time capture, ensure window focused, record hardware/cvars. 
**3–5 min — Scenario A (entry):** launch to TerraLab via the intended player path; screenshot startup; time to playable. Log result FAIL if still editor-only.
**5–10 min — Scenario B + S1/S2:** spawn check (targets/HUD); walk/sprint/jump around grove; play S1 idle and start S2 walk to lake while recording; note any hitch/rescue; at lake verify focus settled and S3 look (camera dot proof).
**10–17 min — Scenario D + C (first contact):** as a new player, perform Fehu/Isa casts at Granite and Basalt; capture screenshots/HUD readouts; then deliberately test no-hit, too-long chain, empty Apply, socket picker semantics; record UX issues.
**17–22 min — Scenario E:** Chain Builder preview/cast/progression; unlock resonance 100 and verify 5-socket Q; record cast counts and readouts.
**22–27 min — Scenario H + S7:** cast Gebo, TheOne, Cosmos at grove (single-rune via picker); verify VFX/physics; optional well over cut chips; record frame stats.
**27–35 min — Scenario I (combo):** cut Copper/tree (S6) — record stall/mass/pieces; combine with well; capture video/screenshots. Record exact pass/fail vs known blockers.
**35–45 min — Scenario G + S4 (lake):** at shore, drop batch of cubes (or cut debris); record settle Z, below-threshold count, wake/splash counters, frame stats; attempt Isa freeze on lake and record energy/bounds/collider/ice walk; note anomalies.
**45–50 min — Scenario J (persistence):** note destroyed/cut state, restart fresh PIE, verify restore at grove (S8).
**50–58 min — Scenario F/G lake-adjacent cut:** if time, cut a lake-adjacent source into water and check bed support; otherwise mark NOT RUN.
**58–60 min — Wrap-up:** stop capture, save logs/screenshots to evidence folder, fill result tables, update gates only with real evidence paths; record blockers and any failed checks; if two failures on the same check occurred, stop per ANTI-LOOP and write them down.

**Deliverables from run:** filled scenario result table (A–J: PASS/FAIL/BLOCKED/NOT RUN + evidence), performance table per scene, list of new bugs with severity, gate evidence snippets (commit, exact test names, log paths, decisive line numbers), screenshots index with camera-proof notes.

---

## 4. Evidence hygiene checklist

- [ ] Commit hash recorded (`git rev-parse HEAD`), working tree state noted (Codex/Qwen untracked files excluded from claims).
- [ ] Each PASS has a real existing file path (no placeholder logs like missing `grove-115718.log`).
- [ ] Each visual PASS has screenshot + camera aim proof, RHI (no `-nullrhi`).
- [ ] Each perf PASS has real wall-clock method, p50/p95/max, sample count, scene, and settings.
- [ ] Each physics PASS has position/time series and threshold (bed −600 ± tolerance; never below −650/−700).
- [ ] Gate JSON edits (in future production session) cite exact test names and logs; do not flip `LAKE-CONTACT-1`, `W3b`, `TERRA-GROVE-LAKE`, `SIMLOAD-RHI` to pass without corresponding evidence; do not weaken asserts.
- [ ] No SPH solver modification, no invisible lake-bottom plane, no solid liquid water surface.
