# TERRALAB-PLAYABILITY-MATRIX

**Audit type:** independent READ-ONLY assessment
**HEAD:** `d268c93d6eef6b95ab1912edb1f7b2675d7947a2`
**Date:** 2026-12-15
**Scoring target:** "A person can launch TerraLab, interact with its world without technical commands, and enjoy the developed systemic magic."

Legend for **Status**:
- **PLAYABLE (verified)** — implemented and sufficient runtime/evidence exists to expect a player can do it now; residual polish noted.
- **PLAYABLE (code-only / needs playtest)** — implemented in source, no RHI acceptance evidence in this audit; may work but not confirmed.
- **PARTIAL** — some path works, but a significant gap or discoverability/UX issue blocks a normal player loop.
- **BLOCKED** — missing capability or known contradictory runtime evidence; cannot claim playable.
- **DEV-ONLY** — exists only as fixture/test/debug affordance, not a player feature.
- **NOT FOUND** — no implementation located.

Evidence labels follow `LAKE-CONTACT-AUDIT.md` (CONTRACT/IMPLEMENTED/VERIFIED/FINDING/HYPOTHESIS/NOT PROVEN). Gate statuses were not accepted as proof without code/context.

---

## 1. Capability matrix

| # | Capability / loop | Status | What exists (IMPLEMENTED/VERIFIED) | What blocks / gap (FINDING / NOT PROVEN) | Evidence |
|---|---|---|---|---|---|
| 1 | Launch TerraLab as a normal player without technical commands | **BLOCKED** | `L_TerraLab.umap` exists with `StTerrainLabGameMode` override; editor PIE works | Project default map is `Lvl_IntroRoom` + `BP_FirstPersonGameMode`; no menu/launcher/level select found; user must open `L_TerraLab` in editor (or tech launches map) | `DefaultEngine.ini`; `L_TerraLab.umap`; `TERRA-VIS` note on map override |
| 2 | Spawn in a coherent world on ground, with target grove present | **PLAYABLE (verified fixture+historical PIE)** | `StartPlay` builds 861 chunks, spawns lake actor, possesses `ATestRoomPlayerCharacter` at spawn `(0,0,200)`; grove activates within 1500 cm XY and spawns 6 targets + visual ISM | Wider terrain physical only Near; ISM decorative NoCollision (by design); owner visual acceptance for cover pending (`GROVE-UNDERGROWTH`) | `StTerrainLabGameMode.cpp`, `StTerrainLabTargets.cpp`, `terrain-gates.json` `GEN-2i/GEN-2m/GROVE-UNDERGROWTH` |
| 3 | Move/look/jump/sprint around spawn and to lake | **PLAYABLE (code-only / needs playtest)** | Enhanced Input move/look/mouse-look/jump; Shift sprint; runtime bindings; PIE walks at 700 cm/s recorded | Some PIE walks pin Z due to tunneling/rescue; long frames (≥125 ms) can let pawn tunnel; `RescueCount` historical 103 in a pinned harness | `PlayerCharacter.cpp`; `TERRA-VIS-2`; `SIMLOAD-RHI`; `StTerrainLabGameMode.cpp` rescue |
| 4 | Traversal tools: grapple (C), dash (V / double Shift) | **PLAYABLE (code-only / needs playtest)** | `URuneParkourComponent`; C attach/release, V resonance-scaled dash, double-Shift fixed dash, SprintSpeed; grapple presumably trace-based | No dedicated TerraLab RHI acceptance evidence found in audited gates; relying on terrain collision which has near-ring/streaming gaps; no test of C/V in TerraLab found | `PlayerCharacter.cpp`; `RuneParkour.*`; `AGENTS.md` |
| 5 | Aim with crosshair and hit targets/world | **PLAYABLE (code-only / needs playtest)** | Camera `ECC_Visibility` sphere sweep r=60 cm along `TraceDistance`, forgiving aim (LOG-44 fix); HUD target readout shows material/phase/temp/fire | Hitting inert ground gives no effect (expected); no-hit silent; cast world pre-pass Fehu/Isa VFX can play on non-admitted casts | `RuneCasterComponent.cpp:418-456`, `RuneTestWidget.cpp` `RefreshTargetReadout` |
| 6 | Quick-cast with `Q` / HUD Cast | **PARTIAL** | Empty pending chain auto-builds socket runes up to resonance max; defaults Fehu/Isa/Raidho/Claw/Gebo; produces world/thermal/cut effects; clears chain on success; logs `RUNECAST` | **FINDING Q1:** at base resonance 10, quick-cast uses only first 3 sockets → default Claw/Gebo are excluded from empty-chain Q until resonance reaches 100 (≈30 accepted 3-rune casts); **FINDING Q2:** Fehu/Isa VFX can show even when `bCast=false`; **FINDING Q3:** no-hit/too-long rejection is silent (log only) | `RuneCasterComponent.cpp:334-611`; `RuneLoadoutComponent.cpp:58-69`; `RuneCastSpeed.h:112-178`; `WorldRulesData.h:18-25` |
| 7 | Use all held rune sockets meaningfully from the start | **PARTIAL** | Socket picker in Tab menu installs any rune incl. Claw/Gebo/TheOne/Cosmos into any of 5 sockets (`SetSlotRune`); HUD has per-slot cycle buttons; chain grid can add slots 3/4 into pending chain up to length cap | Requires player to open Tab, understand socket selection + picker, and realize quick-cast respects socket order and max length 3; default socket 4/5 appear inert with Q; no onboarding text for this | `ChainBuilderWidget.cpp:344-442`; `RuneTestWidget.cpp` `SlotStep`; `RuneLoadoutComponent.cpp:120-147` |
| 8 | Build a custom chain in Tab menu with preview | **PARTIAL** | Tab always opens (LOG-44 gate removed); 5 chain buttons, 5 sockets, 7×7 picker, preview Temperature/Entropy/Void/ThermalShock/Fracture, Apply/Clear/Close, GameAndUI focus, Tab closes | Apply disabled when pending chain empty; Apply only casts pending chain; failure keeps menu open with no visible reason; chain length capped by resonance (3 at base); pending chain rolling buffer size 5, so trying to add more shifts oldest; preview fracture is hardcoded Stone threshold 50; HUD Spawn Dummy debug remains visible | `ChainBuilderWidget.cpp:299-442`; `RuneLoadoutComponent.cpp:27-69`; `ChainBuilderWidget.h:34` |
| 9 | Understand HUD readouts | **PARTIAL** | HUD shows sockets, chain tray, Shock warning, Resonance/Magic/Void/HP/Speed/School/Target readout, clear/socket controls | `Speed: None` when chain empty even though quick-cast would be Impulse on sockets; Resonance is raw channel not available/held; cast failure reasons not shown; debug buttons not hidden; labels partly internal enum names (e.g., `TheOne`, `RuneId` names) | `RuneTestWidget.cpp:640-790`; `RuneCastSpeed.h` |
| 10 | Thermal magic on grove targets (Fehu heat, Isa cold, phase/quench, thermal shock fracture, area retarget) | **PLAYABLE (fixture) / NEEDS RHI ACCEPTANCE** | `RunePhysicsComponent::ApplyCast` + `ApplyThermalShock` + enthalpy; `ApplyWorldThermalEffects` retargets tagged targets within 500 cm (max 16); `LabRuneTargets` fixture: 6 SLICE sources, star field 293→320.34–338.39 K, Fehu 371.16–443.95 K; `LabThermalArea`, `HotLakeContact`, `ChipQuench` gates pass | Fixture green ≠ RHI player visual acceptance; `PIE-CLAW-DIAG` says flag/NullRHI visual gates can pass with nothing rendered; thermal fracture/visual on live grove not owner-accepted; HUD target readout refresh cadence not measured | `RunePhysicsComponent.cpp`; `RuneCasterComponent.cpp:266-331`; `StTerrainLabTargetsTests.cpp`; `terrain-gates.json` `TERRA-THERMAL-CHAIN`, `LAB-THERMAL-AREA`, `LOCAL-LAKE-ICE` |
| 11 | Cut trees / rocks with Claw lead (SLICE path) | **BLOCKED / PARTIAL** | `RuneCutMapping::IsCutRune` + `UnivFractCutTarget` → `SliceRouter::TrySlice` for compound/PMC targets; grove targets are compound pieces/procedural trees; fixture `LabRuneTargets` simulates 6 SLICE sources; `CLAW-LINEAGE`/`SliceMineralContinuation` evidence exists | Historical `TERRA-GROVE-LAKE` PIE Claw cut: 20.844 s stall, spawn 1408.768 vs router 1287.477 kg, cut pieces `Actor_6` moved, `Actor_7` impact-fractured, `Actor_8/9 below -1657 cm after 2s`; `PIE-CLAW-DIAG` runtime GC pieces not rendered/moved in PIE (though current cut decision is SLICE, RHI visual acceptance of cut pieces still missing); no clean RHI acceptance run at HEAD | `RuneCasterComponent.cpp:541-551`; `SliceRouter`; `terrain-gates.json` `TERRA-GROVE-LAKE`, `CLAW-LINEAGE`; `docs/PIE-CLAW-DIAG-20261130.md`; `AGENTS.md` |
| 12 | World manifestations: Gebo gravity well, TheOne star, Cosmos black hole | **PLAYABLE (code-only / needs playtest)** | `CastAtCursor` pre-pass `AGravityWellActor::SpawnWell` with aura/star/black-hole params; cosmic radius/lifetime scale with `sqrt` resonance; world effect counts toward cast admission; HUD target/School shows state; fixture `LabRuneTargets` uses star well 1800 radius | VFX assets resolved from `/Game/Free_Spells/VFX_Niagara/...`; RHI visuals not acceptance-tested in audited evidence; well physics effects on terrain/targets need live check; cast is admitted via `bWorldEffect` even if target not rune-physics (good), but spent only when `bCast`; resonance scaling may be unintuitive | `RuneCasterComponent.cpp:479-527`; `StTerrainLabTargetsTests.cpp:147`; `GravityWellActor` |
| 13 | Resonance progression / Void economy as designed | **PARTIAL / SPEC DIVERGENCE** | `CurrentChannel` base 10, +1/rune per accepted cast, never depletes; Void +VoidGainPerCast per cast plus slower-speed extra, decays 1 s timer; thresholds unlock chain lengths (100/200/400); Knowledge refund +5 | Header/comments stale vs implementation; Ritual `bZeroesResonance` no-op; rune burn not implemented; insufficient channel never blocks; player cannot "fail" by depleting resonance; HUD doesn't show next threshold/unlocks; feels like grind to 100 to unlock all 5 quick-cast sockets | `ResonanceComponent.cpp`; header comments; `WorldRulesData.h` |
| 14 | Freeze/thaw lake with Isa (magic on water) | **BLOCKED / NOT PROVEN for stable play** | `AStTerrainLakeVolume` carries Water `MaterialState` body; local freeze/thaw ledger tested (`LabRuneLake` 32→0→33 grains mass closure <1e-6 kg; `LabLakeIceEnergy`; `LOCAL-LAKE-ICE` pass; ice collider `BlockAll`); world thermal pass hits actors tagged `RuneWorldThermalTarget` within 500 cm | Historical `TERRA-GROVE-LAKE` log: charged 434988 J vs injection -30067199574016 J; entire lake freezes (anomaly) — blocker; `AM-03B` blocked; production SPH/water state work pending (`PENDING-PROGRESS-1`, `SPH-PRESSURE-FORM-1` pending acceptance); whether a normal player cast can apply Isa heat to the lake volume tagged/thermal path is not proven in current PIE | `StTerrainLabTargetsTests.cpp` `LabRuneLake`; `terrain-gates.json` `LOCAL-LAKE-ICE`, `LAGOON-CONTACT`, `TERRA-GROVE-LAKE`; `water-gates.json` `AM-03B`; `AM-03B.md` |
| 15 | Throw/cut/drop bodies into lake and have them settle on bed | **BLOCKED** | Lake actor exists, wake/splash fixture works (`LabLakeWakesOnBody`: 512 grains, ledger closure); bed sweep exists when chunk Near (`TERRA-VIS-2` hit `-599.999 cm`); terrain PMC collision is intended support | **Core failure:** lake chunks at spawn Mid/Far NoCollision; focus handoff strips old collision and flags new Near before queued rebuild (4 chunks/0.25 s); `ApplyZoneSections` clears/recreates sections; `SIMLOAD-RHI` 200 cubes fell to -384 km / -187 km; `TERRA-GROVE-LAKE` cut pieces below -1657 cm in 2 s; `LAKE-CONTACT-1` deferred; no non-pawn rescue; only pawn rescue | `LAKE-CONTACT-AUDIT.md`; `StTerrainWorld.cpp`; `StTerrainMaterial.cpp`; `terrain-gates.json` `TERRA-VIS`, `TERRA-VIS-2`, `TERRA-GROVE-LAKE`, `GEN-2m`; `simload-gates.json` `SIMLOAD-RHI`; `water-gates.json` `LAKE-CONTACT-1` |
| 16 | Lake water surface visuals and splash feedback | **PARTIAL** | Flat water cylinder visual with `M_Lake` MID; `W3b` RHI shots show cyan cel-banded lake + shore rim; wake/splash VFX counters (`GetVfxStats`, `ConsumeVfxEvents`) implemented; `SHORE-EDGE` gate pass for visual disc trimming | `WATER-3a`: Niagara VFX feed is counters only; W3b shots show **no droplets** (Niagara splash/ripple absent); `W3b` blocked for walk frame budget; lava molten look only via MID; water surface disc in SIMLOAD-RHI was a test aid not map content | `StTerrainLakeVolume.cpp`; `terrain-gates.json` `SHORE-EDGE`, `W3b`; `water-gates.json` `WATER-3a`; `AGENTS.md` |
| 17 | Persistent world changes (cut/burn sources stay gone; Copper persists) | **PARTIAL** | `StTerrainLabTargets` resolves zone `TerraLab`, restores zone state, skips destroyed target IDs, restores saved bodies via `ZoneBodyRestore::ApplySavedBodies`; `AM-02` Copper persistence accepted in `world-gates.json` | Broad acceptance of tree/burn/cut persistence not re-verified in this audit; `TerraSaveVisual` is `WITH_DEV_AUTOMATION_TESTS`; if a cut body restores inconsistently or save fails, loader logs Warning and blocks grove spawn (no player UI) | `StTerrainLabTargets.cpp`; `world-gates.json` `AM-02`; `ZoneStateSubsystem` |
| 18 | Frame rate / performance on reference laptop | **PARTIAL / BLOCKED for combined scenario** | `RENDER-BUDGET` pass (RTX 3060 Laptop, UE 5.8.4 RHI, GI+reflection off): walk p95 27.4 ms, lake 19.8–23.6 ms, VRAM peak 5440 MiB; `PERF-ISM` fixed huge ISM rebuild cost (nullrhi evidence) | `W3b` walk p95 failed before `PERF-ISM`; `SIMLOAD-RHI` failed p95 and lake contact; no post-`PERF-ISM` + post-lake-fix RHI walk/lake/200-cube run found at HEAD; editor background throttle gives 333 ms plateau (must prove throttle off); Lumen GI/reflections excluded; GPU crash with Lumen on driver 616.92 (TDR), driver 621.47 survives but 3–20 fps | `simload-gates.json` `RENDER-BUDGET`, `SIMLOAD-RHI`, `PERF-ISM`; `terrain-gates.json` `W3b`, `TERRA-VIS-2`, `PERF-HITCH` |
| 19 | HUD/menu accessibility and guidance for a new player | **BLOCKED / PARTIAL** | HUD shows all key data; Tab menu has preview; keys documented only in code/README-free UI? | No in-game onboarding/help/tutor found; default Q excludes Claw/Gebo; no cast failure messages; debug buttons exposed; internal enum names; Apply semantics confusing | `RuneTestWidget.cpp`; `ChainBuilderWidget.cpp`; `PlayerCharacter.cpp` |
| 20 | Automated regression coverage of the player loop | **PARTIAL** | Many fixture automation tests for terrain build/focus, lake wake/rescue, targets thermal/slice, resonance/cast speed, SPH ledger; `AGENTS.md` notes special `-game` tests require helper for some cast tests | Tests often construct synthetic worlds (no PIE streaming/RHI), flag-grade visual asserts under nullrhi missing render, and no test covers non-pawn lake-bed settling or player-facing rejection feedback; existing gates `LAKE-CONTACT-1`, `W3b`, `SIMLOAD-RHI`, `TERRA-VIS-2` remain blocked/deferred | `Terrain/*Tests.cpp`, `Runes/*Tests.cpp`, gate JSONs |

