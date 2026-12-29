# TERRALAB-GAMEPLAY-SCENARIOS

**Audit type:** independent READ-ONLY design/playability analysis
**HEAD:** `d268c93d6eef6b95ab1912edb1f7b2675d7947a2`
**Date:** 2026-12-15
**Purpose:** concrete player-facing gameplay scenarios that exercise the *developed* systemic magic already in the TerraLab code at this HEAD. Every scenario lists what exists (IMPLEMENTED/VERIFIED fixture), what the player must know, what success looks like, and its honest readiness status. No new gameplay system is assumed.

Labels as in `LAKE-CONTACT-AUDIT.md` (CONTRACT / IMPLEMENTED / VERIFIED / FINDING / HYPOTHESIS / NOT PROVEN). "READY" means code path exists and no known blocker from audited evidence; "NEEDS RHI ACCEPTANCE" means only fixture/code proof exists; "BLOCKED" means a known contradictory runtime record or missing capability.

Common preconditions for every scenario:
- Player is in `L_TerraLab` under `AStTerrainLabGameMode` (see `TERRALAB-PLAYER-REALITY-MAP.md` §1 — today requires editor PIE or explicit map launch; no player-facing launcher found).
- Spawn grove has activated: 6 persistent targets (3 Acacia trees at ~(620,-290), (1030,340), (1170,-610) cm; Granite (485,175), Basalt (590,295), Copper (365,-45)) plus visual-only ISM ground cover. Targets dominate the first ~11 m around spawn terrace.
- Base resonance is 10; `Impulse` max chain 3. Default sockets `{Fehu, Isa, Raidho, Claw, Gebo}`.

---

## Scenario 1 — First contact: "warm the stone" (Fehu on granite)

**What exists:** `Q` quick-cast on empty chain at base resonance builds `{Fehu, Isa, Raidho}` (3 runes), sphere-sweep r=60 cm along aim, `RunePhysicsComponent::ApplyCast` heat/enthalpy path, `ApplyWorldThermalEffects` retarget within 500 cm (max 16), HUD target readout (material/phase/temperature), Chain Builder preview temperature.

**Player steps:**
1. Walk a few metres toward the Granite target `(485,175)`.
2. Aim at Granite, press `Q`.
3. Observe fire VFX and HUD `Target:` readout / cast log.

**Expected result:** granite heats; nearby tagged targets may also receive thermal effect via 500 cm retargeting; chain clears; resonance increases; Void accrues.

**Status:** READY in code; fixture thermal tests (`LabRuneTargets`, `LabThermalArea`, `TERRA-THERMAL-CHAIN`) green; **NEEDS RHI ACCEPTANCE** for visible heat/VFX/readout feel. Note Q chain includes Isa too (both fire and ice in same 3-rune default cast), which may cancel or mix effects; player can use Tab to build pure Fehu chain or replace sockets. **FINDING:** no-hit is silent; if the 60 cm sphere misses, nothing visible happens except log.

**Acceptance evidence to capture:** screenshot before/after, HUD readout delta, cast log line `RUNECAST hit=... lead=Fehu ... effect>0`.

---

## Scenario 2 — "Chill and crack the basalt" (Isa cold + thermal shock)

**What exists:** Isa cooling via thermal/enthalpy, thermal shock damage/fracture (`ApplyThermalShock`), quenching behavior, HUD Shock readout / fracture warning, preview `ThermalShock`, `Fracture YES/NO`.

**Player steps:**
1. Aim at Basalt `(590,295)` (or heat then cool: cast Fehu first, then Isa).
2. Use `Q` or a Tab-built chain `{Fehu, Fehu, Isa}` / `{Isa, Isa, Isa}` within the 3-rune base cap.
3. Watch target state and fracture/impact feedback.

**Expected result:** basalt temperature drops; thermal shock can damage/fracture depending on threshold; fragments produced via `SliceRouter::TryImpact`/thermal fracture path.

**Status:** fixture-covered logic; **NEEDS RHI ACCEPTANCE** for visible cracking/fragments and HUD Shock usability. Note default `Q` already contains both Fehu and Isa; a pure chain requires Tab pending chain or socket edit. **FINDING:** preview fracture threshold is hardcoded `Stone, 50` in Chain Builder — preview may not match every target material.

---

## Scenario 3 — "Cut the copper vein" (Claw lead, SLICE path)

**What exists:** lead Claw (`RuneCutMapping::IsCutRune`) → `UnivFractCutTarget` → `SliceRouter::TrySlice` on registered procedural compound; convex split + voxel cap + kerf chips; mass/volume conservation asserted in fixture tests (`SliceLedgerExact`, `ClawCutsMetal` etc.).

