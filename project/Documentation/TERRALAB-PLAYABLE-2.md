# TERRALAB-PLAYABLE-EXPERIENCE-2 — player loop, reset safety, persistence matrix, integration readiness

Status: pass_pending_owner_acceptance (isolated build, 10/10 scoped tests,
manual OS-input 10/10 route, RHI performance windows and persistence matrix
verified; owner acceptance is separate).

- Worktree: `C:/Users/Hasee/Desktop/projekt/Game-Playable`
- Branch: `terralab/playable-experience-1`
- HEAD before this gate: `09216ab0` (TERRALAB-PLAYABLE-EXPERIENCE-1)
- HEAD after: the commit containing this document (see `git log -1`)
- Master audit: `master` was still `9058f15d` at audit time (not modified).
- `terralab/visual-tree-1b` (`d33a5cdd`) not modified, read-only diff audited.

## 1. Build and scoped tests

Build: `GameEditor Development Win64` **Result: Succeeded**
(`C:/Users/Hasee/AppData/Local/Temp/opencode/p2-build-3.log`, 64.16 s;
copy in `TERRALAB-PLAYABLE-2-evidence/build-final.log`).

Final scoped automation (nullrhi), `run-p2final-20261216-060930`:
**10/10 Success, RESULT=0**
(`Game/Saved/Automation/run-p2final-20261216-060930/index.json`,
`Game/Saved/Logs/Tests-playable2-final-20261216-060930.log`):
- `Game.Playable.GuideSamples` (regression from P1)
- `Game.Playable.JournalRoundTrip` (regression from P1)
- `Game.Playable.ResetSafety` (**new**)
- `Game.Playable.ObjectiveStateSources` (**new**)
- `Game.Terrain.LabNoStrayActors` (regression)
- `Game.Terrain.LabRuneTargets` (regression)
- `Game.Levels.RuneInputSingleBinding` (regression)
- `Game.UI.ChainBuilder.PickerInstallsRune`, `LockedBelow200`, `BlocksAim` (regression)

`ResetSafety` proves in a fresh test world: cut log lineage capture; R reset
removes source + every tracked half/chip (`MaterialLabSlicePiece==0`),
new log is a registered intact compound, repeated R keeps one source; frozen
water reset returns one ambient 1 kg Liquid body; heated + displaced copper +
active gravity well reset returns one ambient Solid copper at the anchor,
slab dormant, feedback names active field; externally destroyed copper is
recreated from its anchor; field block reset keeps three field props.
`ObjectiveStateSources` proves objectives 0,2,4,5,6,7,8 complete from state
(pawn displacement, pending chain, copper temperature, water solid state,
hidden log, existing gravity well, pawn-to-lake distance), not from key facts.
Objectives 3 (accepted cast from real `URuneCasterComponent` outcome) and 9
(actual `SaveGameToSlot` success) are proven in the PIE reports below;
objective 1 is proven in the manual OS-input PIE run (menu open state).

## 2. Ten objectives — audit matrix

All 10 were completed through real OS input in the focused PIE session
(`m16_lake.json` objectives array all true; see §4 for the input route).
Type: `OS` = physical Win32 keyboard/mouse events; `MCP` = Monolith Enhanced
Input injection; `SEAM` = direct BlueprintCallable call.