---

## 2. Player loop readiness scorecard

| Loop | Can a new player complete it today? | Verdict |
|---|---|---|
| Launch TerraLab and spawn at grove | Only with editor/map knowledge; no player launcher | **Blocked at entry** |
| Walk to grove targets and aim at them | Likely yes in PIE; collision fine near spawn terrace | **Mostly playable, needs RHI playtest** |
| Press Q and see a magic effect on a target | Yes for Fehu/Isa/Raidho default quick-cast; may see VFX even without effect; Claw/Gebo not in Q at base | **Partial** |
| Build chain in Tab, preview, cast | Possible, but Apply only for non-empty pending chain and failures silent; menu/picker semantics non-obvious | **Partial** |
| Heat/freeze/fracture stone & trees | Fixture-verified physics; live RHI visuals/cut feel not accepted | **Partial / needs acceptance** |
| Cut tree/rock with Claw | Logic exists (SLICE); historical live cut blocked by stall/mass/fall-through; no new RHI acceptance | **Blocked** |
| Spawn gravity well / star / black hole | Code path exists and reaches world; RHI visual/physics feel not verified in audited evidence | **Playable code-only** |
| Interact with lake safely (walk in, cast at it, leave bodies) | Pawn mostly rescued; liquid collider intentionally non-solid; bed support for bodies broken; freeze anomaly blocker | **Blocked** |
| Persist changes between runs | Zone restore exists; only Copper AM-02 accepted in audited evidence; broader acceptance pending | **Partial** |
| Run at stable 30 fps on reference laptop | Met in one `RENDER-BUDGET` configuration (GI/reflection off) but post-fix combined RHI run missing; Lumen excluded | **Partial / blocked for combined** |

