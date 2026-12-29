# TERRALAB-PLAYER-REALITY-MAP

**Audit type:** independent READ-ONLY reality map (source + data + existing evidence)
**HEAD:** `d268c93d6eef6b95ab1912edb1f7b2675d7947a2`
**Date:** 2026-12-15
**Companion docs:** `LAKE-CONTACT-AUDIT.md`, `TERRALAB-PLAYABILITY-MATRIX.md`, `TERRALAB-GAMEPLAY-SCENARIOS.md`, `TERRALAB-ACCEPTANCE.md`, `TERRALAB-CRITICAL-PATH.md`.

This map describes what actually exists at HEAD for a person who wants to launch TerraLab and touch its magic systems, without technical commands. It deliberately separates code that exists from code that is proven from code that a player can actually reach and enjoy.

---

## 1. Entry reality: how a person gets into TerraLab

| Item | Reality | Label | Evidence |
|---|---|---|---|
| Project default startup map | `/Game/DemoTemplate/_Core/Lvl_IntroRoom` with `/Game/FirstPerson/Blueprints/BP_FirstPersonGameMode` | **IMPLEMENTED / FINDING** | `Game/Config/DefaultEngine.ini` (`GameDefaultMap`, `GlobalDefaultGameMode`) |
| TerraLab map asset | `/Game/SangiusTerra/L_TerraLab.umap` exists | **VERIFIED** | File on disk; map WorldSettings embeds `StTerrainLabGameMode` override |
| Launch path today | Open the project in Unreal Editor, open `L_TerraLab`, press Play (PIE), or run an editor/game target with that map explicitly | **IMPLEMENTED** | `L_TerraLab.umap`; `StTerrainLabGameMode` resolves through WorldSettings override; `TERRA-VIS` note "start_pie has no ?game= param" |
| Player-facing menu / launcher / level select | None found in the audited map/config/player code | **FINDING** | No front-end in `DefaultEngine.ini`; only `ABP_FirstPersonGameMode` default and `AStTerrainLabGameMode` TerraLab override |
| Saving / zone restore | Zone subsystem restores saved `TerraLab` state when grove activates; `AM-02` Copper persistence recorded as accepted in `World/world-gates.json` | **IMPLEMENTED / PARTIAL VERIFIED** | `StTerrainLabTargets.cpp` `TerraSaveVisual` / zone resolve; `world-gates.json` `AM-02`; broader restore paths not re-run in this audit |

**Bottom line for a non-technical player:** as shipped at this HEAD, there is **no player-facing launch flow**. A person must know to open `L_TerraLab` in the editor (or have someone launch that map). Even inside PIE the HUD/Chain Builder are usable, but "launch and play without technical commands" starts as blocked at the entry step.

---

## 2. World and spawn reality

**IMPLEMENTED / VERIFIED by `GEN-2g/GEN-2i/GEN-2j/GEN-2m` evidence and source/data**

- World: 861 procedural terrain chunks over a 1 km disk, 3 LOD rings (`Near<96 m` collision, `Mid<256 m`, `Far`), zone heights from `docs/data/world/{zones.csv,water.csv,height_rules.csv}`. Near=25 / Mid=168 / Far=668 at origin.
- GameMode: `AStTerrainLabGameMode`, default pawn `ATestRoomPlayerCharacter` (production pawn subclass of `APlayerCharacter`; `APlayerCharacter` itself is abstract).
- `StartPlay()`:
  1. optionally preloads Claw/Fehu/Isa Niagara VFX (editor deferred compile);
  2. spawns `AStTerrainWorld` and builds world if needed;
  3. loads lake from `water.csv` and spawns one `AStTerrainLakeVolume` tagged `TerraLake`;
  4. loads zone-height context for void rescue;
  5. places/possesses pawn at `TerrainWorld->GetSpawnLocationCm()` (spawn terrace at `(0,0)`; `GEN-2i` records `(0,0,200 cm)` before settling).
- GameMode `Tick` every `0.25 s`:
  - `UpdateFocus(pawn)` — moves LOD rings/collision queue (see `LAKE-CONTACT-AUDIT.md`);
  - `ActivateSpawnGrove(pawn)` — one-time activation when pawn is within 1500 cm XY of origin;
  - `StTerrainLabCheckRescue(pawn)` — pawn-only void insurance (below ground −20 m → teleport back to spawn, Warning, `RescueCount++`).