**Player steps (two routes today):**
- **Route A (menu):** `Tab` → click chain grid add button for socket 4 (Claw) — but base chain max is 3, so add Claw as first rune (lead) plus up to 2 others; `Apply` with Copper in crosshair.
- **Route B (socket swap):** `Tab` → select socket 1 → picker `Claw` → close → `Q` quick-cast (first 3 sockets now include Claw as lead).

**Expected result:** Copper splits at aim plane; cut pieces become physical, aligned to slice geometry; kerf chips appear; resonance grows.

**Status:** **BLOCKED for live play acceptance** — historical `TERRA-GROVE-LAKE` PIE Claw cut at this grove recorded a ~20.8 s stall, tree mass mismatch (spawn 1408.768 kg vs router 1287.477 kg), and cut pieces `Actor_8/9 below -1657 cm after 2s` (fell through). Fixture slice tests pass but do not prove live RHI integrity. Also `PIE-CLAW-DIAG` records runtime GC fragments not rendering/moving in PIE; current decision moved cut path to SLICE, but fresh RHI acceptance of cut pieces is still missing. **Do not promote this scenario until `TERRA-GROVE-LAKE` is rerun and closed.**

---

## Scenario 4 — "Cut the acacia tree" (Claw on procedural tree)

**What exists:** procedural compound trees (`SpawnProceduralTree`), 13 convex parts / ~484 verts, PMC root registered in frame of root; `SliceRouter::TrySlice` accepts PMC root; tree cone/frustum pieces + canopy clusters; mass from catalog Acacia ρ=850.

**Player steps:** same as Scenario 3 but aim at trunk of `TT0_Acacia` `(620,-290)`. Note aim guidance: aim at trunk (D≈0.1H), canopy is NoCollision for aiming/raycast so crosshair at leaves goes through to ground/sky; cast at non-body = no effect.

**Expected result:** falling half / separated tree pieces, kerf chips; pieces should settle on ground.

**Status:** **BLOCKED for live acceptance** for the same reasons as scenario 3 (historical grove cut stall, mass discrepancy, pieces falling through missing shore/lake collision where relevant). Additionally `AGENTS.md` notes halves of a standing tree always shatter on impact (canon), so the satisfying result may be fracture-to-ground-debris, not clean standing half. Visual acceptance of fallen cut pieces pending.

---

## Scenario 5 — "Toss a boulder into the lake" (lake bed contact — the missing core loop)

**What exists:** lake actor at `(0,-26000)` r=6000 cm surface 0 bed −600 cm; `WakeLakePatchFromBody` splash/wake; `SIMLOAD-RHI` 200 × 50 cm cube drop harness; bed collision when chunk is Near (`TERRA-VIS-2` sweep hit −599.999 cm).

**Player steps:**
1. Walk/fast-travel south along cleared `(0,0)→(0,-26000)` lane to the lake (260 m; sprint/C grapple/V dash).
2. Once near the lake, aim at a lake-adjacent target or use world manifests/gravity well to move a body into water, or drop a test cube (only HUD `Spawn Dummy` exists inside test rooms; TerraLab grove has no cube spawner — player can cut a piece or use physics props if present in the map beyond the 6 targets).
3. Observe splash/wake counters and where the body ends up.

**Expected result:** body splashes (wake patch), sinks through the liquid volume (non-solid by contract), and rests on the real terrain bed at about `z=-600 cm`; ice state (`bFrozen`) supports bodies on the surface.

**Status:** **BLOCKED** — historical `SIMLOAD-RHI` cubes fell to −384,041 cm / −187,712 cm; `TERRA-GROVE-LAKE` pieces below −1657 cm after 2 s; code-level cause: collision Near-only (<96 m), focus ring handoff flags collision before queued rebuild (≤4 chunks/0.25 s), old Near collision stripped immediately; `LAKE-CONTACT-1` deferred. See `LAKE-CONTACT-AUDIT.md` and `LAKE-CONTACT-PROPOSED-GATE.md`. This is the single most important "world feels real" scenario and cannot be claimed yet.

---

## Scenario 6 — "Freeze the lake with Isa" (magic on water)

**What exists:** `AStTerrainLakeVolume` owns REST water volume + `MaterialState`; liquid collider `QueryOnly`; `bFrozen` switches collider to `BlockAll` and syncs material phase; local freeze/thaw ledger fixture `LabRuneLake` (32→0→33 grains, mass closure <1e-6 kg) and `LabLakeIceEnergy`; Isaac (Isa) cold thermal injection path.

**Player steps:** walk to lake shore, aim at water surface/volume, press `Q` with Isa (default Q includes Isa) or Tab chain with Isa lead; watch material/phase and try walking on ice.

**Expected result:** local lake patch freezes; ice supports pawn/bodies; thaw restores liquid; ledger closed.

