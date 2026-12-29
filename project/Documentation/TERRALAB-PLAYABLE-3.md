# TERRALAB-PLAYABLE-EXPERIENCE-3 — objective evidence, combined experiment, semantics and handoff

Status: `pass_with_perf_inconclusive_pending_owner_acceptance` (isolated build,
12/12 scoped tests, physical OS 10/10 route, real combined freeze->thaw
experiment, and F5/F6/R semantics verified; repeated P3 performance run was
contended and is reported honestly as INCONCLUSIVE; owner acceptance is
separate and NOT claimed).

- Worktree: `C:/Users/Hasee/Desktop/projekt/Game-Playable`
- Branch: `terralab/playable-experience-1`
- HEAD before this gate: `4533b14b` (TERRALAB-PLAYABLE-EXPERIENCE-2)
- HEAD after: the commit containing this document (see `git log -1`)
- Master audit: `master` remained `9058f15d` (not modified).
- Other refs audited read-only: `terralab/visual-tree-1b` `d33a5cdd`,
  `terralab/visual-material-trial-1` `d566ab27`, `terralab/blender-rd-2`
  `e461ea12`, `terralab/wgs-genesis-foundation-1` `44402056`,
  `terralab/wms-01a` `d23d46ce`, `terralab/wms-01b` `86cd310d`.
- No merge, push, cherry-pick or branch mutation into master or any foreign
  worktree. WMS worktree read only.

## 1. What P2 was missing and what P3 changed

P2 was honest about its limits: objectives 4/5 could pass from state drift
alone, objective 6 only needed a hidden log, objective 7 accepted a live
gravity well with no block displacement, the optional thermal combo was text
only, HUD panels mixed history and live state, and save feedback hid whether the
existing zone slot was actually written. P3 closes those gaps:

1. **Stronger objective evidence**
   - Objective 4 (heat copper): requires an accepted `Fehu` cast whose target
     or 500 cm thermal area touched the copper sample, and then `DeltaT >= 5 K`
     above the recorded start temperature, or Liquid phase, or partial melting
     with positive delta. Ambient drift alone cannot complete it.
   - Objective 5 (freeze water): requires an accepted `Isa` cast touching the
     basin/area and an actual frozen state (SolidFraction <= 0.55 and T < 290 K,
     or Solid and T < 286 K). A synthetic frozen state without Isa touch does
     not complete it.
   - Objective 6 (slice log): requires the real SliceRouter cut (log hidden),
     at least 2 live tagged lineage products, and a closing slice ledger:
     `pieces + kerf == source` within relative tolerance 1e-4 and source/pieces
     > 0. Hidden log alone or cut without captured lineage does not complete it.
   - Objective 7 (field block): requires an accepted `Gebo` or `Raidho` cast,
     a pre-cast snapshot of all field props, and at least one live field block
     moved > 25 cm from its pre-cast position. A live gravity well alone does
     not complete it.
   - Objectives 0-3 are retitled Training; 8 Explore; 9 Housekeeping. The
     10-objective count and free order are unchanged.
   - New strict map gate `PlayableLabMapGate.h`: only exact `L_TerraLab`
     (optionally `UEDPIE_<digits>_L_TerraLab`) activates the Playable director;
     similar names (`L_TerraLab2`, `L_TerraLab_Test`, `MyL_TerraLab`,
     `X_L_TerraLab`, wrong case) are rejected. `StTerrainLabGameMode.cpp` now
     uses this predicate instead of `Contains("L_TerraLab")`.

2. **One real combined experiment (optional, not a new objective)**
   - Real state machine `Idle -> Frozen -> Complete`: freeze fresh basin water
     with a real Isa cast while frozen-aware pre-cast snapshot exists, then cast
     a heat rune near the basin while it is frozen; the existing 500 cm world
     thermal area pass thaws it to Liquid. HUD telemetry and journal record
     each step; R on water resets to repeat. No new solver, magic value, or
     lower-layer physics was added.

