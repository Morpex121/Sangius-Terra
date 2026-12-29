# WGS-REFERENCE-REMEDIATION-1 — TRANSITION MATRIX (R02 / F-NH-04)

Reference model only: `tools/wgs/wgs_ref/world_memory.py` (`wgs.memory-store/1`,
in-memory, no real saves, no WMS implementation). Lifecycle and availability
are now explicit separate queries:
- **lifecycle** (`get_lifecycle`): `uninitialized` (clean declared record) or
  `initialized` (any revision/plan_hash/pinned/entities/tombstones/history/modified).
- **availability** (`get_availability`): `available`, `unknown`, `corrupt`,
  `unavailable`, `version_mismatch`. `get_state` keeps the `wgs.memory-store/1`
  compatibility view (`virgin|generated|availability fault`).

## 1. Initialization and allowed transitions

| Current record | Operation | Target | Result |
|---|---|---|---|
| absent identity | `declare_virgin(new_id)` | new clean `virgin` (uninitialized, available, rev 0) | **allowed** — only creation path for virgin; existing id -> `REGION_EXISTS` no mutation |
| any existing | `set_region_state(id, "virgin")` | virgin | **forbidden** `REGION_NOT_VIRGIN`, snapshot/revision/entities unchanged |
| any existing | `set_region_state(id, "generated")` or invalid state | — | **forbidden** `INVALID_STATE`, no mutation |
| any existing | `set_region_state(id, fault)` where fault in `unknown|corrupt|unavailable|version_mismatch` | availability fault overlay | **allowed** only changes `state` availability view; lifecycle, revision, entities, tombstones, history, pins, plan_hash untouched; no transition back to virgin/generated |
| uninitialized clean virgin (available) | `apply_plan(plan)` | initialized generated, rev+1, `region_created` history | **allowed** if plan valid; staging atomic swap; failure -> `INJECTED_FAILURE`, snapshot byte-identical |
| initialized generated (available, no history/mutation, same plan hash) | `apply_plan(same plan)` | same state, rev unchanged | **idempotent `noop`**, no duplicate entities |
| initialized generated (available) with modified/tombstones/entity modification history | `apply_plan(any)` | — | **forbidden** `REGION_NOT_VIRGIN`, no mutation (empty-generated with tombstones included) |
| initialized generated (available, unmodified, different plan hash) | `apply_plan(other plan)` | — | **forbidden** `REGION_NOT_VIRGIN` |
| initialized generated | `apply_plan(plan)` with pinned version mismatch | — | **forbidden** `VERSION_MISMATCH` (IDs/state/pins unchanged) |
| initialized generated | `edit_entity` active entity | modified attributes, rev+1, `entity_modified` | **allowed**; tombstoned entity -> `ENTITY_TOMBSTONED`; stale rev -> `STALE_REVISION`; failure -> `INJECTED_FAILURE` no swap |
| initialized generated | `delete_entity` active entity | tombstone, rev+1, `entity_deleted` | **allowed**; repeat delete -> `noop` no duplicate tombstone; failure -> `INJECTED_FAILURE` no swap; all entities deleted still `generated` + tombstones, never virgin |
| availability fault (`unknown|corrupt|unavailable|version_mismatch`) | `apply_plan` / `edit_entity` / `delete_entity` | — | **fail closed** `REGION_UNKNOWN|REGION_CORRUPT|REGION_UNAVAILABLE|REGION_VERSION_MISMATCH`, no mutation |
| initialized generated or availability overlay | export -> import | new in-memory store | **allowed** only if snapshot record is internally consistent; no replacement API for existing store |
| any corrupt/contradictory snapshot | `import_snapshot` | — | **fail closed** `(None, [STORE_CORRUPT...])`; never becomes virgin |

No reset/force/override/admin escape hatch exists. A new world is a different
identity/region id/namespace, not a reset of an old one.

## 2. Snapshot importer invariants (`wgs.memory-store/1`)

Format/fields remain compatible with valid historical `/1` snapshots (no field
shape change; same 9 region keys and top-level `format/regions/checksum`).
Importer rejects with `STORE_CORRUPT` and path diagnostics:
- unknown top/record fields; missing record fields; bad types (bool revision
  rejected; non-bool integer revision >=0); non-object regions; invalid state;
  plan_hash not `null` or lowercase 64-hex; pinned not object;
- `virgin` record carrying **any** initialization sign: revision != 0,
  plan_hash != null, pinned non-empty, entities non-empty, tombstones non-empty,
  history non-empty, modified true;
- region_id != map key; entity key != `logical_id`; entity state not
  active/tombstone; duplicate logical identity across regions;
- tombstone list duplicate/missing/orphan; tombstone pointing to active entity;
  entity tombstone without tombstone record; deleted_at_revision invalid;
- history length != revision; revisions not strictly sequential 1..revision;
  first event not `region_created`; history present on virgin;
- initialized availability overlay missing plan_hash/pinned/revision; clean
  uninitialized availability record with stray fields;
- modified=true without modification/deletion history; tombstones/modified
  entities without region modified=true.

Valid historical `/1` roundtrip (including empty generated region, edited +
tombstoned history, availability fault overlays) is tested. Checksum remains
byte-integrity against expected bytes only — it is **not** a signature,
authority, virgin proof or protection against rollback with recomputed
checksum; without a trusted external anchor unknown past history cannot be
recovered. Candidate `/2` (not implemented/ratified) would need an
authoritative WMS anchor/transaction/epoch binding and authenticated receipt.

## 3. What was fixed (F-NH-04 disposition)

- Before: `set_region_state("virgin")` on generated region succeeded, allowed
  re-apply and overwrote revision/entities/history (reproduced in
  `tools/wgs/evidence/native_harness_audit_findings.json` F-NH-04).
- After: setter accepts only availability fault targets; virgin only via
  `declare_virgin` for absent id; snapshot importer rejects virgin-with-history
  and inconsistent records; valid new region creation still works.
- Remaining risk: in-memory reference only; no disk durability, no WMS
  authority or rollback anchor; candidate `/2` open for future owner contract.