| # | Objective | Trigger / source of truth | What player sees | Reproduction | Evidence |
|---|---|---|---|---|---|
| 0 | Explore terrace | `Pawn` horizontal distance from spawn > 250 cm (`EvaluateObjectives` poll) | checklist mark + journal line | OS W held 1.5 s -> pawn x 777.04 | manual `m02_after_W.json`, `m07_back.json`; unit `ObjectiveStateSources` |
| 1 | Open rune menu | `ChainBuilderWidget->IsMenuOpen()` state poll | picker overlay, visible cursor, checklist mark | OS Tab (opens), Tab again (closes; mouse/W control returns) | `m04_tab00000.png`, `m05_menu_closed.json`; UI tests `PickerInstallsRune`/`LockedBelow200`/`BlocksAim` |
| 2 | Queue rune | `Loadout->GetPendingChain().Num() > 0` (`OnChainChanged` + poll) | rune appears in chain tray / menu cell | OS key 2 or 1/4/5 | unit `ObjectiveStateSources`; manual `m10_water_cast.json` |
| 3 | Cast accepted | `URuneCasterComponent` accepted outcome (`OnCastFeedback bAccepted`) on a real target/effect, not raw Q | `CAST OK` feedback, VFX/target state change | OS 2+Q on water -> Isa x1 -> Water 260K Solid ice=100% | manual `m10_water_cast.json`; rejected casts show `CAST FAILED` + tip (manual `m12_slice.json`) |
| 4 | Heat copper | `CopperSample` `MaterialState` T > 296 K or phase Liquid / sf<0.999 | live table T rises; copper reaches 1457.1 K Liquid | OS 1+Q at copper/slab -> slab active 12e6 J/s | manual `m11_heat_cast.json`; matrix `q02_saved.json` T=1457.8 Liquid; unit `ObjectiveStateSources` |
| 5 | Freeze water | water `MaterialState` SolidFraction<=0.55&T<290 or Solid&T<286 | ice% -> 100%, phase Solid | OS 2+Q on water basin | manual `m10_water_cast.json` T=260.2K Solid ice=100%; unit `ObjectiveStateSources` |
| 6 | Slice log | `LogSample->IsHidden()` state after real `SliceRouter::TrySlice` (objective no longer completed in feedback) | log retires, halves + kerf chips visible, ledger journal line | OS Claw 4+Q aimed at log body | manual `m13_slice_ok.json` Claw x1 -> Biochar, lineage 11; matrix `q02_saved.json` pieces 16/chips 14; unit `GuideSamples`/`ResetSafety` |
| 7 | Field effect | poll: any live `AGravityWellActor` OR field block displaced >40 cm from anchor (objective no longer completed in feedback) | gravity well appears / block pushed, checklist mark | OS 5+Q at field court -> Gebo x1 | manual `m14_field.json`; unit `ObjectiveStateSources` |
| 8 | Reach lake shore | `Pawn` horizontal distance to lake center < 8000 cm | shore/lake in view, checklist mark | OS mouse yaw to south + Shift+W 13 s -> pawn (531.6, -18759.3) | manual `m16_lake.json` all 10 true |
| 9 | Save journal | `UGameplayStatics::SaveGameToSlot` returns true; file on disk | `SAVED: journal/guide ...` feedback + journal line | OS F5 (manual); SEAM F5 in matrix | manual `m15_save.json`; matrix `q02_saved.json` files 3082 B + zone 6917 B |

Freedom of order: no objective gates another; hint suggests the first undone
step but states "stations can be done in any order".

## 3. Player-loop changes

- New HUD **NEXT HINT** panel (`PlayableHint`, non-hit-test): suggested step +
  expected observable outcome + short try-it tip, without prescribing the exact
  rune key for stations; optional combo line: freeze basin then heat nearby and
  watch the real thermal area pass thaw it (not required, no new physics).
- Objective titles reworded to outcomes (explore/queue/heat/freeze/slice/field/
  lake) while preserving indices and 10-count contract.
- Failure feedback made noticeable (font 13, warning color) and actionable:
  no-target, no-effect, chain-too-long, invalid/empty chain, resonance-recovery
  tips appended to the real refusal reason.
- Free lab order preserved; no NPC, story, new rune, quest framework or solver.
- Reset wording everywhere is explicit: `LAB RESET (service, not a physics
  rollback)`; save wording separates journal/guide from existing zone slot and
  states Playable samples are session-only.

## 4. Input verification (separate paths)

### Stock / fallback separation
- Isolated worktree lacks untracked `/Game/Input/IMC_Default`; the fallback in
  `APlayerCharacter` binds legacy keys **only** when that asset is absent.
  Verified: `RuneInputSingleBinding` green (exactly one Enhanced Input action
  binding per rune slot, no `BindAxisKey` ensure). In the main project (IMC
  present) the fallback is not bound, so no double binding; authored Enhanced
  Input remains the single path.
- **Stock Enhanced Input live path in main project: NOT_VERIFIED here**
  (content not tracked in worktree). Existing unit `RuneInputSingleBinding`
  is green; owner should confirm one IMC live pass in the main project.
- **Fallback live path: PASS via physical OS events.** All 10 objectives were
  completed through real Win32 keyboard/mouse events sent to our own focused
  editor window (no MCP input injection, no direct function calls):
  W held 1.5 s -> move; mouse relative aim -> water/copper/log/field/south;
  Tab open/close menu (cursor picker visible); Backspace clears failed chain;
  keys 2, 1, 4, 5 + Q; F5 save; Shift+W sprint 13 s to lake shore.
  Reports: `m02..m16_lake.json` (all 10 true), screenshot
  `m04_tab00000.png` (menu + hint HUD).
  Physical F6 and physical R were also verified in the matrix/perf sessions:
  F6 reloaded journal only; R reset copper at station (journal
  `LAB RESET (service...)`).
