# SANGIUS TERRA - Project Tracker and Status Board

> **Encoding note:** this file is written in English on purpose. The previous
> revision was authored in Cyrillic and the encoding was lost - every Cyrillic
> character had been replaced by a literal `?` (6096 bytes, pure ASCII), which
> made the file unreadable. Keep all tracker content ASCII-only so the same
> failure cannot recur.

Updated: 2026-11-12 11:05 +05:00
Updated by: Goose (main session)
Owner: Hasee

---

## 1. Project Summary

- **Concept:** Sangius Terra - a AAA-quality AAA-scale RPG. World = rune magic = forge.
- **Stack:** Unreal Engine 5.8, C++ first, Blueprints for UI.
- **Project root:** `C:/Users/Hasee/Desktop/projekt/Game/Game`
- **Game.uproject:** `C:/Users/Hasee/Desktop/projekt/Game/Game/Game.uproject`
- **Engine:** `C:/Program Files/Epic Games/UE_5.8/`
- **Full project context:** `Game/docs/PROJECT-FULL-CONTEXT.md`
- **Game design canon:** `Game/docs/GAME-DESIGN-CANON.md`
- **Roadmap:** `Game/docs/ROADMAP.md`

## 2. Critical Build and Test Rules (do not violate)

1. **Build GameEditor, not Game.** Automation tests live in `UnrealEditor-Game.dll`, not in `Game.exe`. A plain Game build will not pick up automation test changes.
2. **Test files must live in a subfolder.** `MaterialTests.cpp` at `Source/Game/` was NOT picked up by the automation runner. It must be in `Source/Game/Materials/` - now fixed.
3. **One test name at a time.** Wildcard runs (`Game.Materials.*`) frequently match nothing and return RESULT=13 (NO_REPORT). Always use exact test names.
4. **UPhysicalMaterial, do not guess by string.** `MatName.Contains("Stone")` is unreliable. Use `Cast<URunePhysicalMaterial>`.
5. **Never leave a half-written header or source file.** A truncated file = linker error.
6. **Gate status is the source of truth for ownership.** Materials, Magic, Combat, Levels each have their own JSON file.

## 3. Phase Status Board

### Phase 1: Materials - DONE
- M1-M6 all pass. `Game.Materials.Profile` assertion corrected to expect `Liquid` at 2500 K
  (stone melts there; the original expectation of `Solid` was the bug).
- Verified by explicit named test runs, not wildcard runs.

### Phase 2: Magic - DONE
- G1-G6 all pass. G2 (CastPipeline) compiles and provides the environment-adjusted chain,
  overload forwarding and input bindings.
- Verified: `Game.Magic.EnvModifier`, `Game.Magic.CanonicalSpells`, `Game.Magic.Progression`,
  `Game.Magic.SilentOne` - all RESULT=0.

### Phase 3: Combat - DONE
- C1-C4 all pass, Unreal build succeeded.

### Phase 4: Levels - DONE
- L1-L4 all pass: TestRoom, FractureIntegration, CombatIntegration, NPCStub.

### Phase 5: Playable Integration - OPEN (new, see section 7)

## 4. Active Schedulers

| ID | Recipe | Cron | Gate file | Status |
|---|---|---|---|---|
| c1-materials | c1-materials.yaml | */5 min | materials-gates.json | done |
| c2-magic | c2-magic.yaml | */5 min | magic-gates.json | done |
| c3-combat | c3-combat.yaml | */5 min | combat-gates.json | done |
| c4-integration | c4-integration.yaml | */5 min | level-gates.json | done |

All four recipes run every 5 minutes. None currently running or paused.

## 5. Existing Systems