- Grove activation (`StTerrainLabTargets.cpp`):
  - resolves zone `TerraLab` (`L_TerraLab`) and restores zone state;
  - places deterministic ground cover ISM (grass 160 nominal, flowers 38, bushes 14; `GROVE-UNDERGROWTH` reports 176 of 212 placed after corridor/slope guards). **ISM is NoCollision, visual-only**;
  - spawns 6 persistent targets if not destroyed in saved zone:

| Target | Approx coordinates (cm) | Material / form | Tags |
|---|---|---|---|
| `TT0_Acacia` | `(620, -290)` ground | procedural Acacia tree, height 535 | `ZBID:TT0_Acacia`, `TerraTarget`, `RuneWorldThermalTarget`, `RuneCatalogBody` |
| `TT1_Acacia` | `(1030, 340)` | procedural Acacia, height 670 | same pattern |
| `TT2_Acacia` | `(1170, -610)` | procedural Acacia, height 445 | same pattern |
| `TT3_Granite` | `(485, 175)` | convex mineral compound, r=78, h=95 | same + catalog |
| `TT4_Basalt` | `(590, 295)` | convex mineral compound, r=53, h=55 | same + catalog |
| `TT5_Copper` | `(365, -45)` | convex mineral compound, r=37, h=50 | same + `SliceConserveVolume` |

  - targets are near the spawn terrace (several metres away), not across the map;
  - `ApplySavedBodies` restores previously saved bodies (e.g., Copper).

**Notable player-reality consequence:** the immediate play space around spawn is rich enough to test fire, ice, heat, cutting, and resonance — **if** the input/cast UX is understood. The lake is 260 m straight down the cleared corridor `(0,0)→(0,-26000)`; the target lanes are kept clear of ground cover.

---

## 3. Player input and HUD reality

### 3.1 Controls found in code

**IMPLEMENTED (`Characters/PlayerCharacter.cpp`, Enhanced Input + legacy BindKey; not all acceptance-tested in this read-only audit)**

| Input | Action | Source |
|---|---|---|
| Move (default WASD via `IMC_Default`/`IA_Move` Axis2D) | `Move` | `PlayerCharacter.cpp` enhanced bindings |
| Look / MouseLook | `Look` via `IA_Look` and `IA_MouseLook` | same |
| Jump | `JumpStarted` via `IA_Jump` | same (no release binding seen; verify in playtest) |
| Hold Shift | Sprint (`MaxWalkSpeed = SprintSpeed`) | legacy BindKey pressed/released |
| Double-tap Shift within 0.3 s | fixed distance dash independent of resonance | `PlayerCharacter.cpp` `HandleDashInput` |
| `V` | Raido dash scaled by resonance (`Parkour->Dash`) | legacy BindKey |
| `C` press/release | Gebo grapple attach/release | `HandleGrappleInput/Release` |
| `1`–`5` top row | Add socket rune `0..4` to pending chain (`AddSlotToChain`) | runtime bindings map `IA_RuneSlot1..5` ← `One..Five` |
| `Q` | Cast at cursor (`CastAtCursor`) unless menu open | `IA_CastRune`; `IsAimBlocked()` blocks while menu open |
| `Tab` | Toggle Chain Builder menu | `BindKey(Tab)` + widget `NativeOnKeyDown(Tab)` closes when open |
| `Backspace` | Clear pending chain | `BindKey(BackSpace)` → `ClearChain` |
| `Y` | Toggle auto-clear (15 s timer reset on each added rune) | `HandleToggleAutoClear` |
| UI buttons | Hud: Spawn Dummy, Cast, Clear; Chain Builder: rune grid, socket row, 7×7 picker, Apply, Clear, Close | `RuneTestWidget.cpp`, `ChainBuilderWidget.cpp` |

**Note:** none of the above input bindings were exercised live in this audit (no UE run allowed). Their existence is source-verified; responsiveness/feel is **NOT PROVEN** here.

### 3.2 HUD (`URuneTestWidget`)

**IMPLEMENTED**