- AIM note: MCP was used read-only to record rotation/report state and
  physical mouse steps were calibrated against it; objective completion was
  always produced by the game's own input path.

## 5. Persistence matrix (F5 -> change -> F6 -> restart)

Definitions fixed in UI/docs:
1. **Progress/journal** (`UPlayableLabJournalSave`, slot
   `TerraLab_Playable_Journal`): completed guide steps, journal lines, play
   time. F5 writes; F6 loads the journal/guide snapshot only.
2. **Existing world save** (`UZoneStateSubsystem` zone slot): unchanged existing
   scope — TT5_Copper line only (`ZoneState_TerraLab.sav`); F5 calls
   `SaveZone` best-effort. No new serializer/format added.
3. **Lab reset** (R): explicit non-conservative service operation; recreates
   one sample at its station, deletes its cut lineage; not a physics rollback.

PIE matrix evidence (fresh PIE per row set, `TerraPlay2/q01..q05.json`,
`p01..p15` supporting runs; matrix run used MCP aim/Enhanced-Input injection
for cast setup, MCP seams for F5/F6/R and programmatic pawn teleports to select
stations — clearly distinct from the physical OS manual run):

| Field | q01 before F5 | q02 F5 saved | q03 after F5 changes (R log, R copper, R water) | q04 F6 load journal | q05 PIE restart |
|---|---|---|---|---|---|
| Journal lines | 11 lines incl. slice ledger | 11 lines + SAVED line | 11 + SAVED + Explore + 3 LAB RESET lines | restored to saved lines + F6 reload line (LAB RESET lines gone) | saved lines + `Journal loaded: 6/10 ...` |
| Objectives | 2,3,4,5,6 true | +9 true (6/10) | +0 true (7/10; 0 from pawn position) | saved [2,3,4,5,6,9] loaded (+0 re-derived from current pawn position) | loaded [2,3,4,5,6,9] (6/10) |
| Copper sample | Actor_1 1427.8 K Liquid | Actor_1 1457.8 K Liquid, pad 12e6 | Actor_547 294.9 K Solid at anchor, pad 0 | Actor_547 unchanged, pad 0 | fresh Actor_1 293 K Solid at anchor, pad 0 (saved liquid NOT restored) |
| Water | Actor_0 301.8 K Liquid | Actor_0 360.2 K Liquid | Actor_548 314.6 K Liquid (fresh body) | Actor_548 (not rolled back) | fresh Actor_0 293 K Liquid (saved hot state NOT restored) |
| Cut log | Actor_2 hidden, pieces 16/chips 14 | Actor_2 hidden, pieces 16/chips 14 | Actor_376 fresh intact at anchor, lineage 0, pieces/chips 0 | Actor_376 unchanged intact | fresh Actor_2 intact at anchor, pieces/chips 0 |
| Fields/lineage | lineage 16 | lineage 16 | lineage 0; no orphan pieces/chips; hash no active gravity wells (none cast) | unchanged | lineage 0; no active wells (ephemeral) |
| Grid zone TT5_Copper | Actor_18 T=327.8 K (heated by Fehu) | 333.2 K; ZoneState_TerraLab.sav 6917 B written | 356.5 K (live) | 362.4 K (unchanged by F6) | restored non-ambient 366.8 K (fresh default is 293.0 K) |
| Save files | none | Journal 3082 B + ZoneState 6917 B | same files | same | same files |

Conclusions:
- F5 persists journal/guide; existing zone slot is best-effort and limited to
  TT5_Copper line. F6 reloads journal/guide **only** — it never rolls world
  bodies, sample phases, cut pieces/chips or heat pad back. Restart restores
  the journal/guide and the existing zone's TT5_Copper state; Playable samples
  are fresh for the new session. Full physical persistence is NOT implemented;
  see handoff `TERRALAB-PLAYABLE-2-PERSISTENCE-HANDOFF.md`.
- F6 clears in-memory objective marks to the saved snapshot, then the polling
  evaluator re-derives state-based objectives from the current world/pawn
  (e.g. objective 0 re-derived after programmatic pawn movement); this is
  expected because F6 does not touch world state.
