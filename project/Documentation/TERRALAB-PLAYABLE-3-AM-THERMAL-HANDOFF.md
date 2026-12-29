# TERRALAB-PLAYABLE-3 - AM/thermal anomalies handoff (read-only observations)

Status: HANDOFF only; no thermal/material code changed by Playable gate.
Evidence paths below are relative to the worktree root and were checked in the
P3 closeout. Values are copied from real PIE reports on `L_TerraLab`
(`UMaterialStateComponent` / HeatPad / world thermal area pass), not synthetic
HUD values. Sections separate observed facts from unconfirmed hypotheses and
state which measurements are still needed.

## 1. Hot water (~373 K) did not respond to accepted Isa casts (P2 observation)

Observed facts (P2 matrix, same real PIE mechanics):

- In `TERRALAB-PLAYABLE-2-evidence/q01_pre_save.json` water is 301.8337 K,
  Liquid, solid_fraction 0.0; journal records Isa x1 on fresh water at t=26.9 s
  -> 260 K Solid ice=100%, then Fehu x1 at t=48.4 s igniting the slab. In
  `q02_saved.json` water is 360.2119 K, Liquid, solid_fraction 0.0.
- `q03_after_changes.json` journal includes the water reset event
  (`LAB RESET ... Water basin recreated at station (previous body removed)`);
  the report reads 314.5793 K Liquid solid_fraction 0.0. The immediate
  post-reset value is not captured in that JSON.
- `q04_after_F6.json` water reads 373.0 K Liquid solid_fraction 0.0; no Fehu
  cast appears in the journal between the q03 reset and q04 F6 load.
- Direct non-response evidence is the p-run: `p07_pre_save.json`,
  `p08_saved_F5.json`, `p09_after_change.json` all report water 373.0 K
  Liquid solid_fraction 0.0. `p09_after_change.json` journal records three
  accepted casts after resetting copper/log:
  - t=507.6 s `cast Isa x1 -> Water [Water T=373K Liquid ice=0%]`
  - t=537.9 s `cast Isa x1 -> Water [Water T=373K Liquid ice=0%]`
  - t=543.3 s `cast Isa x1 -> Water [Water T=373K Liquid ice=0%]`
  and final feedback `CAST OK: Isa x1 -> Water [Water T=373K Liquid ice=0%]`;
  the report still shows water 373.0 K Liquid, solid_fraction 0.0 after all
  three casts.
- Corrected closeout notes: the earlier draft reference to
  `report_06_slice.json` was wrong (that is an unrelated P1 Claw slice report);
  the claim that resetting water returned it to ~293 K and Isa then froze it
  normally is **NOT_VERIFIED** (q03 records the water reset and 314.5793 K
  later, but no subsequent Isa freeze; P3 freezes in `o04_freeze.json` are
  fresh-start runs, not a post-hot-water reset). The q01/q02 pair proves only
  301.83 -> 360.21 K heating; 373.0 K appears in q04 and p07/p08/p09.

Hypotheses (unconfirmed, not root cause): boundary around the boiling/latent
plateau, phase-segment selection around 373 K, or surface-vs-bulk enthalpy
handling in the existing thermal/AM layer. P3 did not diagnose or fix this.

Measurements needed by AM/thermal owner:
- internal energy/enthalpy, surface/core temperatures, phase segment, latent
  fraction and cp used around 373 K (boiling point for water is 373.15 K)
  before and after each Isa cast;
- the energy actually deposited by Isa x1 on water in the area pass and the
  thermal-node state (initialized flags, ambient, dissipation) at 373 K;
- a controlled sweep of water temperature with repeated Isa casts, and a
  separate reset-water -> cast sequence recorded immediately after reset;
- check whether fresh/restored water reporting phase Liquid with
  solid_fraction 1.0 in `q05_restart.json`/`p01_base.json`/`p11_restart.json`
  is an initialization/metric semantics issue or a readout artifact.

## 2. TT5_Copper temperature evolution after heating/restore (P2 observation)

Observed facts (P2 matrix):

- Same-session sequence (`TERRALAB-PLAYABLE-2-evidence/`):
  `q01_pre_save.json` 327.8312 K; `q02_saved.json` 333.1906 K (F5 wrote both
  journal and zone slot); `q03_after_changes.json` 356.5060 K;
  `q04_after_F6.json` 362.3508 K; `q05_restart.json` 366.7750 K while PIE
  restarted fresh Playable samples at ambient 293 K and zone restore applied
  non-ambient TT5 state. Fresh `p01_base.json` shows TT5 293.0 K.
- Second p-run sequence: `p02_tt5_heat.json` 326.9370 K;
  `p07_pre_save.json` 343.0607 K; `p08_saved_F5.json` 376.9173 K;
  `p09_after_change.json` 384.7801 K (TT5 target hidden in that report);
  `p11_restart.json` 371.6471 K after restart. `m10..m16` manual-route reports
  show TT5 around 259.06 K after an earlier Isa freeze (not the same sequence).