- Top-left: five socket slots with rune names, plus `−`/`+` cycle buttons per slot to change slot runes (legacy cycle through enum range).
- Top-right state block: `Resonance: N` (current channel/progression), `Magic: N` (practice), `Void: x / max` (turns red above threshold), `HP: x / max`, `Speed: <name>` (pending chain speed; `None` when chain empty), `School: <lead element>`, `Target: -` or target material/phase/temperature/fire readout from crosshair trace.
- Bottom-left: Chain tray (pending chain), Shock readout / fracture warning, Spawn Dummy / Cast / Clear buttons.
- `URuneHudSubsystem` installs HUD for local player. No explicit text feedback for a failed cast was found (see §5).

### 3.3 Chain Builder (`UChainBuilderWidget`)

**IMPLEMENTED; usable from base resonance (owner decision LOG-44 removed unlock gate)**

- Starts collapsed; `Tab` opens. While open: `GameAndUI` input mode, widget keyboard focus, `IsAimBlocked()==true` (so `Q` does not fire); `Tab` again closes and restores `GameOnly`.
- Layout: 5 rune-grid chain buttons (adds slot runes up to `min(5, GetMaxChainLength())`), 5 socket selector buttons (choose which socket to edit, highlighted yellow), 7×7 rune picker (all enum values incl. `TheOne`, `Cosmos`; picker index count derived from enum max+1), preview text:
  - `Temperature 293.0 K -> X K`
  - `Entropy X`
  - `Void +X (N runes, <SpeedName>)`
  - `ThermalShock X`
  - `Fracture YES/NO (Stone, 50)`
- Buttons: `Apply` (enabled only when `IsApplyEnabled()`), `Clear`, `Close` (plus Tab).
- Semantics at HEAD:
  - clicking rune-grid buttons adds the *socket rune* at the clicked slot index into pending chain up to resonance max chain length (rolling buffer of 5 in `AddSlotToChain`);
  - `Apply` calls `Caster->CastAtCursor()` and only closes the menu if it returns true; if false (no hit, invalid chain, rejected), the menu stays open with no visible error message;
  - `IsApplyEnabled()` uses `ResolveSpeed(PendingChain.Num(), limits) != None`. With an empty pending chain the Apply button is disabled — Apply does **not** cast the socket quick-cast; use `Q`/Cast button for empty-chain quick-cast;
  - selecting a socket and clicking picker **permanently changes that socket's rune** (`SetSlotRune`) and affects subsequent quick-casts and grid adds; there is no separate "apply socket" step;
  - `Clear` empties pending chain only, not socket runes.

---

## 4. Magic cast reality for a player

### 4.1 Quick-cast (`Q` or HUD `Cast` button)

**IMPLEMENTED (`RuneCasterComponent.cpp:334-611`)**

1. Reject immediately if `bRoomDispatch || RoomReservationId` (not in TerraLab normal play) or no loadout component.
2. Read pending chain. If empty, build a temporary quick-cast chain from socket runes: `MaxLen = clamp(Loadout->GetMaxChainLength(), 1, 5)`, then add socket `0..MaxLen-1` with `Magnitude=1`.
   - **FINDING Q1 (important):** at base resonance `10`, `GetMaxChainLength()` returns `max(Impulse=3, Cast=0, Ritual=0)=3`. So the **default Q quick-cast uses only sockets 1–3 = Fehu, Isa, Raidho**. Default sockets 4 (Claw) and 5 (Gebo) are **not** included in empty-chain Q casts until resonance reaches `CastUnlockResonance=100` (then `GetMaxChain()`=5 and all 5 sockets are used). At 3 runes per accepted cast, resonance grows `+3` per cast (or `+N` for N runes), so from 10 to 100 requires 90 rune-units = 30 accepted 3-rune casts (or equivalent).
   - **Workarounds that do exist:** use `Tab` Chain Builder to add Claw/Gebo from slots 4/5 as one of the 3 allowed runes, or open Tab socket picker and replace one of the first three sockets with Claw/Gebo/TheOne/Cosmos.
   - LOG-44 comment says "cast socket runes up to resonance cast limit", which matches `GetMaxChainLength()` behavior but is easy to miss for a new player.