3. **UI separation**
   - `UPlayableLabHud::SetPanels` now takes eight panels: compact guide/journal
     history, live telemetry, next hint, experiment journal, feedback, status,
     controls. Guide header says marks are history, not proof of live matter;
     telemetry header says current session; R wording says matter changes and
     guide/journal history is kept.

4. **Separate save / journal / reset semantics**
   - F5 always attempts `UPlayableLabJournalSave`; existing `TT5_Copper` zone
     slot is best-effort via `UZoneStateSubsystem::SaveZone`. Feedback has three
     distinct outcomes: full `SAVED`, `PARTIAL SAVE` (journal written, zone slot
     not written and why), `SAVE FAILED`. Journal success != zone success and
     neither is a world rollback. Objective 9 completes on journal save success;
     partial save is explicit warning feedback, not a silent green success.
   - F6 reloads journal/guide history only; live world bodies are unchanged and
     not rolled back. Restart auto-load likewise restores history marks only;
     Playable samples are fresh session bodies.
   - R is still an explicit `LAB RESET (service, not a physics rollback)`:
     non-conservative matter recreation of one station, cut lineage removal,
     slab dormancy, active-field warning; guide and journal history is kept.
   - `ResetSafety` extended: repeated cut of a playable half grows lineage;
     reset removes every generation and chips; a foreign object tagged
     `MaterialLabSlicePiece` is not deleted by reset; externally destroyed log
     is recreated at station anchor and registered.

5. **WMS / integration handoff**
   - Read-only audit of `Game-WMS-01A/docs/WMS/WMS-01A/WMS-CONTRACT-CANDIDATE.md`
     at `d23d46ce` (explicitly DRAFT / NOT RATIFIED / NOT IMPLEMENTED / NO
     RUNTIME INTEGRATION; copper `TT5_Copper` scope only). No WMS files changed.
     Consumer requirements/questions/identity distinctions added to
     `TERRALAB-PLAYABLE-2-PERSISTENCE-HANDOFF.md` (P3 update) without ratifying
     any contract.
   - AM/thermal observations handed off read-only in
     `TERRALAB-PLAYABLE-3-AM-THERMAL-HANDOFF.md`; no thermal/material code
     changed.

## 2. Build and scoped tests

- Final build: `GameEditor Development Win64` **Result: Succeeded**
  (`p3-build-3.log`, 36.65 s; copy `TERRALAB-PLAYABLE-3-evidence/build-final.log`).
  Early build attempts exposed a variable-name typo (`PreCastWaterFrozen` vs
  `bPreCastWaterFrozen`) and test-harness assertions that needed causal test
  seams; all were fixed before the final clean build. No assertion was weakened.
- Build without `Game*.Target.cs`: **verified safely.** Both
  `Game/Source/Game.Target.cs` and `Game/Source/GameEditor.Target.cs` were
  temporarily checked out from `master` (removing the two
  `bUseAdaptiveUnityBuild = false` additions), `GameEditor Development Win64`
  built **Result: Succeeded** in 200.79 s (`p3-build-notarget.log`; copy
  `build-notarget.log`), then the branch versions were restored with
  `git checkout HEAD --` and diffed clean. Both this worktree and the main
  checkout have `Game/Saved/UnrealBuildTool/BuildConfiguration.xml` setting
  `bUseAdaptiveUnityBuild=false`, so the effective unity grouping was identical;
  this supports excluding the Target.cs lines from the recommended feature diff
  while keeping that project-local BuildConfiguration.xml dependency explicit.
