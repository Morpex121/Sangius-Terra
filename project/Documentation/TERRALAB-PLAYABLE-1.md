# TERRALAB-PLAYABLE-EXPERIENCE-1 — playable TerraLab slice

Status: pass_pending_owner_acceptance (isolated build + scoped tests + RHI PIE
journey verified; owner acceptance is separate).

Worktree: `C:/Users/Hasee/Desktop/projekt/Game-Playable`
Branch: `terralab/playable-experience-1`
Base commit: `9058f15d` (auto snapshot 2026-12-16 03:30:33).

## What the slice is

`L_TerraLab` (the existing GEN-2 world: terrain chunks, lake, spawn grove,
materials, lighting) now spawns one `APlayableLabDirector` only when the map
name contains `L_TerraLab` (automation test worlds keep their exact actor set).

On the spawn terrace the director builds a small guided laboratory around the
existing world without touching the map asset or the artist material pipeline:

- **Welcome sign + controls** — WASD / mouse / Space, Tab rune menu, 1..5 queue,
  Q cast, Backspace clear, Y auto-clear, F5 save, F6 load journal, R restore sample.
- **Water basin** — real `UMaterialStateComponent` Water body (1 kg lab-basin
  convention, freezable), cast Isa (slot 2) to freeze it. Live readout: phase,
  temperature, solid fraction.
- **Thermal slab + copper sample** — a real 30 cm copper cube (catalog mass,
  fracture suppressed so it melts). Cast Fehu (slot 1) at the copper/at the
  basalt slab to ignite the persistent 1450 K heat slab; the copper heats and
  reaches Liquid at 1358 K. The slab is dormant until the player ignites it.
- **Slice log** — a horizontal wooden compound trunk registered in
  `SliceRouter` (same SLICE path as the grove trees). Cast Claw (slot 4) to cut
  it; the cut goes through `SliceRouter::TrySlice` (no scripted animation),
  ledger mass is logged in the journal, halves can be cut again.
- **Field court** — three light wooden blocks in front of the field sign.
  Gebo (slot 5) opens a real gravity well at the impact point; Raidho (slot 3)
  pushes fixtures; Fehu/Isa give the nearby heat/cold pass.
- **Grove + lake signposts** — point to the existing copper/granite/basalt/acacia
  grove and the lake shore (~190 m south).
- **Guide HUD** (own `UPlayableLabHud`, non-hit-testable panels, bottom/top
  corners): 10 live objectives, live MaterialState table, experiment journal,
  cast feedback (accepted cast or exact refusal reason), controls, play time.
- **Experiment journal / persistence** — `UPlayableLabJournalSave` slot
  `TerraLab_Playable_Journal` carries completed objectives, journal lines and
  play time across F5/F6 and across a map restart. World body changes keep using
  the existing `UZoneStateSubsystem` zone slot (`SaveZone` on F5; grove restore
  already runs on play start). F6 reloads the journal without wiping the world.
- **R restore sample** — trace/nearest playable sample is destroyed and respawned
  fresh (water, copper + dormant slab, log, field block). Progress is not lost.

## Feedback / refusal visibility

`URuneCasterComponent` now broadcasts `OnCastFeedback(bAccepted, LeadRune,
ChainLength, HitActor, Reason, HitPosition)` at every `CastAtCursor` exit
(empty chain, invalid magnitude/length, resonance limit, no controller, no
target in crosshair, room rejection, no effect, accepted). Presentation only:
admission, payment, resonance, physics and existing tests are unchanged. The
Playable HUD/journal shows the reason; the existing `URuneTestWidget` target
readout still shows the aimed material state.

## Input accessibility in the isolated worktree

`/Game/Input` (IMC_Default, IA_Move/Look/Jump) is not tracked content, so an
isolated checkout has no Enhanced Input mappings. `APlayerCharacter` now adds
legacy key-axis fallbacks (WASD, MouseX/Y, Space, 1..5, Q) **only when
`/Game/Input/IMC_Default.IMC_Default` is absent**. In the main project the
authored Enhanced Input path remains the single binding path.

`UChainBuilderWidget::OpenMenu` now shows the mouse cursor and `CloseMenu`
hides it, so the 7x7 rune picker (all runes) is actually clickable.