3. Validate pending/quick chain via `Resonance->ValidateChain` (non-empty, length ≤ `Resonance_MaxChainLength`, finite magnitude within per-rune min/max). Failure logs `RESONANCE: REJECTED_INVALID reason=...` and returns false with no VFX/UI.
4. Resolve cast speed from chain length and current limits (`RuneCastSpeed::ResolveSpeed`). If `None` (chain too long for impulse max, no cast/ritual unlocked/fit) → Warning log `RuneCaster: chain %d exceeds limits (...)` and return false; no VFX/UI.
5. Cache `PresentationChannelBefore`; require owner pawn and player controller; get camera loc/rot; trace on `ECC_Visibility` with a **60 cm sphere sweep** along `TraceDistance`, ignoring pawn. Room items can override hit distance. If no hit: log `RUNECAST-ABORT nohit bHit=... chain=... cam=... end=...`, return false; **nothing spent, no VFX**.
6. World manifestations pre-pass (before payment/hit application!): for each rune in chain:
   - `Gebo` → spawn `AGravityWellActor` well radius 4000, strength 800, life 10 s, aura VFX;
   - `TheOne` → star sphere well radius `CosmicRadius(resonance)` ≈ sqrt-scaled, strength 2500, `CosmicLife` s, buff fire VFX;
   - `Cosmos` → black-hole sphere well radius `CosmicRadius`, strength 6000, `CosmicLife` s, aura soul VFX;
   - `Fehu` / `Isa` → `ShowDirectImpact` plays direct fire/ice Niagara at the hit point (once per school per cast).
   - **FINDING Q2:** Fehu/Isa direct-impact VFX and Gebo/TheOne/Cosmos `SpawnWell` calls occur in this pre-pass **before** the admission/payment gate (`Outcome.AnyEffect() || bWorldEffect || bCutFractured`). A Fehu/Isa cast at an inert floor/wall can therefore show fire/ice feedback while `bCast` is false and nothing is paid or cleared. This is deliberate per the comment ("independently of the physical result and the LOG-43 payment gate") but can mislead a player about success.
7. Room item dispatch (if hit actor is `ARunePhysicsTestItem`, usually test rooms, not TerraLab targets): `DispatchRoomCast`; if accepted, show direct impact, return true.
8. Production hit:
   - `PenCastApplyHit(HitActor, Chain, Context)` → `URuneMatrix::CastChainAtActorDetailed` / `RunePhysicsComponent::ApplyCast` for rune-physics actors, or matrix-only outcome;
   - `ApplyWorldThermalEffects` — collects Fehu/Isa in chain, finds all actors tagged `RuneWorldThermalTarget` within 500 cm of hit point (max 16 targets, excluding direct hit/hidden/Indestructible), applies thermal chain to each; returns true if any material state changed (Temperature/InternalEnergy/Phase/SolidFraction);
   - lead-rune CUT: if `RuneCutMapping::IsCutRune(Chain[0].Id)` (e.g., Claw), `UnivFractCutTarget(...)` attempts `SliceRouter::TrySlice` on procedural compound/slice targets (or GC fallback for non-registered); success produces a physical fracture admitted as a cast.
   - `bCast = Outcome.AnyEffect() || bWorldEffect || bCutFractured`.
9. Log `RUNECAST hit=... lead=... n=... effect=... state=... gravity=... death=... space=... impact=...`.
10. If `bCast`:
    - `Resonance->TrySpend(Chain)` — **actually increments** `CurrentChannel += RuneCount`, `Practice += RuneCount`, adds `VoidGainPerCast` (clamped to max); never blocks on insufficient channel; no overload/throughput decrement;
    - cast-speed extra Void added: `(Cost.VoidPerRune - ImpulseVoidPerRune) * Chain.Num()`, `Max(0, ...)`;
    - if cost says zero-resonance (Ritual) → `ZeroChannel()` is currently a **no-op**;
    - `LastCastSpeed = PendingCastSpeed`; `Loadout->ClearChain()`; `ShowDirectImpact(Chain[0].Id)` again (deduped for Fehu/Isa by flags; not deduped for e.g. Claw? `ShowDirectImpact` calls `PlayAcceptedCastEffect` for any lead); `StartCastPresentation(Chain)` via `UCastPresentationComponent` (if present, presentation only);
    - spawn school token trace at impact (`Knowledge`, `Illusion` etc.); Knowledge lead refunds +5 channel (`RefundChannel`); Illusion lead spawns illusion duplicate actor temporarily;
    - `PropagateCastAlongPath(...)` — penetrating cast to further targets along aim path, separate energy budget derived from resonance, does not re-pay first target or deplete resonance (LOG-43);
    - returns true.