**Status:** **BLOCKED / NOT PROVEN for live production** — historical `TERRA-GROVE-LAKE` log recorded charged 434988 J vs injection −30067199574016 J, and the entire lake froze from one cast (anomaly). `AM-03B` blocked, `SPH-PRESSURE-FORM-1` pending acceptance, production SPH stepping disabled per earlier evidence. Also `ApplyWorldThermalEffects` only retargets actors tagged `RuneWorldThermalTarget` within 500 cm of hit point; whether kiting a normal player cast onto the lake volume reaches the intended local latch path at HEAD is not runtime-proven. Fixture proves the ledger, not the production UX. **Do not advertise lake freezing as a reliable feature until a fresh RHI run shows bounded local freeze and correct energy.**

---

## Scenario 7 — "Summon a well / star" (Gebo, TheOne, Cosmos world effects)

**What exists:** `CastAtCursor` pre-pass spawns `AGravityWellActor`:
- Gebo: radius 4000 cm, strength 800, life 10 s, aura VFX (pulling well);
- TheOne: radius `CosmicRadius(resonance)` (sqrt-scaled), strength 2500, `CosmicLife` s, buff fire VFX;
- Cosmos: same cosmic radius, strength 6000, `CosmicLife` s, aura soul VFX.
Casting a well counts as world effect → cast admitted/paid even on inert terrain. **NOT in default Q at base** (Gebo is socket 4, not in first 3).

**Player steps:**
- To spawn a well at base: `Tab` → select socket 1 (or 2/3) → picker `Gebo` or `TheOne` or `Cosmos` → close → aim at ground/target → `Q`. Or use Tab pending chain with that rune (chain cap 3 allows up to 3 runes; e.g. `{TheOne, Fehu, Isa}`).
- Watch well pull loose bodies / play VFX; note resonance must be ≥100 for 5-rune quick-cast but a single rune chain only needs chain length 1 ≤ Impulse max 3, so single-rune wells work at base via Tab/socket swap.

**Expected result:** gravity well appears, pulls nearby dynamic bodies (cut pieces, loose rocks), plays aura/star/black-hole VFX, expires after life.

**Status:** **READY in code / NEEDS RHI ACCEPTANCE** for VFX, physics pull on terrain bodies, and visibility. **NOT PROVEN** in audited gate evidence (no dedicated RHI acceptance found). This is a high-value easy-win scenario because physics pull on cut chips/rocks can be demonstrated near spawn without the lake.

---

## Scenario 8 — "Learn the Chain Builder: chain 3 → unlock 5"

**What exists:** Tab Chain Builder opens at any resonance (LOG-44 removed lock), 7×7 picker, 5 sockets, preview temperature/entropy/void/thermal shock/fracture, pending chain rolling buffer max 5; `Resonance->TrySpend` adds `+RuneCount` to `CurrentChannel` and `Practice`, never depletes; thresholds 100 (Cast unlock → chain 5), 200 (Ritual → 15), 400 (LongChain → 12).

**Player steps:**
1. `Tab` → build a 3-rune chain, watch preview `Temperature 293.0 K -> X K`, `Void +X`, `ThermalShock`, `Fracture YES/NO`.
2. Aim at a grove target and press `Apply`.
3. Repeat accepted casts; observe HUD `Resonance:` grow by chain length each accepted cast; at 100, Q includes all 5 sockets and chain builder allows 5.
4. Try pressing `Apply` with an empty pending chain — button is disabled; player discovers Q for quick-cast instead.
5. Try adding 4–5 runes at base via keyboard slot keys — cast is rejected with log warning only, no HUD message.

**Expected result:** player learns preview and progression; resonance growth is visible.

**Status:** WORKING in code; **UX gaps (FINDING):** Apply is disabled with empty chain even though Q quick-casts sockets; failure leaves menu open with no message; picker click mutates socket immediately; Up/Down of progression not shown; `Speed: None` in HUD when chain empty. This scenario is ideal for onboarding copy once a launcher exists.

---

## Scenario 9 — "Quench + thermal area combo" (systemic Fehu/Isa area magic)

**What exists:** `ApplyWorldThermalEffects` after a direct hit gathers actors tagged `RuneWorldThermalTarget` within 500 cm of hit point (max 16, excluding direct hit/hidden/Indestructible) and applies the chain's thermal element to each; material state changes (Temperature/InternalEnergy/Phase/SolidFraction) count as world effect. Nearby grove targets: Granite `(485,175)`, Basalt `(590,295)`, Copper `(365,-45)`, trees at ~(620,-290), (1030,340), (1170,-610) — spacing within 5 m makes multi-target area hits common around the cluster.

**Player steps:** aim at Granite while Basalt/Copper/tree are within 500 cm; cast Fehu/Isa chain; watch multiple HUD readouts/target states change from one hit.

**Expected result:** one bolt heats/chills several nearby tagged bodies; preview Shock reflects; cut/well combos interact (e.g., freeze a target then impact-fracture).