| System | Files | Purpose |
|---|---|---|
| ResonanceComponent | Runes/ResonanceComponent.h/cpp | Channel throughput, void, overload, dragon blood |
| RuneLoadoutComponent | Runes/RuneLoadoutComponent.h/cpp | 5 rune slots, AddSlotToChain |
| RuneCasterComponent | Runes/RuneCasterComponent.h/cpp | CastAtCursor |
| RuneMatrix | Runes/RuneMatrix.h/cpp | ApplyChain, effects, thermal shock |
| RuneEffects | Runes/RuneEffects.h/cpp | 44 runes, effects |
| FieldState | Runes/FieldState.h | 15+ field properties |
| FMaterialProfile | Materials/MaterialProfile.h | 5 material profiles + reactions |
| MaterialStateComponent | Materials/MaterialStateComponent.h/cpp | Phase 1, M1 |
| EnvironmentModifier | Magic/EnvironmentModifier.h/cpp | Phase 2, G1 |
| CastPipeline | Magic/CastPipeline.h/cpp | Cast orchestration (Phase 2, G2) |
| SwordComponent | Combat/SwordComponent.h/cpp | Phase 3, C1 |
| HealthComponent | Runes/HealthComponent.h/cpp | Damage, stagger, death (Phase 3, C2) |
| EnemyComponent | Combat/EnemyComponent.h/cpp | AI states (Phase 3, C3) |
| RuneParkour | Runes/RuneParkour.h/cpp | Phase 3, C4 |
| Physics Room | Runes/RuneRoom*.cpp/h | Fracture, contacts, SI |
| EM | Physics/EMTuning.h, EMTests.cpp | Lorentz, lightning, field clamp |
| Chemistry | Physics/ChemTuning.h, ChemTests.cpp | Oxidation, combustion |
| Enhanced Input | Config/DefaultInput.ini + IA_ assets | Input |
| RuneTestWidget | UI/RuneTestWidget.h/cpp | Rune UI, not yet added to viewport |
| RuneInputRuntimeBindings | Runes/RuneInputRuntimeBindings.h/cpp | Runtime slot key mapping |
| TestRoomGameMode | Levels/TestRoomGameMode.h/cpp | Map-only game mode override |
| PhysicsRoomGameMode | Runes/PhysicsRoomGameMode.h/cpp | SI stand controller, runtime IMCs |

## 6. Build and Test Gotchas

1. Always run the build script; never invoke UBT/UnrealEditor directly by hand.
2. Build: `powershell -ExecutionPolicy Bypass -File C:\Temp\build_ue.ps1`
3. Test: `powershell -ExecutionPolicy Bypass -File C:\Temp\build_ue.ps1 -Tests "Game.X.*"`
4. Exit codes: RESULT=0 OK | 1 build failed | 10 busy | 11 editor running | 12 test failed | 13 no report.
5. If a build failure comes from another phase's code, record `foreign_compile_error` in the
   evidence and set the gate to `blocked`.
6. Gate status is authoritative. Do not start work before the owning gate is `open`.
7. Never change another phase's source code without explicit authorization in the
   gate file. If you need it, document the request in `reason`.

## 7. Phase 5 Diagnosis - Playable Integration Blockers

Date: 2026-11-12. A full inspection of `L_TestRoom` and the rune input chain was performed
using the live editor (level actor dump, blueprint CDO component dump, input mapping context
dump) plus source review. Three real blockers were found. The first three gates below are
the newly opened work items; they are tracked in `Source/Game/Levels/level-gates.json` as
`P1`-`P3` so the existing scheduler picks them up.

### P1 - All level geometry is invisible (OPEN)
- `L_TestRoom` contains 5 `StaticMeshActor`s (floor + 4 walls), all using
  `/Engine/BasicShapes/Cube`. All five have `visible = False`.
- Collision is intact (`BlockAll`, `QUERY_AND_PHYSICS`, static mobility), so the level is
  physically solid but renders as an empty void. This is the reason the playtest reads as
  "nothing is there".
- Fix: set `visible = True` on `StaticMeshActor_0..4` in `L_TestRoom`. Floor scale is
  `20,20,0.2`, walls are `2,2,2` - geometry is present, only visibility was switched off.

### P2 - Player and enemy have no skeletal mesh (OPEN)
- `BP_PlayerCharacter` and `BP_EnemyCharacter` both create a `SkeletalMeshComponent`
  named `CharacterMesh0`, but `skeletal_mesh` is `NONE` on both.
- Result: the character capsule is present and functional, but no body is rendered.
- Available meshes in the project: `/Game/Characters/Mannequins/Meshes/SK_Mannequin`
  (plus the StoneGolem and MageBundle mannequin variants).
- Fix: assign `SK_Mannequin` to `CharacterMesh0` in both blueprints.