11. If `!bCast`: returns false without spending or clearing chain (Fehu/Isa pre-pass VFX may already have played).

### 4.2 Resonance and economy reality

**IMPLEMENTED (`Runes/ResonanceComponent.cpp`, `World/WorldRulesData.h`) — contradicts stale header comments**

- Current model is **non-depleting progression** (owner decision 2026-11-23): `GetAvailableChannel()` returns `FreeChannel()` = `CurrentChannel - HeldRoomRaw()`; default `CurrentChannel` base 10 (per `BaseCapacity` default in header/ctor, source shows comment "member default").
- Thresholds (`WorldRulesData.h:18-25`):
  - `CastUnlockResonance = 100`
  - `RitualUnlockResonance = 200`
  - `LongChainResonance = 400`
  - `ImpulseVoidPerRune = 0.01`, `CastVoidPerRune = 0.02`, `RitualVoidPerRune = 0.05`
- `MakeLimits` table:
  - `<100`: ImpulseMaxChain=3, CastMaxChain=0, RitualMaxChain=0, ritual/menu flags false (but menu UI ignores menu flag since LOG-44);
  - `100–199`: Impulse=4, Cast=5, Ritual=0;
  - `200–399`: Impulse=5, Cast=10, Ritual=15, flags true;
  - `≥400`: Impulse=6, Cast=12, Ritual=15.
- `ResolveSpeed`: chain length 0 → None; length > `max(impulse,cast,ritual)` → None; length ≤ impulse → Impulse; else Cast if unlocked/fits; else Ritual if unlocked/fits; otherwise None. `bZeroesResonance`, `bCanCauseRuneBurn` exist in `FCastCost` for Cast/Ritual; `ZeroChannel` no-op, rune burn not implemented in cast path (no burn code seen).
- `ValidateChain` checks empty/length/magnitude only; insufficient channel never rejects. `TrySpend` validates and increases channel/practice/void.
- `Recover(DeltaSeconds)` decays only `VoidEnergy` exponentially (`exp(-dt/tau)`), 1 s looping timer; no channel recovery because channel never depletes.
- **FINDING R1:** header comments in `ResonanceComponent.h` (e.g., "spent channel", "DB scaling", "overload") are stale relative to `.cpp`; do not use them for player documentation. HUD `Resonance:` displays `GetCurrentChannel()`, not available/held split.
- **FINDING R2:** because channel only grows and Ritual zeroing is a no-op, a player cannot "run out of resonance"; only Void accumulates and decays. There is no fail/overload state from casting. This is current implemented balance, not a bug found by this audit, but product should decide whether it matches intended magic feel.

### 4.3 What each school/rune actually does in production path

**IMPLEMENTED (`RunePhysicsComponent::ApplyCast`, `RuneMatrix`, `RuneCasterComponent`, `FieldState`), partially **VERIFIED** by fixture tests, **NOT PROVEN** for RHI PIE feel/visual acceptance**

- Rune application to a rune-physics actor builds effect package and applies through `URuneMatrix::CastChainAtActorDetailed`; `RunePhysicsComponent::ApplyCast` handles (as read):
  - **thermal shock** (`ApplyThermalShock`): health damage and fracture — procedural `SliceRouter::TryImpact` on registered slice bodies / thermal fracture, or `FractureGC::FractureGCProductionFracture` with voxel fallback for non-procedural; target wake via `MarkCastTarget()` before effect;
  - heat/enthalpy (`AddHeatEnergy` + material state phase/enthalpy; `MagicInjectionJBySource`);
  - charge/EM, gravity, resistance, death/lifesteal, space, chaos, time, memory, nature, observation (effect categories observed in `RuneCastOutcome`).
