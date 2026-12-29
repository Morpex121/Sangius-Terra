# TERRALAB-PLAYABLE-2 — persistence handoff (Playable samples vs existing zone save)

Status: HANDOFF — no parallel serializer and no save-format change were added in
TERRALAB-PLAYABLE-EXPERIENCE-2. This document states the exact gap and the
contract the future persistence owner should decide/implement.

## What exists today

1. **Journal/guide progress** (`UPlayableLabJournalSave`, slot
   `TerraLab_Playable_Journal`): completed guide steps, journal text lines,
   play seconds. F5 writes via `SaveGameToSlot`; F6 loads the saved snapshot
   into memory; PIE restart loads it at startup. It stores **no** world body,
   transform, phase, field or piece state.
2. **Existing world zone save** (`UZoneStateSubsystem` / `ZoneSaveGame`,
   slot `ZoneState_TerraLab`): existing accepted scope is the TT5_Copper line
   only (`ZoneBodyPersistence::Collect` filters `ZoneCopperId` = `TT5_Copper`
   and its `.c1.*` children). F5 calls `Zones->SaveZone(ZoneId)` best-effort;
   restart runs `RestoreZoneEx` + `ZoneBodyRestore::ApplySavedBodies` inside
   `ActivateSpawnGrove`. Verified: saved non-ambient TT5_Copper state is present
   after restart.
3. **Playable lab samples** (`APlayableLabDirector`): water basin, copper cube
   + basalt heat slab, wooden slice log + cut lineage (halves/chips), three
   field blocks. They are spawned fresh in `SetupPlayableSlice` each session
   and are **not** in the zone save. Observed matrix (`q01..q05.json`): F5 saves
   journal+zone; F6 leaves world unchanged; restart always gives fresh ambient
   water (293 K Liquid), fresh ambient copper (293 K Solid, slab dormant), fresh
   intact log at anchor, zero pieces/chips, no gravity wells.

## Missing contract (for owner / persistence owner)

**Identity.** Stable, session-independent body ids for Playable objects, e.g.
`Playable.Water`, `Playable.Copper`, `Playable.Log`, `Playable.Field.0..2`,
`Playable.HeatPad`, plus deterministic child ids for cut pieces/chips belonging
to `Playable.Log` and a deterministic slab-state record. Ids must not depend on
actor array order or runtime names (currently `Actor_*`).

**State to capture per object** (only if full physical persistence is chosen):
- material identity (`MaterialName` / catalog id), mass, internal energy /
  temperature / phase / solid fraction, stored charge/other already-serialized
  `FBodyStateContainer` fields;
- world transform + linear/angular velocity for moving bodies;
- compound geometry + fields for the log and every cut side/chip (same
  representation existing `FZonePolyPart` / `FZoneFieldPart` / `FZoneBodyRecord`
  already use), parent/cut ordinal, kerf/dust ledger closure;
- heat slab state: active/dormant, `PadTemperatureK`, `HeatJPerSec`, and which
  body it heats;
- presence/absence (removed objects need tombstones, not silent respawn);
- relationships/lineage (which pieces came from the log, which chips from which
  cut).

**Ephemeral / explicitly unsupported today**: active `AGravityWellActor` fields
(short-lived world effect) — define whether they expire on restart or are
rejected on load; lab reset R is non-conservative matter creation/deletion and
must define its persistence semantics (likely tombstone old lineage + create
fresh id/record, or declare R session-local and keep it out of world save).

## Ownership / boundaries

- Playable layer owns sample creation/destruction and tags; it must not fork a
  second save format or duplicate `UZoneStateSubsystem` state.
- Persistence owner owns zone identity/schema, atomic slot writes, validation,
  restore ordering, and any extension of the zone record/contract.
- Do not change SPH/solver/SLICE physics or material invariants to make save
  round-trip pass.

## Required scenarios / expected invariants (future gate)

1. F5 with cut log -> restart: source not duplicated; exactly 2 sides + N chips
   with matching ids/mass/internal energy; kerf+dust closes to source mass
   (existing 1e-6 / energy 1e-4 bounds); lineage tags restored; SliceRouter
   registrations restored; no orphan pieces.
2. Frozen/partially frozen water -> F5 -> restart: same phase/T/solid fraction
   and mass (1 kg lab convention; real lake volume path unchanged).
3. Heated/liquid copper + active or dormant slab -> F5 -> restart: exact state
   restored; slab does not resume heating unless active was saved; no old/new
   collider duplication.
4. Reset R after save -> restart: define whether saved world returns the old
   saved sample or the reset state; must never produce two sources or two
   lineages for one station.
5. Missing/corrupt record: fail closed with honest Warning/Error and preserve
   the existing slot (no overwrite of unseen/externally modified file).
6. Journal F6 remains progress-only; it must never be presented as physical
   world rollback. Existing zone slot TT5_Copper behavior stays intact.
7. Active fields: if a gravity well is alive at save, either save its lifetime
   consistently or explicitly drop with a documented message; never restore an
   infinite/dangling field or duplicate force.

## Current gate stance

`WORLD_PERSISTENCE` is **PARTIAL** in `TERRALAB-PLAYABLE-2.md`: existing zone
scope works, Playable physical persistence is deliberately out of scope of this
gate and must not be claimed as complete until the contract/ids/invariants above
are accepted and tested by the persistence owner.

---

## P3 update — consumer contract requirements for WMS (read-only audit)