- Final scoped automation (nullrhi), report
  `Game/Saved/Automation/run-p3b-20261216-063555/index.json`, log
  `Game/Saved/Logs/Tests-playable3b-20261216-063555.log`: **12/12 Success,
  0 errors**:
  - `Game.Playable.GuideSamples`
  - `Game.Playable.JournalRoundTrip`
  - `Game.Playable.ResetSafety` (extended repeated-cut / foreign-object / missing-log coverage)
  - `Game.Playable.ObjectiveStateSources` (negative drift/hidden/well cases added)
  - `Game.Playable.MapGate` (**new**)
  - `Game.Playable.CombinedThermalCycle` (**new**)
  - `Game.Terrain.LabNoStrayActors`
  - `Game.Terrain.LabRuneTargets`
  - `Game.Levels.RuneInputSingleBinding`
  - `Game.UI.ChainBuilder.PickerInstallsRune`
  - `Game.UI.ChainBuilder.LockedBelow200`
  - `Game.UI.ChainBuilder.BlocksAim`

Evidence copies: `TERRALAB-PLAYABLE-3-evidence/tests-index.json`,
`tests.log`.

## 3. Ten objectives and P3 evidence

| # | Objective title | P3 trigger / source of truth | P3 evidence |
|---|---|---|---|
| 0 | Training: leave the spawn spot | Pawn horizontal distance from origin > 250 cm | OS `o01_W.json` completed 0; unit `ObjectiveStateSources` |
| 1 | Training: open the rune picker | `ChainBuilderWidget->IsMenuOpen()` poll | OS Tab `o03_menu.json` completed 1; UI tests green |
| 2 | Training: queue a rune into the chain | `Loadout->GetPendingChain().Num() > 0` | OS key 2 before cast `o04_freeze.json` completed 2; unit |
| 3 | Training: cast an accepted rune | `URuneCasterComponent` accepted `OnCastFeedback` on real target/effect | OS `o04_freeze.json` Isa x1 -> Water 260.2 K Solid; unit |
| 4 | Experiment: heat copper above its start T | causal Fehu touch + DeltaT >= 5 K / Liquid / partial melt | unit negative: drift 310 K without touch does NOT complete; after Fehu touch completes. OS `o05_combo.json`: copper 574.58 K (start 293 K), slab `pad=12e6`; unit `ResetSafety` causal check |
| 5 | Experiment: freeze basin water to solid | causal Isa touch + frozen state | unit negative: synthetic frozen without Isa does NOT complete; after Isa touch completes. OS `o04_freeze.json`: water 260.18 K, Solid, SolidFraction 1.0; unit `ResetSafety` causal check |
| 6 | Experiment: slice the log into halves + chips | real SLICE + hidden log + >=2 live lineage + closing ledger (1e-4 rel) | unit negative: hidden-only log does NOT complete; real fresh cut completes. OS `o06_slice.json`: hidden log, `SLICE ledger: 89.435 kg -> 88.774 kg pieces + 0.661 kg kerf, 14 chips, closure=ok`, tag pieces 16 / chips 14 |
| 7 | Experiment: move a block with a field rune | accepted Gebo/Raidho + block moved >25 cm from pre-cast baseline | unit negative: live gravity well alone does NOT complete; after Raidho cast + 60 cm block move completes. OS `o07_field.json`: accepted Gebo x1, objective 7 completes under baseline check |
| 8 | Explore: reach the lake shore | Pawn within 8000 cm of lake center | OS `o11_lake.json`: pawn (45.32, -18938.08, 90.15), all 10 true |
| 9 | Housekeeping: save the journal (F5) | `SaveGameToSlot` true + separate zone status | OS `o08_save.json`: journal written 3692 B, explicit `PARTIAL SAVE` because zone slot not written; P2 matrix `q02_saved.json`: journal 3082 B + zone 6917 B full save |

Freedom of order remains; hints suggest first undone objective with observable
expected result and try-it text. Optional combo is displayed separately and
never alters the 10-objective contract.

## 4. Real combined experiment verification

Unit `Game.Playable.CombinedThermalCycle` passes: heat before freeze leaves
combo ready; Isa-frozen water enters FROZEN; a real Fehu snapshot while frozen
plus thaw to Liquid reaches COMPLETE and journal contains `COMBINED COMPLETE`.