- TerraLab targets are built by `MaterialLabSliceBody::SpawnCompoundPiece` / `SpawnProceduralTree` with material state + `URunePhysicsComponent`; existing automation gates (`LabRuneTargets`, `LabThermalArea`, `LabRuneLake`, `Terrain.ThermalChain`, etc.) exercise thermal/field/slice logic in fixtures (e.g., `LabRuneTargets`: 6 simulated SLICE sources; star field 293→320.34..338.39 K; Fehu 371.16..443.95 K).
- **FINDING M1 — cut path:** lead `Claw` uses `RuneCutMapping::IsCutRune` + `UnivFractCutTarget` → `SliceRouter::TrySlice` for registered slice bodies / PMC roots; `AGENTS.md` records owner decision: cut path = SLICE (planar split + voxel cap + composition + kerf chips); runtime GC excluded from cut path (GC for shatter, authored/baked separate deferred gate). `TERRA-GROVE-LAKE` historical PIE recorded a 20.844 s stall on a Claw cut and mass discrepancy (`spawn 1408.768 vs router 1287.477 kg`) plus `Actor_8/9 below -1657 cm after 2s` (pieces fell through missing lake/shore collision). So cutting **logic exists and is fixture-tested**, but live cut on grove trees near the lake is **blocked/not accepted** at this HEAD.
- **FINDING M2 — thermal/fracture visual acceptance:** `PIE-CLAW-DIAG` (AGENTS summary) established that under `-nullrhi` flag-grade visual gates can pass with nothing rendered; RHI visual acceptance requires screenshot with object in frame and transform delta. `TERRA-GROVE-LAKE` screenshots exist (`grove9.png`, `grove12.png`, `terrastart.png`, `terracut.png`) but gate is blocked, owner acceptance not claimed. Do not treat fixture green tests as proof that a player sees the effect correctly.
- **FINDING M3 — lake freeze/phase:** `LabRuneLake` fixture (32→0→33 grains, global closure <1e-6 kg) plus `LabLakeIceEnergy`/`LOCAL-LAKE-ICE` pass shows local freeze/thaw energy and phase sync work in automation; `AM-03B` blocked, `AM-03-ENERGY-1` docs discuss freezing production path, and `water-gates.json` has `AM-03B` blocked, `PENDING-PROGRESS-1`, `SPH-PRESSURE-FORM-1` pending acceptance. The player-facing "freeze lake with Isa" may be reachable in principle (world thermal pass applies Isa only to actors tagged `RuneWorldThermalTarget`, and the lake volume itself carries a material body — whether the lake volume has that tag / receives cast heat via direct hit needs runtime verification; **NOT PROVEN** here). Historical `grove-115718.log` mentions Isa on lake, lake freezing, and a huge energy injection anomaly (charged 434988 J vs injection -30067199574016 J; entire lake freezes) — that anomaly is recorded as a blocker; do not promise stable lake freezing gameplay without a fresh RHI scenario run.

---

## 5. Player-facing feedback and failure modes

| Situation | What the player sees/hears (code-level) | Label |
|---|---|---|
| Cast hits valid target, produced effect/cut/world effect | VFX (`ShowDirectImpact`), cast presentation component (if attached/presentation ready), chain cleared (so HUD tray empties), Resonance/Magic/Void numbers update, token trace at hit, target state/material readout changes on next HUD refresh | **IMPLEMENTED / PARTIAL VERIFIED (fixtures)** |
| Cast hits valid target but no effect (e.g., non-reactive floor, non-cut rune lead with no state change) | `bCast=false`: no spend, chain not cleared; Fehu/Isa pre-pass visuals may still appear if those runes were in chain; no explicit "no effect" text. Log line `RUNECAST hit=... effect=0 ...` | **IMPLEMENTED / FINDING** |
| Crosshair hits nothing within trace distance | No VFX/spend/clear; only log `RUNECAST-ABORT nohit...`; no HUD message | **FINDING** |
| Chain too long for current resonance/speed | No VFX/spend; only log Warning `RuneCaster: chain %d exceeds limits...`; no HUD message | **FINDING** |
| Invalid rune magnitude (not reachable via normal UI since UI sets magnitude 1) | Log `RESONANCE: REJECTED_INVALID reason=...`; no HUD | **FINDING** |
| Menu `Apply` cast fails | Menu stays open (because `if (!CastAtCursor()) return;`), no error text; player must guess why | **FINDING** |
| Pawn falls below terrain by >20 m | Teleported to spawn with Warning log `pawn ... below the terrain ... RescueCount=N`; HUD has no rescue message except sudden teleport | **IMPLEMENTED / VERIFIED fixture** |
| Non-pawn body falls through lake bed | Keeps falling; no rescue, no warning to player; may eventually pass kill-Z / float far below; see `TERRA-GROVE-LAKE` / `SIMLOAD-RHI` | **FINDING / NOT PROVEN for current fix** |
| Active menu open | Q aim blocked; Tab closes; GameAndUI switch; mouse cursor visible presumably via GameAndUI | **IMPLEMENTED** |
| HUD debug controls | `Spawn Dummy`, `Cast`, `Clear` visible in HUD for player; Spawn Dummy helper remains exposed | **FINDING (polish/decision)** |

