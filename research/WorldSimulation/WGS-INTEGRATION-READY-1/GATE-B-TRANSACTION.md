# WGS-INTEGRATION-READY-1 — Gate B transaction/orchestration

**Status:** `GATE_B_OFFLINE_ORCHESTRATION_LOCAL_TEST_ONLY`
**Module:** `tools/wgs/wgs_ref/integration_candidate.py` (offline reference flow only).

## Stage order and explicit owners

`run_candidate_materialization` runs in this fixed order; any refusal stops
before later stages and compensates whatever was staged:

1. `plan_validation_preparation` — WGS reference owner + material/exclusion
   owners (`build_preparation_report`, `build_materialization_request`).
2. `world_authority_precheck` — **WMS owner**: existing state/revision/
   tombstones/edits are authoritative; unknown is never treated as absent;
   no subsystem staging happens before this check passes.
3. `material_authority_spf` — SPF material owner + project/Game authority owner.
4. `representation_ars` — ARS representation owner (recipe id + revision).
5. `budget_sar_optional` — SAR owner (optional advisory only; no actuator).
6. `terrain_staging` — Terrain/Water owner (placement/collision staging).
7. `wms_commit` — **WMS owner** durable commit/receipt authority one module
   boundary call with plan/request/transaction id/revision/receipt bindings.
8. `provider_finalize_cleanup` — owning providers + cleanup owner.
9. `post_commit_history` — Terrain/AM/SPF owners; generator does not own later
   physical history.

## Transaction identity and authority rules

- `derive_transaction_id` hashes plan canonical hash, projection hash,
  world/namespace/region, recipe id/version/sha256, schema/ruleset/generator
  versions, seed, material authority pin and exclusions manifest hash into a
  stable `wgstx-<32hex>` id. Same inputs => same id; different recipe/region =>
  different id; tx id + different payload => `CONFLICT_WMS_TX_ID`.
- Exact repeat of an unmodified committed plan/transaction is
  `NOOP_EXACT_REPEAT_NO_MUTATION` only; it is never a rematerialization grant.
- Existing region edits (`entity_modified`/modified entity) =>
  `REGION_ALREADY_GENERATED_EDITED`; tombstone/`entity_deleted` =>
  `REGION_ALREADY_GENERATED_DELETED`; both are reported together when present.
  Replay/rematerialization never overwrites edits and never resurrects a
  deleted/tombstoned entity.
- Clean generated region with a different plan hash => `REGION_NOT_VIRGIN`;
  changed generator/schema/ruleset pin => `VERSION_MISMATCH`.
- WMS availability/state guards: unknown region => `REGION_UNKNOWN`, state
  `unavailable`/`corrupt`/`version_mismatch`/`unknown` =>
  `REGION_UNAVAILABLE`/`REGION_CORRUPT`/`REGION_VERSION_MISMATCH`/
  `REGION_UNKNOWN`; wrong region => `WRONG_REGION`; stale expected revision =>
  `STALE_REVISION`.
- Two contenders may both pass precheck at revision 0; the first commit wins
  and the second commit with stale revision is refused without mutation.
- No durable store is implemented by WGS. `TestOnlyWmsAuthorityAdapter` wraps
  the existing in-memory reference `WorldMemoryStore` strictly as a
  `test_only=True`, `durable=False` double; real WMS commit authority remains
  `wms_contract_ratified=false`.

## Atomicity / failure / compensation

- Pre-commit failures (validation, authority, material, ARS, SAR, terrain)
  leave WMS state untouched; staged provider records are compensated via
  `abort_*`; no receipts are created.
- WMS commit refusal/injected failure leaves the WMS snapshot unchanged and
  compensates provider staging; retry after failure succeeds with revision 1.
- After a successful WMS commit, provider finalize/cleanup failure is reported
  as `COMMITTED_WITH_CLEANUP_WARNING` with explicit
  `DOCUMENTED_COMPENSATION_NO_WORLD_ROLLBACK` and `cleanup_retry_required=true`:
  WMS commit is authoritative; there is no silent live-matter rollback.
- Water recipe reaches staging and stops at `BLOCKED_SHAPE_CONTRACT` with no
  WMS mutation; this is the expected open owner blocker, not a pass. The same
  orchestrator accepts another recipe (`metal_lab`) without C++ changes or
  recipe special-casing.

## Evidence (offline)

Command:
`python -m unittest tools/wgs/tests/test_integration_candidate.py -v`
Result: **9 tests OK, exit 0**, log
`tools/wgs/evidence/integration_ready_gate_b_transactions.log`
(sha256 `614b3c5cdf4b1818b7f56d08c050a9c9944daa8eca7993889bf84d9f38376605`).
Covers: creation/exact-repeat no-op, copper edit + tree deletion refusal,
WMS unavailable/unknown/corrupt/version mismatch/wrong region, partial stage
failure compensation, WMS commit injected failure atomicity + retry,
finalize failure documented compensation, stable transaction ids/conflict,
concurrent stale revision/migration refusals, invalid preparation fail-closed,
water shape blocker without C++ changes, owner rejection paths.

Machine evidence: `tools/wgs/evidence/integration_ready_gate_b_transactions.json`.
No real WMS/SPF/ARS/SAR/Terrain/UE runtime was called; production/actuator
flags remain false/`NONE_IN_THIS_GATE`.