- The journals do not show an intentional direct heat cast on TT5 between
  every q01..q05 readout; q02 saved 333.19 K but restart q05 reported
  366.775 K, so the saved snapshot and restored readout are not identical in
  the JSON reports (time/restore/readout path not isolated).

Hypotheses (unconfirmed, not declared a defect): existing thermal-node update,
ambient/dissipation relaxation or area-pass state continuing to evolve between
reports; Playable does not modify TT5 and does not use its temperature for
objectives, only existing `UZoneStateSubsystem` restore.

Measurements needed by AM/thermal owner:
- TT5 internal energy, surface/core temperatures, node-initialized flag,
  ambient, heat flux and neighbor sources over controlled idle intervals;
- compare saved vs restored internal energy/temperature at the same game time,
  and separate restore from subsequent ambient/area effects;
- run with frozen/unpaused time and record save/restore fence values.

## 3. Lab basin water evolution after reset / fresh restart (P2) and P3 cycle

Verified P3 combined-cycle facts (fresh start, not a retest of hot-water Isa):

- `TERRALAB-PLAYABLE-3-evidence/c01_frozen.json` and `o04_freeze.json`:
  accepted Isa x1 -> water 260.1757 K, Solid, solid_fraction 1.0; combo FROZEN.
- `TERRALAB-PLAYABLE-3-evidence/c02_thawed.json` and `o05_combo.json`:
  real Fehu cast near slab while frozen -> slab active, copper 513.7186 K /
  574.5845 K, water 293.0 K Liquid solid_fraction 0.0; combo COMPLETE with
  journal `COMBINED COMPLETE ... 260.2 K Solid ice -> 293.0 K Liquid via real
  area thermal pass`. This verifies the clean freeze->thaw path only.

P2 water evolution observations (separate from the P3 fresh cycle):

- `q03_after_changes.json` (after water reset event) reads 314.5793 K Liquid
  solid_fraction 0.0; `q04_after_F6.json` reads 373.0 K Liquid solid_fraction
  0.0 with no heat cast in the journal between; `q05_restart.json` fresh
  restart reads 293.0 K Liquid phase with JSON solid_fraction 1.0.
- `p10_after_F6.json` reads 298.0424 K, `p10b_recheck.json` 308.5637 K, and
  `p11_restart.json` fresh 293.0 K Liquid phase with JSON solid_fraction 1.0.
- Hypotheses (unconfirmed): existing water thermal dynamics, ambient/area
  relaxation, reset initialization, or measurement/field semantics; not
  declared a defect by Playable.

Measurements needed: immediate post-reset T/energy, slab lead/HeatJPerSec and
field state, time series of T/phase/solid_fraction/internal energy, and a
clear contract for solid_fraction on Liquid fresh water.

## Evidence index actually used

All paths exist in the worktree and were content-checked in closeout:

- `TERRALAB-PLAYABLE-2-evidence/q01_pre_save.json`
- `TERRALAB-PLAYABLE-2-evidence/q02_saved.json`
- `TERRALAB-PLAYABLE-2-evidence/q03_after_changes.json`
- `TERRALAB-PLAYABLE-2-evidence/q04_after_F6.json`
- `TERRALAB-PLAYABLE-2-evidence/q05_restart.json`
- `TERRALAB-PLAYABLE-2-evidence/p01_base.json`
- `TERRALAB-PLAYABLE-2-evidence/p02_tt5_heat.json`
- `TERRALAB-PLAYABLE-2-evidence/p07_pre_save.json`
- `TERRALAB-PLAYABLE-2-evidence/p08_saved_F5.json`
- `TERRALAB-PLAYABLE-2-evidence/p09_after_change.json`
- `TERRALAB-PLAYABLE-2-evidence/p10_after_F6.json`
- `TERRALAB-PLAYABLE-2-evidence/p10b_recheck.json`
- `TERRALAB-PLAYABLE-2-evidence/p11_restart.json`
- `TERRALAB-PLAYABLE-3-evidence/c01_frozen.json`
- `TERRALAB-PLAYABLE-3-evidence/c02_thawed.json`
- `TERRALAB-PLAYABLE-3-evidence/o04_freeze.json`
- `TERRALAB-PLAYABLE-3-evidence/o05_combo.json`

`Game/Saved/TerraPlay2/` still contains the corresponding P2 runtime copies in
this worktree, but the untracked `TERRALAB-PLAYABLE-2-evidence/` copies are the
pinned handoff references. Key file sizes and SHA-256 are listed in
`TERRALAB-PLAYABLE-INTEGRATION-HANDOFF.md`.