---

## 6. Reachability map (player journey from launch to magic)

```
[Entry]
  Default map = Lvl_IntroRoom (not TerraLab)
  └─ BLOCKED for non-technical player: must open /Game/SangiusTerra/L_TerraLab (editor PIE)
        │
        ▼
[Spawn on terrace at (0,0)]
  HUD visible (RuneTestWidget), sockets default {Fehu, Isa, Raidho, Claw, Gebo}
  Ground cover 176 ISM visual around grove (NoCollision)
  Grove activates within 1500 cm XY (already at spawn): restores zone; spawns 6 targets
        │
        ├─ Movement: WASD/mouse/jump/Shift sprint/C grapple/V or double-Shift dash
        │     └─ works in PIE walk evidence (TERRA-VIS-2/W3b/RENDER-BUDGET)
        │     └─ lake bed collision lifecycle still broken/blocked (LAKE-CONTACT-AUDIT)
        │
        ├─ Aim + Q quick-cast at targets/terrain
        │     └─ at base resonance uses only sockets 1-3 (Fehu/Isa/Raidho)
        │     └─ fire/ice VFX show even if cast not admitted; HUD readout updates on target
        │     └─ hit target (Granite/Basalt/Copper/Acacia): thermal/state outcome via RunePhysics
        │     └─ no-hit/too-long/error: silent (logs only) -> discoverability problem
        │
        ├─ Tab Chain Builder
        │     ├─ build up to 3 runes at base (5 after 30 casts / resonance 100)
        │     ├─ preview Temperature/Entropy/Void/ThermalShock/Fracture
        │     ├─ 5 sockets + 7x7 picker: can install Claw, Gebo, TheOne, Cosmos in any socket
        │     ├─ Apply casts pending chain only (disabled when empty); failure leaves menu open silently
        │     └─ Clear empties pending chain, not sockets
        │
        ├─ Systemic interactions at grove
        │     ├─ Fehu/Isa thermal area: affects all tagged targets within 500 cm of hit (max 16)
        │     ├─ Claw lead: SliceRouter cut on procedural targets / trees (fixture green; RHI live cut blocked evidence)
        │     ├─ Gebo/TheOne/Cosmos: spawn gravity well / star / black hole (world effect, paid only if bCast)
        │     ├─ Resonance: starts 10, +1 per rune per accepted cast, never depletes; Void accrues, decays 1/s timer
        │     └─ Knowledge lead +5 refund; Illusion lead duplicate; penetrating path propagation
        │
        └─ Lake (260 m south along cleared lane)
              ├─ TerraLake actor, visuals/counters, wake/splash on body entry (fixture verified)
              ├─ Liquid collider QueryOnly (no support); ice collider BlockAll on freeze
              ├─ Non-pawn bodies fall through / not reliably supported (LAKE-CONTACT-1 deferred; historical blockers)
              └─ Pawn rescued if below terrain -20 m (fixture verified)
```

---

## 7. Top reality gaps a player would hit first