---

## 3. Severity-ranked gap list (for critical path and acceptance)

| Severity | Gap | Why it matters to a player | Proposed owner doc |
|---|---|---|---|
| S0 | No player-facing entry to TerraLab (default map is IntroRoom) | Player cannot start the experience without technical steps | `TERRALAB-CRITICAL-PATH.md` Stage A |
| S0 | Lake bed collision/support fails for bodies / streaming handoff | Cutting/throwing/dropping at lake loses objects permanently; world feels broken; `LAKE-CONTACT-1` deferred | `LAKE-CONTACT-PROPOSED-GATE.md`; critical path Stage A/B |
| S1 | Quick-cast at base uses only sockets 1–3; default Claw/Gebo look dead | Player misses two core verbs (cut, gravity well) on day one unless they discover Tab/socket picker or grind 30 casts | Critical path Stage B (UX/contract decision) |
| S1 | Silent cast failures; Fehu/Isa pre-pass VFX on failed casts | Player cannot tell why nothing happened or thinks a non-effect cast worked | Stage B |
| S1 | Tab Chain Builder Apply/picker semantics undocumented; debug Spawn Dummy button visible | Confusing menu, accidental socket changes, unreleased debug feel | Stage B |
| S1 | Cut (Claw) live PIE blocked: 20.8 s stall, mass mismatch, pieces fall through | Core verb (cutting trees/rocks) not reliably enjoyable | Stage C / slice owner |
| S1 | Lake freeze production anomaly / no stable RHI Isa-lake verification | Magic-on-water showcase may break world | Stage C / water owner |
| S1 | Combined RHI performance after `PERF-ISM` + collision fixes not re-measured | 30 fps target unproven at final state | Stage C / acceptance protocol |
| S2 | Visual acceptance of thermal/fracture/ground cover/lava/water/splash pending | Magic feels invisible or unpolished in RHI despite green nullrhi tests | `TERRALAB-ACCEPTANCE.md` scenarios |
| S2 | Only Copper persistence accepted; broader zone restore unverified | Player changes may reset or won't restore | Stage C |
| S2 | Resonance model is non-depleting with stale comments/no Ritual zeroing/no burn | Balance/progression may not match intended magic risk/reward | Owner design decision (Stage B/C) |
| S2 | HUD target readout refresh cadence, labels, debug artifacts | Polish, readability | Stage B |