## Files changed (isolated worktree)

New:
- `Game/Source/Game/Playable/PlayableLabDirector.h/.cpp`
- `Game/Source/Game/Playable/PlayableLabHud.h/.cpp`
- `Game/Source/Game/Playable/PlayableLabJournalSave.h`
- `Game/Source/Game/Playable/PlayableLabTests.cpp`
- `tools/ue/playable_report.py`, `playable_aim.py`, `playable_shot.py`

Modified:
- `Game/Source/Game/Terrain/StTerrainLabGameMode.cpp` (spawn director on L_TerraLab)
- `Game/Source/Game/Runes/RuneCasterComponent.h/.cpp` (OnCastFeedback)
- `Game/Source/Game/Characters/PlayerCharacter.h/.cpp` (fallback input only when IMC missing)
- `Game/Source/Game/UI/ChainBuilderWidget.cpp` (cursor visible in picker menu)
- `Game/Source/Game/Terrain/StTerrainMaterialTests.cpp` (missing direct include
  `Terrain/StTerrainInstances.h` exposed by deterministic unity grouping)
- `Game/Source/GameEditor.Target.cs`, `Game/Source/Game.Target.cs`
  (`bUseAdaptiveUnityBuild = false` in the worktree; same intent as the
  project-local BuildConfiguration.xml, which is ignored in a fresh worktree)

## Physics / canon boundaries

- No solver/governor contract, SPH stepping, SLICE math, mass/temperature
  tolerances, caps, timestep or catalog data changed. Production SPH remains off.
- The water/copper/log samples reuse `UMaterialLabFixture`, `UMaterialLabHeatPad`,
  `MaterialLabSliceBody::SpawnCompoundPiece`, `SliceRouter`, and real
  `UMaterialStateComponent`/`URunePhysicsComponent`; values shown in HUD are read
  from those components, never synthetic test constants.
- No map asset, artist material, Fab content or global config was modified.

## Evidence (session facts, not self-accepted)

Machine-readable: `Game/docs/terralab-playable-gates.json`.
Compact package in the worktree root: `TERRALAB-PLAYABLE-1-evidence/` and
`TERRALAB-PLAYABLE-1-evidence.zip` (5 RHI PIE screenshots with HUD, PIE state
JSON reports, final test report/log, build log).

### Build
- Isolated worktree build `GameEditor Development Win64`: **Result: Succeeded**
  (`C:/Users/Hasee/AppData/Local/Temp/opencode/playable-build-11.log`,
  copy in evidence `build-11.log`).
- Note: a fresh worktree ignores `Game/Saved/.../BuildConfiguration.xml`, so the
  worktree targets also set `bUseAdaptiveUnityBuild = false` (same intent as the
  original project-local config, AGENTS.md §3). This is a build-environment line
  only; no runtime behavior change.

### Scoped automation (nullrhi)
Run `run-playable-20261216-043355`: **8/8 Success**, RESULT=0:
`Game.Playable.GuideSamples`, `Game.Playable.JournalRoundTrip`,
`Game.Terrain.LabNoStrayActors`, `Game.Terrain.LabRuneTargets`,
`Game.Levels.RuneInputSingleBinding`, `Game.UI.ChainBuilder.PickerInstallsRune`,
`Game.UI.ChainBuilder.LockedBelow200`, `Game.UI.ChainBuilder.BlocksAim`.
Report/log copied in evidence (`tests-index.json`, `tests.log`).

`GuideSamples` proves on a fresh test world: 10 objectives, water freezable 1 kg
Liquid, copper 241.92 kg Solid ambient, slab dormant, wooden log registered as
`SliceRouter` compound; `SliceRouter::TrySlice` cuts it, source hidden, objective
6 completes from real cut state, >=2 halves spawned.
`JournalRoundTrip` proves save/load of completed steps, journal lines and play
time.

### RHI PIE (in-viewport, isolated editor)
Monolith MCP connected only after read-only identity check
(`unreal.Paths.project_dir()` = `.../Game-Playable/Game/`, level
`L_TerraLab`). Actions used: `run_python` (execute_file / evaluate_statement),
`start_pie`, `stop_pie`, `pie_inject_input_action` (real Enhanced Input actions
`IA_RuneSlot1/2/4/5`, `IA_CastRune`), `pie_call_function`
(`SaveJournalForPlayer`, `RestoreAimedSampleForPlayer`). No editor write/save of
assets or map.