RHI PIE / actual world physics (`Game/Saved/TerraPlay3/`, copies in evidence):
- `c01_frozen.json`: real Isa x1 on basin -> water `T=260.176 K`, Solid,
  `SolidFraction=1.0`; combo text
  `FROZEN at 260.2 K - cast a heat rune near basin while frozen`.
- `c02_thawed.json`: real Fehu cast near copper/slab while basin frozen ->
  slab active (`HeatJPerSec=12e6`), copper 513.7 K, and the real 500 cm world
  thermal area pass raised water to `T=293.0 K` Liquid `SolidFraction=0.0`;
  combo `COMPLETE 260.2 K Solid -> 293.0 K Liquid`; journal contains both
  combined step 1 and `COMBINED COMPLETE`.
- `c03_combo_hud00000.png`: in-viewport RHI screenshot of compact HUD with
  guide/telemetry/hint/journal separation and COMPLETE combo.
- Physical OS repeat: `o04_freeze.json` (freeze) -> `o05_combo.json`
  (Fehu -> copper 574.58 K, slab active, water 293.0 Liquid, combo COMPLETE).
This freeze->thaw path is real and non-synthetic. The separate P2 observation
that Isa cast on already-hot ~373 K water did not respond is handed off in
`TERRALAB-PLAYABLE-3-AM-THERMAL-HANDOFF.md`; P3 did not change thermal code.

## 5. Save / journal / reset semantics verification

- **F5 full vs partial:** P3 `o08_save.json` proves honest partial path:
  `PARTIAL SAVE: journal WRITTEN, but existing zone slot NOT written
  (SaveZone returned false (no live TT5_Copper snapshot or write refused))...`
  Journal file `TerraLab_Playable_Journal.sav` 3692 B exists; objective 9
  completes from journal write; no rollback claimed. In that run the preceding
  Gebo field cast moved/hid existing `TerraTarget` fixtures including
  `TT5_Copper`, so `ZoneBodyPersistence::Collect` had no live source to
  snapshot; this is recorded as a lower-layer anomaly below, not masked.
  P2 matrix `q02_saved.json` proves full success path (journal 3082 B + zone
  6917 B) when `TT5_Copper` is live.
- **F6 history only:** `o09_F6.json` feedback
  `Journal HISTORY loaded from save slot. Guide marks are historical only; live
  world bodies were NOT rolled back.` Live values remain copper 1458.0 K,
  slab active, log hidden, lineage products present; journal adds F6 history
  line; guide marks kept as history.
- **Restart distinction:** P2 restart evidence `q05_restart.json` (preserved)
  shows history marks [2,3,4,5,6,7,9] loaded by `LoadJournal()` while Playable
  water/copper/log are fresh at 293 K Liquid / ambient / intact, and only
  existing zone `TT5_Copper` restores non-ambient 366.775 K from the zone slot.
  P3 code feedback/headers now say this explicitly.
- **R reset:** OS `o10_R.json` after F6:
  `LAB RESET (service, not a physics rollback): Copper sample recreated at
  station (heat slab dormant again). Guide/journal history kept.` Copper
  recreated at 293.0 K, `pad=0.0`, guide marks and journal lines retained.
  Unit `ResetSafety` covers repeated cut lineage removal, foreign tagged object
  preservation, externally missing log recreation, frozen water reset,
  heated/displaced copper + active gravity well reset, field props count.
- **Map activation guard:** `MapGate` unit passes all exact/prefix/negative
  cases; test worlds get no Playable director content.

## 6. Physical OS input verification (P3 rerun)

Own focused editor PID 13160, RHI PIE on `L_TerraLab`, physical Win32
`keybd_event`/`mouse_event` only for player actions (no MCP Enhanced Input
injection, no direct `CastAtCursor` calls). Route:
1. W held 1.5 s -> `o01_W.json` objective 0; turn back -> `o02_back.json`.
2. Tab -> menu/picker opens -> `o03_menu.json` objective 1; Tab closes.
3. Mouse aim at water, key 2 then Q -> `o04_freeze.json` objectives 2,3,5.
4. Mouse aim at copper/slab, key 1 then Q -> `o05_combo.json` objective 4 and
   combined COMPLETE.