### P3 - Rune slot keys are bound twice (OPEN)
- Two independent systems map the same keys:
  1. **Disk** - `/Game/Input/IMC_Default` contains `IA_CastRune <- Q` **and**
     `IA_RuneSlot1..5 <- One..Five`. `/Game/Input/IMC_MouseLook` contains `IA_MouseLook <- Mouse2D`.
  2. **Runtime** - `RuneInputRuntimeBindings` adds the five slot rows again at runtime.
  3. **CastPipeline** - `CastPipeline::BindSlotInputs()` additionally does raw
     `Input->BindKey(EKeys::One..Five, ...)` and `Q` / `MiddleMouseButton` in `BeginPlay`.
- `APlayerCharacter` declares `SetupPlayerInputComponent` as an override but never binds the
  `IA_RuneSlot*` / `IA_CastRune` actions, so the Enhanced Input action layer has no handlers.
- Net effect: one of the layers wins, key presses are handled twice or not at all, and the
  behaviour is not deterministic.
- Fix: pick ONE owner for the slot keys. Recommended: keep the disk `IMC_Default` as the
  single source of truth, bind `IA_RuneSlot1..5` and `IA_CastRune` in
  `APlayerCharacter::SetupPlayerInputComponent`, and delete the raw `BindKey` calls from
  `CastPipeline::BindSlotInputs()` plus the duplicate runtime rows from
  `RuneInputRuntimeBindings`.

### Known gaps (not gated yet)
- `URuneTestWidget` is fully implemented but never added to the viewport, so the rune UI
  (slot labels, chain, thermal shock, field state) is unreachable in-game.
- `APhysicsRoomPlayerController::ApplyGameplayInputContexts` loads `/Game/Input/IMC_Default`
  and `/Game/Input/IMC_MouseLook` at runtime. This must stay consistent with whichever
  layer wins in P3, otherwise the contexts are double-added.
- `DefaultEngine.ini` sets `GameDefaultMap` to `/Game/DemoTemplate/_Core/Lvl_IntroRoom`
  and `GlobalDefaultGameMode` to `BP_FirstPersonGameMode`, while the rune work targets
  `L_TestRoom` with `ATestRoomGameMode`. The playtest map and game mode need to be
  confirmed before the playable integration can be signed off.

## 8. Planet plan and coder reassignment (2026-11-16)

- Planet scale fixed from lore: R = 16 690 km, diameter 33 380 km, g = 25.7 m/s2,
  LOD depth 19 (up to 22), cube edge 19 272 km. Full detail in docs/PLANET-PLAN.md.
- Key physics consequence: a fall through a straight tunnel takes 84 minutes round
  trip (42 min one way) regardless of planet radius, because the period depends only
  on density. Peak speed at the centre is orbital, about 20.7 km/s. The hole is a set
  piece, not a traversal.
- Phase order: A floating origin, B cube-sphere + radial gravity, C chunk streaming,
  D terrain generation, E subtraction-based holes, F biome data assets.
- Phase A starts only after P1-P3 are closed.

### Diagnoses corrected

- P1 (invisible geometry) was WRONG. Live inspection: visible=True, hidden=False,
  override materials assigned, collision QUERY_AND_PHYSICS / BlockAll. A PIE capture
  confirmed floor, walls and blocks render. The black upper half is a missing
  skylight, not a visibility bug. P1 closed; the skylight became gate P4.
- P3 (three input layers) was PARTLY WRONG. UCastPipeline is instantiated only in
  FractureIntegrationTest.cpp via NewObject, never in production, so its raw BindKey
  calls are dead code in game. The real gap was that
  APlayerCharacter::SetupPlayerInputComponent was empty. It now binds
  IA_RuneSlot1..5, IA_CastRune, IA_Move, IA_Look, IA_Jump.
- P2 fixed in C++ (ConstructorHelpers::FObjectFinder assigns SKM_Manny_Simple in both
  native base classes) and in both Blueprints. Build Succeeded 2026-11-16 10:18:22,
  UnrealEditor-Game.dll 5 276 160 bytes.

### Coders reassigned

- c6-playable-room.yaml (job 593163f2, every 5 min): finishes P3 verification, adds
  skylight (P4), removes duplicate PlayerStart and duplicate blocks (P5). Owns
  Source/Game/Levels/ and L_TestRoom.umap only.
- c7-data-assets.yaml (job a27e5784, every 5 min): URuneData and UMaterialData as
  UPrimaryDataAsset, 44 rune assets, 13 material assets, parity tests against the
  hardcoded tables. Owns Source/Game/Data/ and Content/SangiusTerra/Data/.