Observed real state (`report_*.json` in evidence):
- Spawn: 10 objectives, HUD + signs rendered; water T=293K Liquid mass 1.00 kg;
  copper T=293K Solid 241.92 kg; wood log 89.43 kg registered compound; slab
  dormant (`heat_j_per_sec = 0`), 6 TerraTargets untouched.
- Isa x1 on water: **Water T=260.2K Solid ice=100%**; objectives 2,3,5 logging;
  feedback `CAST OK: Isa x1 -> Water [Water T=260K Solid ice=100%]`.
- Fehu x1 near copper slab: slab activated (`HeatJPerSec=1.2e7`); copper rose
  293K → 609K → 907K → 1358K (solid fraction 0.103) → **1457.1K Liquid**;
  objective 4 complete. (The same Fehu area pass thawed the nearby water basin
  to 293K Liquid — real world thermal area behavior; re-cast Isa to refreeze.)
- Claw on the log (aimed above terrain): **CAST OK: Claw x2 -> Biochar
  [Biochar T=399K Solid]**; journal ledger:
  `source 89.435 kg -> pieces 88.841 kg, kerf 0.594 kg, chips 14`; objective 6.
  Screenshot `04_slice_log.png` shows the two halves and chips rendered.
- Gebo at field court: `CAST OK: Gebo x1 -> StTerrainWorld_0`; objective 7.
  Known world behavior: the 40 m well also pulls/ejects nearby simulating lab
  samples (copper flew away); `RestoreAimedSampleForPlayer` (R seam) restored the
  copper at its station anchor (`Actor_19`, [-280,220,15]) and journal logged it.
- Save: `SaveJournalForPlayer` wrote `TerraLab_Playable_Journal.sav` (3340 B) and
  `ZoneState_TerraLab.sav` (6917 B), journal logged `SAVED journal (zone slot
  ok)`; restarting PIE loaded the journal (`Saved journal loaded...`) and
  restored objectives including step 9 (`[2,3,4,5,6,7,9] = true`).
  Test saves were deleted afterwards so the worktree opens a fresh lab.
- Snapshot screenshots in `TERRALAB-PLAYABLE-1-evidence/`:
  `01_spawn_hud.png`, `02_water_frozen.png`, `03_thermal_copper.png`,
  `04_slice_log.png`, `05_restart_loaded.png` (SHOT showui, RHI editor PIE).

### Not verified / limitations (honest)
- **Packaged Development build + standalone launch: NOT_VERIFIED** (not attempted;
  isolated worktree lacks untracked `/Game/Input`, `/Game/Characters` and Fab
  packs; PIE is not a substitute).
- **Legacy keyboard fallback for missing `/Game/Input`** compiled and loads
  without the former `BindAxisKey` ensure (`RuneInputSingleBinding` Success),
  but raw OS WASD/Tab/F5 keypresses were not driven reliably by the headless
  harness; PIE gameplay used Monolith's real Enhanced Input action injection for
  slot/cast and the BlueprintCallable seams for save/restore. In the main project
  the authored Enhanced Input mappings are present and remain the primary path.
- Objectives 0 (move >250 cm), 1 (open Tab menu), 8 (reach lake shore) were not
  completed by the automated PIE session (7/10 completed: 2,3,4,5,6,7,9). The
  menu open/cursor behavior is covered by the existing ChainBuilder UI tests;
  the long lake walk and real keyboard movement remain for owner playtest.
- **Performance p95 of the new HUD was NOT measured** in this session; the
  VISUAL-2 baseline on the same L_TerraLab (without this HUD) was p95 25.27 ms
  (<33.3 ms). HUD updates 5 static text panels every 0.25 s; no physics caps,
  timestep, SPH or SLICE math changed.
- Gebo gravity well flinging lab samples is existing physics; R restores one
  sample at its station anchor (or aimed sample). No physics was altered to hide
  it.
- Known-red REST suite not rerun (out of scope); scoped exact tests above all
  green.