5. Aim log, key 4 then Q -> `o06_slice.json` objective 6 + closing ledger.
6. Aim field court, key 5 then Q -> `o07_field.json` objective 7.
7. Focus view, F5 -> `o08_save.json` objective 9 partial save.
8. F6 -> `o09_F6.json` history only.
9. R -> `o10_R.json` station reset, history kept.
10. Mouse aim south, Shift+W 13 s -> `o11_lake.json` pawn
    (45.32, -18938.08, 90.15), all 10 objectives true; screenshot
    `o12_lake_hud00000.png`.

Stock Enhanced Input live path remains **NOT_VERIFIED** in this isolated
worktree because untracked `/Game/Input` assets are absent; fallback binding
remains gated by missing `IMC_Default`. Unit `RuneInputSingleBinding` is green.

## 7. RHI performance — 3 paired repeats (honest contested result)

Harness v2 `tools/ue/playable_perf.py`: 3 repeats per load condition (`calm`,
`active`), order alternates HUD off/on each repeat
(`r1 off,on; r2 on,off; r3 off,on`), warmup 10 s + measure 30 s per scenario,
wall-clock Slate post-tick, own editor in-viewport RHI (PID 13160), `L_TerraLab`,
`r_VSync=0`, `t_MaxFPS=0`, `r_ScreenPercentage=100`,
`r_DynamicGlobalIlluminationMethod=0`, `r_ReflectionMethod=0`, window
1524x1100, viewport resolution API returned null (reported honestly).
Active prep: Isa->water, Claw->log, Fehu->copper accepted (`prep` all true),
25 s settle. Full JSON: `Game/Saved/TerraPlay3/perf3_calm.json`,
`perf3_active.json` (copies in evidence).

### Calm (HUD off/on paired)

| Scenario | n | p50 ms | p95 ms | p99 ms | max ms | >33.3 ms |
|---|---:|---:|---:|---:|---:|---:|
| calm_r1_off | 1327 | 18.010 | 40.290 | 118.805 | 167.369 | 87 |
| calm_r1_on | 1331 | 20.570 | 35.682 | 50.916 | 103.602 | 85 |
| calm_r2_on | 1590 | 17.493 | 27.035 | 43.960 | 90.018 | 42 |
| calm_r2_off | 1584 | 17.619 | 26.945 | 42.700 | 80.930 | 36 |
| calm_r3_off | 1645 | 17.379 | 24.742 | 33.689 | 47.653 | 17 |
| calm_r3_on | 1091 | 18.216 | 88.255 | 212.494 | 282.994 | 94 |
| **median off** | 4556 total | 17.619 | 26.945 | 42.700 | 80.930 | 140 total |
| **median on** | 4012 total | 18.216 | 35.682 | 50.916 | 103.602 | 221 total |

### Active (HUD off/on paired)

| Scenario | n | p50 ms | p95 ms | p99 ms | max ms | >33.3 ms |
|---|---:|---:|---:|---:|---:|---:|
| active_r1_off | 1494 | 18.420 | 29.142 | 46.379 | 97.022 | 53 |
| active_r1_on | 776 | 20.288 | 145.677 | 198.755 | 256.048 | 163 |
| active_r2_on | 1294 | 18.032 | 40.695 | 140.757 | 214.531 | 78 |
| active_r2_off | 1450 | 18.600 | 31.944 | 54.095 | 142.530 | 62 |
| active_r3_off | 855 | 19.774 | 138.265 | 199.316 | 259.374 | 163 |
| active_r3_on | 1225 | 18.896 | 51.385 | 136.190 | 179.737 | 105 |
| **median off** | 3799 total | 18.600 | 31.944 | 54.095 | 142.530 | 278 total |
| **median on** | 3295 total | 18.896 | 51.385 | 140.757 | 214.531 | 346 total |

