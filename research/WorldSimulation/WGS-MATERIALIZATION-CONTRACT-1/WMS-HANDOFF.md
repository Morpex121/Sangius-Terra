# WMS-HANDOFF — M03 candidate request/receipt binding (WGS side only)

Status: **candidate only; NOT RATIFIED; WMS runtime NOT RUN / NOT CALLED.**
No WMS state machine, storage, transaction writer, lifecycle reset or fake WMS
API was implemented. Evidence: `tools/wgs/evidence/materialization_wms_handoff_evidence.json`.
Code: `tools/wgs/wgs_ref/materialization_preparation.py` (WGS-side pure
candidate validation only).

## 1. Actual immutable WMS artifacts found locally (read-only git objects)

- Candidate code pin: `89026028328ef287a6b189b829c6162c6d2096b6`
  (`terralab/wms-01b-r2`), parent `2ec099f37b09a89c4e4bd9dda5e1afc199da36b1`.
- Independent review archive: docs-only commit
  `1156002c12d32d623cf579f2951460c0fe966c3e` (diff vs candidate only under
  `docs/WMS/WMS-01B-R2/review/`, 26 files). Verdict archived:
  `WMS_01B_INDEPENDENT_ACCEPTED_SCOPED` for exact candidate `89026028...`,
  scoped to local Windows/NTFS trusted-root process-crash storage core only.
- Status flags observed: `wms_storage_core_implemented=true`,
  `wms_01b_independent_review_accepted_scoped=true`, **`wms_contract_ratified=false`**,
  `wms_runtime_integration=false`, `wms_implementation=false`,
  `wms_01c_started=false`, OS/power-loss durability UNKNOWN,
  `lossless_eviction_verified=false`, `sar_runtime_integration=false`,
  `actuator_grant=NONE_IN_THIS_GATE`.
- Blob hashes recorded in evidence for `core/wms_storage.h`,
  `core/wms_storage.cpp`, `effective/WMS-ENVELOPE-SCHEMA.v1.1.json`,
  `review/REVIEW-STATUS.md`.

## 2. What WMS actually has today (names/semantics found)

Public operations in `wms::DurableStore`: `Open()`, `Commit(raw_envelope,
provider_current_fence=-1)`, `VerifyReceipt(receipt,
provider_current_fence=-1)`. `wms::Receipt` kind `COMMIT_RECEIPT`; observed
provider/namespace constants: `GAME_COPPER_BODY_ZONE`, provider/payload
version `1.1`, identity namespace `TERRALAB/COPPER_BODY`, durability level
`DCP_WIN_PROCESS_CRASH_V1`. Receipt binds `world_id`, `zone_id`,
`identity_namespace`, `epoch`, `provider_type/version`, `payload_schema_version`,
`transaction_id`, `base_revision`, `revision`, `snapshot_fence`,
`checksum_sha256`, `generation_id/file`, `canonical_bytes`, `durability_level`.
Storage core enforces namespace/reparse confinement, typed read outcomes, lock,
CAS revision/epoch/fence transitions; exact transaction retry ->
`UNCHANGED_IDEMPOTENT`, conflicting same transaction id -> `CONFLICT_TX_ID`;
tombstone anti-resurrection -> `RESURRECTION_BLOCKED`; stale/forged/foreign
receipts -> `STALE_RECEIPT` / `RECEIPT_MISMATCH` / namespace errors. These are
scoped copper storage mechanisms, not a WGS materialization contract.

## 3. What WMS does NOT have — owner decisions required

- no WGS `provider_type`/`identity_namespace` or WGS plan/recipe/seed payload;
- no receipt fields for plan canonical hash, recipe/version/seed, material
  authority pin, exclusions pin, or `request_id`;
- no WGS region lifecycle/availability query (virgin/generated/edited/deleted/
  empty) or world-generation transaction semantics;
- no materialization authorization receipt/actuator grant — `COMMIT_RECEIPT` is
  a storage prerequisite only, not eviction/materialization permission;
- no generic durable rollback of live matter; checksum is integrity, not
  authentication/authority; OS/power-loss and WMS-01C remain UNKNOWN/NOT RUN.

## 4. Candidate request/receipt binding (WGS side, TEST_ONLY evidence)

Schemas: `wgs.wms-materialization-request.candidate/1`,
`wgs.wms-materialization-receipt-binding.candidate/1`,
`wgs.wms-contract-evidence.candidate/1`.

Request binds: scope (`world_id`, `region_id`, proposed
`identity_namespace = WGS/<world_id>/<region_id>` marked owner-mapping-required),
expected virgin head, plan pin (plan hash, projection hash, recipe id/version/
hash, seed, generator/ruleset/schema versions), material authority pin (Game
catalog hash, SPF pin/hash, unresolved status, receipt hashes), exclusions pin
(manifest schema/hash/status), required receipt scope and request ID/hash. No
runtime grant; no production WMS names emulated.

Synthetic evidence fixture:
`tools/wgs/fixtures/materialization/wms_test_only_valid_evidence.json` is
explicitly `synthetic_test_only=true`, `test_only=true`, `runtime_grant=false`,
`wms_contract_ratified=false`; it is **not** a real WMS response or grant.
Evaluator `evaluate_wms_evidence` always returns
`materialization_allowed=false`, `physical_apply_allowed=false`,
`production_authorized=false`, `runtime_grant=false`.

Vectors proven independently in `tools/wgs/tests/test_materialization_contract.py`:
valid virgin test-only prerequisite accepted only as `PREPARATION_PREREQUISITE_VALID_TEST_ONLY`;
exact repeat after generation is `EXACT_REPEAT_NOOP` and **does not** authorize
rematerialization; wrong world/region/namespace; stale revision/epoch;
conflicting plan replay; wrong recipe/material/exclusions/projection pins;
malformed/forged checksum; duplicate receipt; unknown/corrupt/unavailable/
IO-error/lock/namespace-mismatch; already generated edited/deleted/empty/unknown/
corrupt/unavailable region — all fail closed (or no-op without grant).

## 5. Owner decisions needed

1. Ratify or reject WMS canonical runtime contract status (currently not
   ratified; independent scoped acceptance covers storage core only).
2. Decide whether WMS adds a WGS provider/namespace and plan/request-id receipt
   extension, and whether a materialization-prerequisite receipt is separate
   from `COMMIT_RECEIPT`.
3. Define WGS region lifecycle/virgin/edited/deleted/empty reporting and
   expected revision/epoch/fence mapping; define replay/no-op vs rematerialization.
4. Keep `wms_contract_ratified=false` and `WGS_WMS_RUNTIME_INTEGRATION=NOT RUN`
   until external ratification + separate runtime gate; no WMS call in this gate.