Read-only candidate inspected:
`C:/Users/Hasee/Desktop/projekt/Game-WMS-01A` @ `d23d46ce`
(`docs/WMS/WMS-01A/WMS-CONTRACT-CANDIDATE.md`, status
`WMS_01A_CONTRACT_CANDIDATE_LOCAL`, explicitly NOT RATIFIED / NOT IMPLEMENTED /
NO RUNTIME INTEGRATION; scope is the `TT5_Copper` vertical slice only).
No WMS worktree, schema, or document was modified; no contract is ratified by
Playable. Candidate vocabulary reused only to express requirements/questions.

### Identity distinction (station vs physical object vs lineage)
- **Station identity**: stable logical key for lab stations, independent of
  runtime actor names/pointers and independent of the physical body occupying
  it, e.g. `Playable.Station.Water`, `Playable.Station.Copper`,
  `Playable.Station.Log`, `Playable.Station.Field.<0..2>`,
  `Playable.Station.HeatSlab`. Station identity is needed for R/hint/HUD and
  for binding a restored body back to its anchor; it is not itself a physical
  body id.
- **Physical body identity**: stable `body_id` for the actual material body
  occupying a station in a given world/zone/epoch (e.g. `Playable.Water.<gen>`
  or body ids assigned by provider policy); it must survive restart/restore and
  never be reused for another entity inside the same epoch. Actor name
  (`Actor_548`) and transform are not identity.
- **Lineage identity**: log cut products need deterministic parent/child ids
  (existing cut children convention `.c1.sN/.c1.kN/.c1.dust` is the current
  Game copper mapping; a future provider should declare whether Playable log
  reuses it or its own stable prefix) and parent/role/cut_ordinal; multi-cut
  generations (`log -> half -> quarter`) must remain one closed tree per saved
  source, with tombstones for retired parents.

### Required state (requirements/questions to WMS, not claims)
- **Material/phase/thermal**: material catalog id, mass kg (double accumulator
  semantics where existing code uses them), internal energy/enthalpy,
  Temperature_K, phase, SolidFraction, stored charge/humidity/magic-injection
  (current zone SnapshotBody gaps noted in WMS candidate F-04 apply to Playable
  too if expected), ambient/burning/fuel fields as chosen by provider scope.
- **Transform/velocity**: world transform plus linear/angular velocity for
  moving bodies (copper, log, halves/chips, field blocks) and a pre-cast
  snapshot fence; support on terrain at anchors must be restored with the body
  (no teleport/support masking). Water basin is non-simulating lab body;
  position + phase/thermal still matter.
- **Heat slab state**: active/dormant flag, PadTemperatureK, HeatJPerSec,
  reference to currently heated body id; restoring an active slab without its
  body must fail closed or explicitly restore dormant.
- **Active fields/lifetime**: `AGravityWellActor` fields are ephemeral; define
  lifetime/expiry persistence or explicit restart-drop semantics. A restored
  field must never be infinite/duplicated/dangling. Field cast baseline used
  for objective evidence is live-session only and not a save requirement.
- **References**: station -> body id -> lineage root -> children; slab ->
  heated body; no raw `AActor*`/component pointers in durable payload; reset
  provenance/receipt so R is distinguishable from normal physics mutation.
- **Duplicate prevention**: committed envelope id/revision/fence, idempotent
  replay, tombstone anti-resurrection, reject duplicate body ids/station
  bindings, atomic multi-record cut restore (source tombstone + 2 sides + chips
  + dust in one unit; WMS candidate already requires this for copper).
- **Versioning/restore order**: world_id/zone_id/epoch/provider schema version;
  validate envelope/schema/semantic/checksum before allocation; restore order
  station anchors/metadata -> bodies -> lineage tree -> slab -> fields (or
  reject partial), with atomic rollback on failure; stale/base revision and
  mutation fence CAS; existing `TT5_Copper` zone mapping stays back-compatible
  and is not replaced by a parallel Playable format.
- **Reset vs ordinary physics**: `R LAB RESET` is a non-conservative service
  operation (matter creation/deletion, cut lineage removal, slab dormant). If
  persisted, define it as an explicit authoritative mutation/transaction with
  its own operation/domain provenance (or explicitly declare R session-local
  and never silently persist it as ordinary physics). It must not be
  represented as conservation/evaporation/forgetting without separate owner
  decision; guide/journal history must remain intact.

### Candidate gaps / open questions (no ratification)
- WMS-01A candidate scope is explicitly copper-only; materials used by
  Playable stations (Water, Biochar/wood log, field block wood) and heat pad
  are outside current candidate provider scope -> `UNSUPPORTED` for them
  unless/until a future provider is accepted.
- Water/lake/SPH persistence is currently RAM-only per WMS audit; lab basin is
  a `UMaterialStateComponent` example but not a WMS provider yet.
- R lab reset, active gravity fields, station identity and multi-generation
  log cutting have no WMS provider contract in the pinned candidate.
- Existing zone objective/journal split remains: `UPlayableLabJournalSave`
  = progress/history only; existing `ZoneState_TerraLab` = TT5_Copper only.

### Future integration verification scenarios (not executed in P3)
1. Change copper/log/water/field -> F5 -> restart -> assert station ids and
   body ids unique, mass/energy/phase/velocity match within declared bounds,
   no duplicates/tombstones violation, slab/field state as declared.
2. Cut log twice -> save -> restore -> assert one lineage tree, 2 sides per
   cut, chips/dust closure, SliceRouter registrations rebuilt, no orphans.
3. R reset before/after save -> explicit expected result per owner decision;
   never two sources/lineages; journal history preserved.
4. Corrupt/stale envelope/version/fence -> fail-closed, preserve old slot,
   honest Warning/Error; existing TT5_Copper path regression remains green.
5. Active gravity field at save -> defined expiry/persistence; no infinite or
   duplicated force after restore.