- Five older jobs (c1-c5 plus the p3/p4/p5 survivors) are paused.

### Housekeeping done

- Nine gate JSONs normalized to BOM-free UTF-8. linkowner-gates.json repaired:
  unescaped Windows backslashes made it unparseable, paths now use forward slashes.
- Recipe files must be UTF-8 without BOM and must not repeat a top-level key. Goose
  rejects both, and Python's yaml.safe_load silently hides the duplicate-key case.


## 9. Materials dataset (2026-11-16)
- Source of truth: docs/data/materials.csv, 487 materials in 18 categories.
- Regenerate and verify with: python docs/data/material_pipeline.py (fails if docs and CSV disagree or a continent has no materials).
- MATERIALS-CANON.md and MATERIALS-TAXONOMY.md describe intent; numbers come only from the CSV.
- Recipe c7 gate D4 requires imported == 487 and an empty failed list.
- Never hand-edit counts in docs; rerun the pipeline instead.

### Dataset scale-up 2026-11-16
- materials.csv now holds 3600 entries: 200 per category across 18 categories.
- Expansion is parametric (docs/data/expand_materials.py): 2-3 real axes per
  category, physics moves within defensible bounds. Every id is unique.
- Lesson: one axis cannot fill a thin category (6 MagicAlloy bases x 3 = 18).
  Three axes give at least 200 everywhere.
- Import must be chunked: 3600 assets is too many for one editor session.
  Recipe c7 D4 imports in batches of 50 and writes a report.

### Wood expansion 2026-11-16
- Wood now 1000 species with per-continent quotas; total dataset 4400.
- gen_wood.py owns the wood category exclusively; expand_materials.py skips it
  because it already exceeds the 200 floor.
- Two bugs caught: StoneBark id collision with the Rock category (renamed to
  StoneBarkTimber), and an unbalanced distribution where Silvana took 853 of 1000.
- Per-species deterministic jitter (+/-12% density) so two oaks are not identical.

## 10. Cast speeds and resonance thresholds (2026-11-16)

- Canon in `docs/CAST-SPEED-CANON.md`. Three speeds: Impulse, Cast, Ritual.
- Chain length is decided by resonance, not by a button:

  | Resonance | Impulse | Cast | Ritual | Unlocks |
  |---|---|---|---|---|
  | < 100 | 2 | — | — | nothing |
  | 100–199 | 4 | 5 | — | cast |
  | 200–399 | 5 | 10 | 15 | ritual + chain menu |
  | 400+ | 6 | 12 | 15 | long chains |

- Speed is resolved from chain length (`ResolveCastSpeed`); the player never picks it.
- At 200+ the five-slot bar stays for combat; a 10–15 slot chain menu is for prep.
- Speed is safe, scale is dangerous: impulses add almost no Void, rituals zero the
  resonance and add 0.05 per rune.
- Required code change: `PendingChain` cap of 5 becomes `GetCastLimits().CastMaxChain`.
- Open: exact thresholds (100/250/600?), ritual interruptibility, menu layout 1×15 vs 5×3.

## 11. Bestiary written (2026-11-16)

- `docs/BESTIARY-CANON.md`: 15 creatures, ecological chains, vulnerability table.
- `docs/BESTIARY-CANON-APPENDIX.md`: origin categories (natural / magical /
  artificial / distorted / symbiotic), 14 plants, 12 animals, 3 symbioses,
  world-state indicators.
- 24 new materials: 21 in `gen_materials_part6.py`, 3 wood species in `gen_wood.py`.
- Dataset now 4402 rows. New entries displaced procedural variants in categories
  already at the 200 ceiling, so the total rose by only 2. Raise `TARGET` in
  `expand_materials.py` to 210 if new species must add on top instead of replace.
- Canon bug found: the appendix credited "Элария", who does not exist. Use
  Лираэль or Алтея.

## 12. Scheduler hygiene (2026-11-16)

- Creating a recipe twice makes two jobs on the same files. Always run
  `manage_schedule action=list` after creating and delete duplicates.
- Active jobs must be exactly one per recipe. Current: 86f8d8dd (C6), 57ec5d0e (C7).
- Recipe YAML must have no BOM and no duplicate top-level keys; Goose rejects both
  with "Invalid YAML recipe" while Python's yaml.safe_load silently accepts them.