1. **Launch gap (blocker):** default project map/config does not take a person to TerraLab; no menu/launcher. Expected project map `Lvl_IntroRoom` runs the demo first-person mode, not the terrain lab.
2. **Lake bed gap (blocker for lake play):** bodies cannot be trusted to rest on liquid lake bed; historical PIE evidence shows cut pieces and 200 cubes falling far below `-600 cm`; cause code-level identified in streaming handoff/priority, exact runtime isolation pending. If a player cuts trees/rocks into or near water, pieces can vanish into the void.
3. **Discoverability gap (major):** default Q quick-cast uses only first 3 sockets at base resonance, so default sockets 4 (Claw) and 5 (Gebo) seem dead unless using Tab Chain Builder / socket picker or grinding resonance; failures are silent (log only); Fehu/Isa can show VFX on non-admitted casts.
4. **Menu semantics gap (major):** `Apply` only casts a built pending chain and is disabled when empty; clicking picker permanently mutates sockets; no visible feedback why Apply/Cast failed; menu stays open on failed Apply.
5. **Lake freeze behavior gap (major/unknown):** local ice/thaw fixture works, but historical production freeze anomaly (`terrain-gates` `TERRA-GROVE-LAKE`: charged 434988 J vs injection -30067199574016 J, entire lake freezes) is a known blocker and no current RHI verification was found. Do not advertise freeze-lake as finished.
6. **Cut visual/performance gap (major):** SLICE cut path implemented and fixture-tested; historical PIE Claw cut had a 20.8 s stall and spawn/router mass discrepancy, and downstream pieces fell through missing collision. `PIE-CLAW-DIAG` records runtime GC-fragment invisibility in PIE; current cut path decision is SLICE, RHI visual acceptance of cut pieces is still a gate.
7. **Performance gap (major):** `RENDER-BUDGET` (GI+reflections off, RTX 3060 Laptop) met walking/lake p95 in one run (walk 27.4 ms, lake 19.8–23.6 ms), but `SIMLOAD-RHI` lake/streaming failed and `W3b` walk failed before `PERF-ISM`; post-`PERF-ISM` + post-lake-fix RHI measurement is required. `Lumen` GI caused GPU crash on old driver 616.92; driver 621.47 no crash but cost 3–20 fps with Lumen on; recommended runtime cvars GI/reflection off are a must for the 30 fps target.
8. **Persistence/visual polish gap (moderate):** only `AM-02` copper persistence accepted; visual acceptance of ground cover/lava/water etc. partly evidence-recorded but owner acceptance often pending (e.g., `GROVE-UNDERGROWTH` owner visual pending; `TREE-VIS` pending).

---

## 8. Source/evidence index for this map

- Launch/config: `Game/Config/DefaultEngine.ini`; `Game/Content/SangiusTerra/L_TerraLab.umap`; `StTerrainLabGameMode.cpp`.
- Terrain/lake: `Terrain/StTerrainWorld.cpp`, `StTerrainLod.*`, `StTerrainMaterial.cpp`, `StTerrainLakeVolume.cpp`, `StTerrainLabGameMode.cpp`, `StTerrainLabTargets.cpp`, `Terrain/terrain-gates.json`, `Runes/water-gates.json`, `World/simload-gates.json`.
- Player/input: `Characters/PlayerCharacter.cpp`, `Runes/RuneInputRuntimeBindings.cpp`, `Runes/RuneLoadoutComponent.*`.
- Cast/systems: `Runes/RuneCasterComponent.cpp`, `Runes/RunePhysicsComponent.cpp`, `Runes/RuneMatrix.cpp`, `Runes/RuneEffects.cpp`, `Runes/ResonanceComponent.cpp`, `Runes/RuneCastSpeed.h`, `World/WorldRulesData.h`.
- UI: `UI/ChainBuilderWidget.*`, `UI/RuneTestWidget.cpp`, `UI/RuneHudSubsystem.*`.
- Tests/data/docs: `Terrain/StTerrainLabWaterTests.cpp`, `Terrain/StTerrainLabTargetsTests.cpp`, `Terrain/StTerrainHotLakeContactTests.cpp`, `docs/data/world/*.csv`, `docs/CANON.md`, `docs/SIM-LOAD*.md`, `docs/PIE-CLAW-DIAG-20261130.md`, `docs/NEXT.md`, `docs/STATUS.md`, `docs/HUMAN-QUEUE.md`, `AGENTS.md`.
