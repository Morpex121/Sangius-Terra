# ARS water read-only visual representation port (v1, proposal only)

Status: **CONTRACT_PROPOSAL_ONLY** — no ARS worktree or Game source edit. Observed ARS head
`538e9766975d4d771d898a1ace9628dba06d08b1` read-only (ARS-INTEGRATION-READY docs/sources still
outside committed pins; ARS-02 committed header only). This port defines what AM water may expose to
ARS for visual lifecycle without granting physics/collision authority.

## Boundary

- **AM owns** water physical state: `FVolume` REST body, active liquid particles, `FrozenCells`,
  phase (Liquid/Solid), lake/cut geometry identity, collider/Chaos support, conservation ledger.
- **ARS owns** render-only representation lifecycle (default OFF, NoCollision visuals, backend
  invalidation/eviction, stale completion rejection, bounded jobs, tombstones).
- **WMS owns** durable revision/epoch/tombstones. Presentation `visual_revision`/`state_revision`
  are **not** WMS revision and must not be used as persistence identity/authority.
- Port is read-only: AM publishes immutable `ars.water.snapshot.v1`; ARS never writes AM state,
  never changes collider identity/profile/collision channel, never alters physics caps or material
  parameters. `actuator_grant=NONE_IN_THIS_GATE`, `automatic_actuator=false`.

## Stable identity and versioning

- `entity_id`: stable domain identity, never array index/pointer/particle id hash. Recommended
  string form: `water:<body_id>:<kind>:<stable_key>` where `kind` in `surface|ice_cell|patch`,
  stable_key is persistent lake/cut/cell id (e.g., cell grid key or material lineage id).
- `entity_kind`: `LAKE_BODY` (water surface/body visual), `LOCAL_ICE_CELL` (procedural ice shard
  visuals owned today by `AStTerrainLakeVolume::LocalLakeCells`), `ACTIVE_PATCH_VISUAL`
  (optional active patch hint; never per-particle physics authority).
- `generation` (entity lifetime; changes only on destroy/recreate with same id), `visual_revision`
  (incremented when visual representation changes), `state_revision` (AM physical state revision
  that produced this visual snapshot), `snapshot_epoch`/`snapshot_sequence` (monotonic feed order).
- Invalidation rules: phase Liquid↔Solid, freeze/thaw, local ice cell creation/melt/tombstone,
  geometry/transform/bounds change, material change, or unload/residency change each bump
  `visual_revision` (or generation on recreate); ARS replaces old visual and rejects late/stale
  async completions by `(entity_id,generation,visual_revision)`.
- Tombstones are permanent: an `entity_id` in `tombstones` is never resurrected by later snapshots;
  unloading a visual is not entity deletion; AM physical tombstone remains authoritative.
- Stale feed: ARS rejects snapshot with `snapshot_epoch`/`snapshot_sequence` lower than current or
  older `state_revision`/generation; fail closed; no partial apply.

## Payload fields

`contract_version="ars-water-visual-port.v1"`, `physical_authority="AM"`,
`visual_authority="ARS"`, `read_only=true`, `actuator_grant="NONE_IN_THIS_GATE"`,
`automatic_actuator=false`, `material_profile_version/fingerprint` (catalog contract),
`snapshot_epoch`, `snapshot_sequence`, `entities[]`, `tombstones[]`.
Entity: `{entity_id, entity_kind, generation, visual_revision, state_revision, center_cm[3],
bounds_extent_cm[3] (>0), phase (LIQUID|SOLID|MIXED), material_id, geometry_key, geometry_seed,
bVisible, bUnloaded, bProtected, collision_intent:"NONE_VISUAL_ONLY" (const, documentary — ARS
visual components always NoCollision)}`. Unknown/physical fields (mass, pressure, velocity,
collision profile, friction, physical caps) are rejected by closed schema.

Machine schema/fixtures/tests: `ars_water_visual_snapshot.v1.schema.json`,
`contracts/ars_water_visual_fixtures.json`, `tools/ars_contract_check.py`; evidence
`evidence/ars-contract.json`.

## Non-claims

No ARS runtime backend activated; ARS-03..08 sources remain uncommitted working-tree files in the
foreign worktree; no UE/RHI visual acceptance; current lake surface/ice shard rendering remains in
`StTerrainLakeVolume`/local thermal cells until a separate integration gate.
