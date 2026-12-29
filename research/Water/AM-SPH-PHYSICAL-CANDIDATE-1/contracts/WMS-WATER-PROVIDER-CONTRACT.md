# WMS water provider contract (v1, proposal only)

Status: **CONTRACT_PROPOSAL_ONLY** — no edit to any WMS worktree (observed head
`d46865db81fd4430a82ced03110fbd3233087123` read-only). This proposes the water domain provider
needed to persist active-module (AM) SPH state through WMS durable envelopes.

## Authority and boundary

- **WMS owns**: envelope v1.1, canonical JSON 1.1, SHA-256, `(world_id, zone_id)` revision /
  epoch / transaction / snapshot_fence / receipt / HEAD / backup / recovery, identity namespace
  lineage and tombstones. Provider payload is opaque to WMS except validation/hash.
- **AM water provider owns**: live `WaterSph::FCore` state (REST volume, active liquid particles,
  frozen cells, material profile version/fingerprint), conservation accounting, quiescence gate,
  mutation admission, snapshot validation/staging/restore/rollback.
- **One active physical authority** per `(root, world_id, zone_id, body_id)` under WMS session
  lease. Disk snapshot is never a second active physics authority. No legacy fallback on corrupt
  WMS data; no auto-rollback over newer durable revision; tombstones never resurrect.
- Provider type: `GAME_WATER_BODY_ZONE` version `1.0`; identity namespace `TERRALAB/WATER_BODY`;
  stable `body_id` is the lake/water body identity (never array index/pointer/particle index).
  Schema: `wms_water_provider.snapshot.v1.schema.json` (contract `wms-water-provider.v1`).

## Units and snapshot payload

SI-adjacent Game units explicit in field names: cm, cm/s, kg, kg/m^3, Pa, K, J, s.
Payload fields:

- `identity`: `{identity_namespace, world_id, zone_id, body_id}` safe identifiers.
- `state_revision` (provider monotonic counter), `provider_fence` (mutation fence captured with
  snapshot; WMS storage CAS uses envelope `base_revision` separately — distinct failure classes).
- `quiescence`: `{is_quiescent: true, fixed_step_generation, active_patch, pending_coarsen:false}`.
  Snapshot is valid only at a fixed-step boundary: no in-flight substep, no wake/drain/undrain,
  no pending coarsen search cursor (cursor is not serialized), no external mutation in progress.
- `material_profile`: `{version, fingerprint_sha256}` referencing the material catalog migration
  contract (`water.catalog_v1` or explicitly replayed `water.legacy_make_v1`); never silent remap.
- `volume`: `{bounds_cm_min[3], bounds_cm_max[3], mass_kg double, density_kg_m3, surface_z_cm,
  temperature_K, bWellMixed, bFrozen}`. Mass/enthalpy are double accumulators.
- `active_particles[]` and `frozen_cells[]`: explicit particle records `{id, pos_cm, vel_cm_s,
  mass_kg, radius_cm, density_kg_m3, pressure_Pa, temperature_K, tier}`; ids unique, positive,
  stable; frozen cells are mutually exclusive with active liquid (phase transaction).
- `ledger`: aggregate monotonic counters (`sleep_entries`, `wake_entries`, `merge_entries`,
  `split_entries`), cumulative `latent_enthalpy_J`, and bounded `unfinished_operations[]`
  (max 64; each `{kind, status}`); unbounded per-event ledger history is NOT serialized (bounded
  by WMS envelope cap 4,194,304 bytes); raw history remains diagnostic-only outside durable state.
- `conservation`: declared totals that MUST equal recomputed values:
  `total_mass_kg = volume.mass_kg + sum(active liquid mass)`;
  `frozen_subset_mass_kg = sum(frozen_cells mass)` must satisfy `0 <= frozen <= volume.mass_kg`
  (FrozenCells resolve a subset of Volume.MassKg — never add again);
  `latent_enthalpy_J = ledger.latent_enthalpy_J`; `mass_error_kg <= 1e-6`,
  `enthalpy_error_J <= 1e-6` in validator. Any mismatch refuses snapshot/restore.

## Lifecycle contract

1. **Capture**: acquire exclusive mutation admission token on game/fixed-step boundary; wait until
   `is_quiescent` at a completed fixed-step boundary; build payload; validate schema + conservation;
   increment `provider_fence`; WMS commit with CAS `base_revision` -> revision+1, transaction id,
   canonical bytes, checksum, receipt; same tx id + same bytes -> `UNCHANGED_IDEMPOTENT` (no new
   fence/revision). Capture failure leaves live state unchanged.
2. **Mutation admission**: while a capture/restore transaction owns admission, AM rejects new
   wakes, drains, phase sync mutations, merge/split and Step calls with `MUTATION_REFUSED_BY_
   ADMISSION`; no test/hidden mutation path; queued external wake events may be coalesced after
   admission release only if threshold re-checked (no silent matter creation).
3. **Evict**: after WMS verifies receipt and no live/staging authority remains, provider marks
   zone inactive; release only owned handles/actors; WMS tombstone/lineage untouched.
4. **Restore**: acquire session lease and admission; validate schema, provenance, revision/fence
   monotonicity, tombstones (never resurrect a tombstoned body; refuse `RESURRECTION_BLOCKED`),
   conservation equations; stage into hidden/no-sim staging state; only after full validation
   atomically adopt as live; on any failure keep previous live state (rollback) and report typed
   error; never auto-fallback to legacy save.
5. **Stale/duplicate**: stale `base_revision`/receipt/fence -> `STALE_REVISION`/`STALE_RECEIPT`/
   `STALE_PROVIDER_FENCE`; duplicate restore receipt -> idempotent no-op; late ACK after cancel
   rejected; provider cannot rollback WMS durable revision.
6. **Rollback**: rollback means abandon staging and keep prior live state; it does not rewrite
   durable history or resurrect tombstones; if live state was mutated after capture, admission
   token prevents inconsistent rollback.

## Known blockers / non-claims

- No WMS runtime/API changes in this gate; WMS `WMS_INTEGRATION_READY_BLOCKED` (B1/C1/D1/D2/E1/F/
  PROV-1) remains; water is outside copper v1 scope; this contract needs WMS owner ratification
  and a future implementation gate. No UE/WMS runtime compatibility is claimed.
- `active_patch` snapshots serialize transient particles; whether active patches should be
  persisted at all (vs forcing REST before save) is an owner decision. This contract supports both
  explicitly by recording `quiescence.active_patch` and exact particle fields.
- Machine fixture/validator/tests: `contracts/wms_water_provider_fixtures.json` and
  `tools/wms_contract_check.py`; evidence `evidence/wms-contract.json`.