---

## 4. What is genuinely good / already present

- A real, deterministic 1 km procedural terrain with data-driven zones, lake basin, biome scatter, and an explicit Near/Mid/Far budget.
- A production pawn with movement, jump, sprint, dash, grapple, Enhanced Input + runtime slot bindings.
- A substantial systemic magic stack: rune matrix, material/enthalpy model, thermal shock, fracture/slice, fields (gravity/cosmic), charge/EM, schools, resonance/void, chain preview, HUD.
- Six persistent grove targets at spawn covering Acacia (3), Granite, Basalt, Copper, with clean aim lanes and zone save hooks.
- An actual single-lake actor with REST volume, wake/splash telemetry, freeze/thaw material sync, and intentionally correct non-solid liquid collider.
- A rich automation suite and gate ledger with unusually honest blocked/deferred entries; the project already records exactly where visuals are unproven. The task is to close those runtime gaps, not to invent the systems from scratch.

---

## 5. Audit limitations

- No UE editor/PIE/build/test was run (read-only audit constraint); no live player playtest was performed.
- Some referenced logs under `C:/Temp/ue-runs/` and `Game/Saved/` were not present/verified; historical gate text is cited as recorded evidence, not freshly reproduced.
- Some source files were read selectively around relevant paths; unrelated systems (audio, networking, full material catalog) were out of scope.
- No production code, gates, canon, or user/Codex/Qwen files were changed.