- Observed existing-world anomalies recorded honestly: hot water at ~373 K did
  not respond to Isa x1 in the matrix run (T stayed 373 K, no phase change);
  water temperature also drifted between reports; TT5_Copper temperature
  evolved after restore. These are existing material/thermal behaviors outside
  the Playable layer, not hidden by the UI.

## 6. Reset invariants (R)

`R` now selects a station by aimed sample/piece OR nearest station ANCHOR
(so displaced, cut or externally missing samples can be reset). It destroys the
old body with collision/physics retired first, spawns a fresh sample at its
anchor, removes tracked log lineage (all cut generations + chips), resets the
heat slab to dormant and clears its old heated weak references naturally.
Feedback/journal explicitly labels it `LAB RESET (service, non-conservative
matter recreation)`; active gravity well adds "may still be affected" warning.
Journal/objectives progress is not cleared (independent from world reset).

Verified cases:
- initial water/copper/log/field: ResetSafety unit + PIE p13/p14/p15.
- heated copper + active slab: PIE q03/p15 -> 293 K Solid, pad 0, one source.
- frozen water: ResetSafety unit -> one fresh 1 kg Liquid body; PIE q03.
- displaced copper: unit (far-away actor) recreated at anchor.
- cut log: unit + PIE q03/p09 -> hidden source + tracked pieces/chips removed,
  new registered intact compound, lineage 0, MaterialLabSlicePiece count 0,
  only one log source; repeated R keeps one source; no duplication.
- missing object (externally destroyed copper): unit recreates from anchor.
- active gravity field: unit reset succeeds, feedback warns active field;
  recreated sample remains subject to real physics (no force disabled).
- restart: R result is not persisted (Playable samples fresh next session by
  current contract); zone TT5_Copper independent.
- registration/leak: SliceRouter compounds are weak-keyed and pruned by the
  existing registration sweep; ResetSafety asserts actor count 0 and new log
  `IsCompound`; no strong stale references are kept by the director after
  reset (LogLineagePieces cleared).

Transient defect found and fixed in this gate: in PIE a respawned copper cube
fell through the world when reset immediately after a harness teleport while
the old collider was still active; `PlayableRetireActor` now disables old
physics/collision before destruction, and copper reset is stable at its anchor
(p13/p14 and q03). The log also slowly rolled ~2 m downhill over a long session;
it now has linear damping 2.0 / angular damping 6.0 and stays at its station
anchor (q05 log loc 125.67,430,22.56; manual 13 s/20 s checks visible).

## 7. RHI performance (own editor session, RTX 3060 Laptop 6 GB)