Verdict: **P3 repeated measurement is INCONCLUSIVE, not PASS.** p50 stays
~17-20 ms, but p95 exceeds the 33.3 ms 30 FPS budget in several samples,
including HUD off (calm_r1_off 40.29 and active_r3_off 138.27 exceed budget,
while calm_r2_off 26.95, calm_r3_off 24.74, active_r1_off 29.14 and
active_r2_off 31.94 are sub-budget), and >33.3 ms fractions are 3.1-10.5%. HUD on is
sometimes slower and sometimes faster than off, so a systematic HUD regression
is not isolated; large spikes occur in both states. Other desktop processes
(including a Blender process) were active during the session; per task rule no
foreign process was stopped. Two follow-up cleaner-editor attempts were not
better: a new editor PID 15632 initially unfocused produced throttled ~333 ms
frames (`perf3b_calm.json`), and after focusing still showed p95
41.3-268.0 ms across scenarios under contention (`perf3c_calm.json`); both are retained in Saved for honesty
but not used as the headline 3-pair dataset. P2's clean paired run remains the
prior baseline (p95 20.64/18.58 calm, 25.08/21.45 active, all <=33.3 ms), and
no quality/physics setting was changed to chase green. Owner should rerun the
3-pair harness on a quiet host if a clean P3 PASS is required.

## 8. Observed anomalies / limitations (not fixed here)

1. **Field cast moves/hides existing TerraTarget fixtures (lower layer).**
   In P3 OS run, immediately after the accepted Gebo field cast at the field
   court (`o07_field.json`), all 6 `TerraTarget` actors including `TT5_Copper`
   were hidden and displaced; they stayed hidden at F5 (`o08_save.json`), so
   `SaveZone` returned false and Playable reported `PARTIAL SAVE`. Same
   behavior was visible in P2 manual run (`m14_field.json` hidden 5/6,
   `m15_save.json` zone not written) and P2 matrix succeeded only when F5 was
   done before field cast. This is existing field/physics/lab-target behavior,
   not touched by Playable; handed to field/physics/lab owner. It does not
   affect the Playable station samples, but it explains the P3 partial save.
2. **AM/thermal anomalies handed off** in
   `TERRALAB-PLAYABLE-3-AM-THERMAL-HANDOFF.md`: hot ~373 K water did not
   respond to Isa casts in P2; TT5_Copper continued heating/drifted after
   restore; water reset showed later temperature evolution. No thermal/material
   code changed.
3. **Performance contention** described in section 7; P3 HUD_PERFORMANCE is
   INCONCLUSIVE.
4. **Untracked content absence:** stock Enhanced Input live and standalone
   packaged Development smoke remain NOT_VERIFIED in this isolated worktree
   (missing untracked `/Game/Input`, `/Game/Characters`, Fab packs); the
   fallback path is what the physical OS run exercised.
5. **Shared MCP log:** P3 sent MCP JSON-RPC directly to the localhost HTTP
   endpoint to avoid proxy logging. The shared main checkout
   `Game/Saved/Logs/MonolithCalls.jsonl` was not touched (last write
   04:36:41, before the P3 editor session started); worktree log is absent.
   It was not restored from HEAD.

## 9. WMS and integration handoff

- WMS candidate read-only audit at
  `C:/Users/Hasee/Desktop/projekt/Game-WMS-01A` @ `d23d46ce`,
  `docs/WMS/WMS-01A/WMS-CONTRACT-CANDIDATE.md`: status
  `WMS_01A_CONTRACT_CANDIDATE_LOCAL` (DRAFT, NOT RATIFIED, NOT IMPLEMENTED, NO
  RUNTIME INTEGRATION); candidate provider scope is copper `TT5_Copper` only,
  with debug/fixture gap notes (F-01, F-04, F-07, F-08) and owner decisions
  open. Playable did not modify WMS, ratify anything, or claim runtime
  integration.