**Status:** READY code + fixture (`LabThermalArea` pass); **NEEDS RHI ACCEPTANCE** for visible readability (player understanding "why did that other rock change?"). Also confirm output is expected for Groves targets that carry `RuneCatalogBody` and `RuneWorldThermalTarget` tags — code supports it.

---

## Scenario 10 — "Grove persistence loop"

**What exists:** zone `TerraLab` restore in `ActivateSpawnGrove`: resolves zone, `RestoreZoneEx`, skips destroyed targets by stable ID, `ApplySavedBodies`; `AM-02` copper persistence accepted in `world-gates.json`; `TerraSaveVisual` is dev-automation.

**Player steps:** cut/harvest Copper (or burn/cut a target), exit PIE, restart PIE, spawn at terrace, verify the target does not respawn and/or restored pieces are present.

**Expected result:** world remembers destroyed/harvested state; Copper persists.

**Status:** PARTIAL — only `AM-02` recorded; broader burn/cut/tree persistence not proven in this audit; save failure logs warning and suppresses grove spawn (player sees empty world with no UI explanation). **NEEDS ACCEPTANCE** for each target type.

---

## Scenario 11 — "Traversal playground: grapple/dash/sprint to lake and around grove"

**What exists:** Shift sprint, double-Shift fixed dash (0.3 s window), `V` resonance-scaled dash, `C` grapple press/release, jump; cleared corridor from spawn to lake; 1 km disk with Near/Mid/Far rings.

**Player steps:** sprint/dash/grapple down the 260 m corridor to the lake; try to cross lake, climb hills, return to grove.

**Expected result:** fast, fluid traversal; terrain collision stable; pawn not constantly rescued.

**Status:** code READY; historical PIE shows pawn can tunnel on ≥125 ms frames and rescue `RescueCount` accumulated in a pinned harness; focus streaming causes collision gaps. **NEEDS ACCEPTANCE** on the reference laptop and after lake/focus collision fix. Grapple target availability on procedural terrain/lake is not proven in this audit.

---

## Scenario 12 — "Black hole / star near the grove" (Cosmos/TheOne physics experiment)

**What exists:** `Cosmos` spawns strength-6000 well with cosmic radius/lifetime; `TheOne` strength-2500; both are in picker; world effect admits cast even on ground; `bWorldEffect` paid; `URunePhysicsComponent::ApplyCast` also reacts to Cosmos/TheOne on direct hit targets (cosmic/space effect categories observed in code).

**Player steps:** install `Cosmos` into socket 1 via `Tab` picker; aim at open ground between Granite/Basalt/Copper; cast; watch loose chips/rocks and target bodies get pulled, and possibly torn apart / state changes; optionally combine with Claw cut to create loose chips first, then cast well to gather them.

**Expected result:** dramatic visible field effect; objects move toward well; performance stays acceptable.

**Status:** code READY; **NEEDS RHI ACCEPTANCE** (visual, physical pull on SLICE bodies, frame budget during well + 200-body load). **NOT PROVEN** whether the well picks up sleeping/static grove compound bodies — the well may only affect sim bodies; verify in acceptance scenario H.

---

## Scenario readiness summary

| # | Scenario | Status | Primary blocker |
|---|---|---|---|
| 1 | Warm Granite (Fehu) | Ready code / needs RHI | visibility/UX, mixed default chain |
| 2 | Chill/crack Basalt (Isa) | Ready code / needs RHI | fracture visual acceptance |
| 3 | Cut Copper (Claw SLICE) | **Blocked** | grove cut stall/mass/fall-through |
| 4 | Cut Acacia tree | **Blocked** | same as 3 + live RHI visuals |
| 5 | Body settles on lake bed | **Blocked** | collision streaming + Near-only + LAKE-CONTACT-1 deferred |
| 6 | Freeze lake (Isa) | **Blocked / not proven** | freeze energy anomaly; production SPH; reachability |
| 7 | Gravity well / star / black hole at grove | Ready code / needs RHI | VFX/physics pull verification, discoverability |
| 8 | Chain Builder learning loop | Working / UX gaps | silent failures, Apply semantics, no onboarding |
| 9 | Thermal area combo | Ready code / needs RHI | multi-target readability |
| 10 | Persistence loop | Partial | only Copper accepted; failures silent |
| 11 | Traversal to lake | Code ready / needs fix+acceptance | collision handoff, long-frame tunneling |
| 12 | Cosmos/TheOne physics experiment | Ready code / needs RHI | physics interplay on SLICE bodies, perf |

**Recommended demo path once Stage A/B fixes land:** Scenario 8 (learn) → 1/2 (heat/crack) → 9 (area combo) → 7/12 (wells) → 11 (traverse) → 5/6 (lake) → 3/4 (cut) → 10 (persist). The first four are close and sell the systemic magic without depending on the lake collision fix.