Conditions: UE 5.8 editor in-viewport PIE, D3D12 RHI (not NullRHI), `L_TerraLab`,
editor window 1524x1100 (game viewport same layout as VISUAL-2 ~1510x924;
`r.ScreenPercentage=100`; perf JSON resolution field was null because the
script's viewport size API returned no value; reported honestly), `r.VSync=0`,
`t.MaxFPS=0`, Lumen GI/reflection CV 0, default engine 30 FPS budget
`p95 <= 33.3 ms` (CANON.md ~line 965: 30 FPS = 33.3 ms; SIM-LOAD.md §frame
budget). Warmup 10 s + measure 30 s per scenario, wall-clock Slate post-tick
intervals (`tools/ue/playable_perf.py`). HUD toggle calls
`SetGuideHudDiagnosticsVisible(false)`: collapses Playable HUD and skips
`RefreshPanels` text builds (same world/camera, safe diagnostic only; existing
Rune HUD untouched). Active scenario prep: Isa water, Claw log, Fehu copper
slab all accepted (prep [true,true,true]), 25 s settle before windows.

| Scenario | frames n | p50 ms | p95 ms | p99 ms | max ms | >33.3 ms |
|---|---|---|---|---|---|---|
| calm HUD off | 1739 | 16.831 | 20.641 | 27.949 | 87.878 | 11 (0.63%) |
| calm HUD on | 1784 | 16.680 | 18.579 | 20.096 | 70.587 | 3 (0.17%) |
| active HUD off | 1606 | 17.685 | 25.077 | 36.904 | 112.390 | 26 (1.62%) |
| active HUD on | 1708 | 17.046 | 21.451 | 29.036 | 80.137 | 9 (0.53%) |

All four scenarios meet p50/p95 budget (p95 <= 25.08 ms < 33.3 ms). HUD
contribution is within run noise on p50 (~-0.18/-0.64 ms lower when on) and
not a systematic regression; p99 in active off (36.9 ms) was higher than on
(29.0 ms) while max spikes existed in both states (70-112 ms), consistent with
editor/GC hitches rather than HUD. HUD peaks cannot be isolated from
process-level hitches in this in-viewport editor harness; no quality/physics
setting was changed to pass. Prior VISUAL-2 baseline without this HUD is not
used as this gate's evidence. Packaged GPU VRAM budget not re-measured here;
nvidia-smi reported adapter 2557 MiB used idle with editor open (not a PIE peak
budget claim).

## 8. Packaged Development + standalone smoke

**NOT_VERIFIED.** Isolated worktree lacks untracked `/Game/Input`,
`/Game/Characters` and Fab packs required by the project's default content;
package attempt was not made to avoid ghost-content cook and shared-slot
conflict. Owner instruction: in the integrated main checkout (all content
present, no other editor/UBT), run `UnrealEditor-Cmd.exe Game.uproject -run=Cook ...`
then `BuildCookRun -clientconfig=Development -platform=Win64` (or editor's
Development package), launch the packaged exe standalone, press PIE-equivalent
route (WASD/Tab/1-5/Q/F5/F6/R), verify journal file and windowed UI.

## 9. Integration readiness (read-only audit)

- Master `master` stayed at `9058f15d`; own branch based on it + `09216ab0` +
  this gate commit. No merge/cherry-pick to master.
- `terralab/visual-tree-1b` (`d33a5cdd`) touches `Levels/MaterialLabSliceBody.cpp`
  only by appending `TreeCanopyOverlay::TryAttach` inside `SpawnProceduralTree`
  (our Playable code calls `SpawnCompoundPiece`, unchanged signature) and
  `Terrain/StTerrainLabTargets.cpp` (outline stencil tag on overlay parts).
  No file overlap with our modified/added source files; semantic overlap only
  both run in `L_TerraLab` (our director adds signs/samples, visual branch
  changes grove trees) — no conflict expected, do not pull its code.

### File/symbol intersection table

| File | Our change | Symbols / risk | Integration note |
|---|---|---|---|
| `Terrain/StTerrainLabGameMode.cpp` | include Playable header; spawn `APlayableLabDirector` only when `MapName.Contains("L_TerraLab")` after pawn placement | `StartPlay` tail; tests LabNoStrayActors unaffected (gate) | low conflict; keep map-name gate so tests/other maps get no director |
| `Runes/RuneCasterComponent.h/.cpp` | add `OnCastFeedback` + `OnCastRequested` dynamic multicast; broadcast request at start and feedback at every exit | `CastAtCursor` plumbing only; admission/payment/physics untouched | medium touch-point; tests green; any other cast changes must preserve broadcasts |
| `Characters/PlayerCharacter.h/.cpp` | constructor tick enable; `Tick` fallback poll; legacy fallback bindings gated by missing `IMC_Default` | `APlayerCharacter` input; main project IMC present -> fallback inactive | low semantic risk; if other branch edits input/bindings, merge carefully |
| `UI/ChainBuilderWidget.cpp` | `bShowMouseCursor=true` in OpenMenu, false in CloseMenu | cursor input mode only | tiny/low risk |
| `Terrain/StTerrainMaterialTests.cpp` | direct `#include "Terrain/StTerrainInstances.h"` | fixes standalone unity-grouping compile | keep in integration diff (necessary include, no assertion change) |
| `Playable/*` (new) | director, HUD, save class, tests, tools | new namespace; activation only via GameMode gate on L_TerraLab | self-contained; add to integration diff |
| `Game.Target.cs`, `GameEditor.Target.cs` | `bUseAdaptiveUnityBuild=false` | build-environment only, no runtime behavior | **can be excluded from recommended integration diff**: main project already has project-local build setup; our worktree needed deterministic grouping before the `StTerrainMaterialTests` direct include was added. Runtime correctness does not depend on it. If main adaptive build still isolates a file, fix include (as done) or rely on main `BuildConfiguration.xml`; keep these lines out of the feature diff. |
| `Game/docs/TERRALAB-PLAYABLE-2*.md`, gates, tools | documentation/evidence | none | include docs; evidence dir untracked/zip separate |

### Data/bindings/saves ownership
- New bindings/data belong only to Playable layer: actors tagged `Playable*`
  (incl. `PlayableLogPiece`, `PlayableField0..2`), `UPlayableLabJournalSave`
  slot `TerraLab_Playable_Journal`, HUD `UPlayableLabHud`, `OnCastFeedback/
  OnCastRequested` delegates consumed only by `APlayableLabDirector`.
- Activation guard: `StTerrainLabGameMode.cpp` only spawns director when
  `World->GetMapName().Contains(TEXT("L_TerraLab"))`; no default game mode,
  engine config, map asset or other level touched.
- No new persistence format: existing `UZoneStateSubsystem`/zone file unchanged;
  journal is a separate USaveGame (progress only). Full world persistence of
  Playable samples is deliberately left as a handoff, not silently claimed.

## 10. Gate statuses

- **PLAYER_LOOP: PASS** — hints/expected outcomes/error tips/free order/optional
  combo in HUD; 10/10 objectives completed via real OS input.
- **RESET_SAFETY: PASS** — explicit non-conservative service reset; cut lineage
  removed; no duplication/orphans; missing/moved/heated/frozen/active-field
  cases verified (unit + PIE); transient reset/physics issues fixed.
- **JOURNAL_PERSISTENCE: PASS** — F5 writes/restart loads journal+guide; F6
  loads journal snapshot only.
- **WORLD_PERSISTENCE: PARTIAL** — existing zone slot best-effort restores
  TT5_Copper state across restart; Playable samples/fields/cut lineage are
  session-only; handoff prepared (no parallel serializer/format change).
- **INPUT_MANUAL: PASS (fallback in isolated worktree; physical OS 10/10 route)**
  — stock Enhanced Input path in main project **NOT_VERIFIED** here because
  `/Game/Input` assets are untracked/absent; unit single-binding green.
- **HUD_PERFORMANCE: PASS** — p95 <=25.08 ms across calm/active HUD on/off
  (30 s windows, warmup 10 s); HUD effect within noise; peaks documented.
- **PACKAGED_SMOKE: NOT_VERIFIED** — missing untracked project content in
  isolated worktree; owner instructions included.
- **INTEGRATION_READINESS: CONDITIONAL** — master/other branches untouched,
  diff intersections audited, visual-tree semantic overlap inspected; conditions:
  keep `StTerrainMaterialTests` include, drop/verify `Game*.Target.cs` in main
  build environment, owner/manual Enhanced Input pass in main project, and
  decide persistence handoff scope before claiming full persistent lab.

## 11. Evidence package

`TERRALAB-PLAYABLE-2-evidence/` and `.zip` in worktree root:
- `m*.json` + `m04_tab00000.png` (manual physical OS 10/10 route),
- `q01..q05.json` + `p*.json` (clean persistence matrix + restart + reset),
- `perf_calm.json`, `perf_active.json` (RHI HUD on/off measurements),
- `p2_spawn_hud00000.png` (new HINT HUD), `build-final.log`,
  final tests index/log.
Pinned evidence paths inside worktree:
`Game/Saved/Automation/run-p2final-20261216-060930/index.json`,
`Game/Saved/Logs/Tests-playable2-final-20261216-060930.log`,
`Game/Saved/TerraPlay2/`.

## 12. Owner short manual route (expected results)

Start PIE in `L_TerraLab`:
1. WASD/mouse/Space move — objective 0 marks after leaving spawn >2.5 m.
2. Tab — rune picker opens with cursor; Tab closes and mouse/W control returns.
3. Aim water basin (left/south of spawn), press `2` then `Q` — `CAST OK: Isa
   -> Water`, water becomes Solid ice~100% at ~260 K; objectives 2,3,5.
4. Aim copper sample/slab (right/north of spawn), press `1` then `Q` — slab
   `ACTIVE`, copper heats and reaches Liquid at 1358 K; objective 4.
5. Aim log body slightly above ground (north/right), press `4` then `Q` —
   halves + chips appear, journal slice ledger, log retired; objective 6.
6. Aim field court (south/right), press `5` then `Q` — gravity well; objective 7.
7. Press `F5` — `SAVED: journal/guide ...`; objective 9. Press `F6` — journal
   reloads, world bodies do NOT roll back.
8. Face south (lake sign), hold Shift+W ~13 s — objective 8 at shore.
9. Press `R` near a station — `LAB RESET (service, not a physics rollback)`:
   one sample recreated, slab dormant, cut pieces/chips removed.
10. Restart PIE — journal/guide returns; Playable samples are fresh ambient;
    only existing zone TT5_Copper state is restored from the zone slot.