- Consumer contract requirements were appended to
  `TERRALAB-PLAYABLE-2-PERSISTENCE-HANDOFF.md` (P3 update): distinction of
  station identity vs physical body id vs lineage identity; required state
  (material/phase/thermal, transform/velocity, slab state, active fields
  lifetime, references, duplicate prevention, versioning/restore order,
  reset provenance); candidate gaps/open questions (Water/Biochar/wood/field
  block/heat pad outside copper-only candidate scope; water SPH RAM-only;
  reset/fields/station identity not in candidate contract); five future
  verification scenarios not executed in P3.
- Exact overlap audit of our full P1+P2+P3 source/tools files against
  master/visual-tree/visual-material/blender/wgs/wms-01a/wms-01b: **none** of
  those refs touch our modified/added files. Historical note: visual branches
  touch `StTerrainLabTargets.cpp`, which P3 did not change.
- Recommended integration file list (P1+P2+P3 feature):
  - `Game/Source/Game/Playable/PlayableLabDirector.h`
  - `Game/Source/Game/Playable/PlayableLabDirector.cpp`
  - `Game/Source/Game/Playable/PlayableLabHud.h`
  - `Game/Source/Game/Playable/PlayableLabHud.cpp`
  - `Game/Source/Game/Playable/PlayableLabJournalSave.h`
  - `Game/Source/Game/Playable/PlayableLabTests.cpp`
  - `Game/Source/Game/Playable/PlayableLabMapGate.h`
  - `Game/Source/Game/Terrain/StTerrainLabGameMode.cpp`
  - `Game/Source/Game/Runes/RuneCasterComponent.h`
  - `Game/Source/Game/Runes/RuneCasterComponent.cpp`
  - `Game/Source/Game/Characters/PlayerCharacter.h`
  - `Game/Source/Game/Characters/PlayerCharacter.cpp`
  - `Game/Source/Game/UI/ChainBuilderWidget.cpp`
  - `Game/Source/Game/Terrain/StTerrainMaterialTests.cpp`
    (direct include fix; keep)
  - `Game/docs/TERRALAB-PLAYABLE-1.md`, `TERRALAB-PLAYABLE-2.md`,
    `TERRALAB-PLAYABLE-2-PERSISTENCE-HANDOFF.md`, `TERRALAB-PLAYABLE-3.md`,
    `TERRALAB-PLAYABLE-3-AM-THERMAL-HANDOFF.md`,
    `terralab-playable-gates.json`, `terralab-playable-2-gates.json`,
    `terralab-playable-3-gates.json`
  - `tools/ue/playable_aim.py`, `playable_perf.py`, `playable_report.py`,
    `playable_shot.py`
  - **Exclude from recommended feature diff:** `Game/Source/Game.Target.cs`,
    `Game/Source/GameEditor.Target.cs` (build-environment lines only; build
    without them verified in section 2 given project-local
    `BuildConfiguration.xml` with `bUseAdaptiveUnityBuild=false`). If target
    checkout lacks that config/project-local build setup, keep/verify the
    Target.cs lines instead.
  - **Do not include:** `Game/Plugins/DccMcpUnreal/**` build outputs (restored
    to HEAD in worktree), `Saved/**`, evidence dirs/zips (kept untracked as
    before), any foreign worktree content.

## 10. Explicit final status flags

- `PLAYER_LOOP`: **PASS** — ten objectives, free order, hints, UI separation,
  physical OS 10/10 route; optional combo present and non-blocking.
- `OBJECTIVE_EVIDENCE`: **PASS** — causal/touch, threshold, real ledger
  closure, pre-cast block displacement; negative unit tests prevent old weak
  passes; PIE reports align.
- `COMBINED_EXPERIMENT`: **PASS** — real Isa freeze -> Fehu area-pass thaw to
  Liquid verified in RHI PIE (`c01/c02`, OS `o04/o05`) and unit test; HUD/journal
  evidence and screenshot.
- `RESET_SAFETY`: **PASS** — explicit non-conservative LAB RESET, history
  kept, repeated cut/chips/foreign object/missing object/water/copper/field
  cases tested, OS reset verified.
- `JOURNAL_PERSISTENCE`: **PASS** — F5 writes, F6 history only, restart
  auto-load history from P2 evidence; full vs partial save wording distinct.
- `WORLD_PERSISTENCE`: **PARTIAL** — existing zone slot still `TT5_Copper`
  only and best-effort; Playable samples/fields/lineage session-only; P3
  observed honest partial path when TT5 not live; WMS handoff prepared, no
  contract ratified/implemented.
- `HUD_PERFORMANCE`: **INCONCLUSIVE** — P3 3-pair repeated run contended
  (p95 >33.3 ms in multiple on/off scenarios; p50 ~17-20 ms); P2 clean paired
  baseline PASS retained but not upgraded to P3 PASS; rerun on quiet host.
- `INPUT_OS`: **PASS** — physical Win32 keyboard/mouse events to own focused
  editor completed all 10 objectives in P3.
- `INPUT_STOCK_ENHANCED`: **NOT_VERIFIED** — untracked `/Game/Input` absent in
  isolated worktree; fallback gated; unit single-binding green.
- `PACKAGED_SMOKE`: **NOT_VERIFIED** — isolated worktree lacks untracked
  project content; no package attempted.
- `INTEGRATION_HANDOFF`: **PASS (handoff packet prepared; runtime integration
  NOT_VERIFIED)** — read-only WMS audit, consumer contract/questions appended,
  AM thermal handoff, integration file list, no-overlap audit, Target.cs build
  proof.
- `OWNER_ACCEPTANCE`: **PENDING / NOT_CLAIMED** — separate owner act; P3 does
  not raise world persistence or claim acceptance.

## 11. Evidence package

Pinned paths:
`Game/Saved/Automation/run-p3b-20261216-063555/index.json`,
`Game/Saved/Logs/Tests-playable3b-20261216-063555.log`,
`Game/Saved/TerraPlay3/` (P3 PIE JSON/PNGs, `perf3_*.json`),
`C:/Users/Hasee/AppData/Local/Temp/opencode/p3-build-3.log`,
`p3-build-notarget.log`.
Compact copy and zip: `TERRALAB-PLAYABLE-3-evidence/` and
`TERRALAB-PLAYABLE-3-evidence.zip` in worktree root (untracked by design, as
with P1/P2 evidence directories). Contents include:
- `c01_frozen.json`, `c02_thawed.json`, `c03_combo_hud00000.png` (combined),
- `o01..o11` JSON + `o12_lake_hud00000.png` (physical OS 10/10 + semantics),
- `perf3_calm.json`, `perf3_active.json` (3 paired repeats) plus retry JSONs,
- `build-final.log`, `build-notarget.log`, `tests-index.json`, `tests.log`,
  `p3_os.py`.

## 12. Next step

1. Owner decision: rerun `tools/ue/playable_perf.py calm/active` 3 paired
   repeats on a quiet host/own session to resolve `HUD_PERFORMANCE`
   INCONCLUSIVE (no code change expected; harness v2 ready).
2. Integrate the recommended file list into main checkout when owner accepts;
   verify stock Enhanced Input live pass and packaged Development smoke there
   (both NOT_VERIFIED here), keeping `BuildConfiguration.xml` or Target lines
   per target build setup.
3. WMS owner resolves candidate open decisions; persistence provider work for
   Playable matter/fields/reset is separate follow-up, not claimed here.
4. AM/thermal and field/lab-target owners review the read-only anomaly handoffs
   (hot-water Isa non-response, TT5 thermal drift, field cast moving/hiding
   TerraTargets). Playable layer did not modify those systems.
