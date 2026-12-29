# TRANSACTION-RECOVERY — candidate WMS region-birth handoff (I05)

Status: **candidate proposal only; no production WMS transaction implemented
and no WMS runtime call made.** `wms_contract_ratified=false`,
`WGS_WMS_RUNTIME_INTEGRATION=NOT RUN`, `actuator_grant=NONE_IN_THIS_GATE`.
Existing WGS candidate binding/evaluator:
`tools/wgs/wgs_ref/materialization_preparation.py`;
evidence `materialization_wms_handoff_evidence.json`,
`materialization_preparation_report.json`,
`native_materialization_sandbox_result.json`.
Current WMS real artifacts and gaps: `DEPENDENCY-MATRIX.md` WMS rows and
`tools/wgs/evidence/integration_readiness_dependencies.json`.

## 1. Real WMS mechanisms observed (immutable, read-only)

- Accepted standalone storage core exact pin
  `89026028328ef287a6b189b829c6162c6d2096b6` (`WMS_01B_INDEPENDENT_ACCEPTED_SCOPED`
  only scoped local Windows/NTFS storage core; review archive
  `1156002c12d32d623cf579f2951460c0fe966c3e`).
- Real public operations: `wms::DurableStore::Open()`,
  `Commit(raw_envelope, provider_current_fence=-1)`,
  `VerifyReceipt(receipt, provider_current_fence=-1)`.
- Observed receipt/storage fields: `world_id`, `zone_id`, `identity_namespace`,
  `epoch`, `provider_type`, `provider_version`, `payload_schema_version`,
  `transaction_id`, `base_revision`, `revision`, `snapshot_fence`,
  `checksum_sha256`, `generation_id/file`, `canonical_bytes`,
  `durability_level`, `kind=COMMIT_RECEIPT`.
- Observed constants/names: provider `GAME_COPPER_BODY_ZONE` v1.1, namespace
  `TERRALAB/COPPER_BODY`, durability `DCP_WIN_PROCESS_CRASH_V1`; codes include
  `BOOTSTRAP`, `COMMITTED_OK`, `UNCHANGED_IDEMPOTENT`, `CONFLICT_TX_ID`,
  `STALE_REVISION`, `BASE_REVISION_MISMATCH`, `NON_CONSECUTIVE_REVISION`,
  `EPOCH_REGRESSION`, `RESURRECTION_BLOCKED`, `NAMESPACE_MISMATCH`,
  `MIXED_NAMESPACE_HEAD`, `IO_ERROR`, `REPARSE_POINT_REJECTED`, `LOCK_BUSY`,
  `STORAGE_NOT_HEALTHY`, `STALE_RECEIPT`, `RECEIPT_MISMATCH`,
  `DEGRADED_BACKUP_CORRUPT`.
- Current WMS branch `terralab/wms-01c-r2` HEAD `1d486f9b` is docs-only
  integration handoff; historical runtime local PASS `fa5eb2fb` is historical;
  R3 candidate `ca098220` is `WMS_01C_R3_BLOCKED_REVIEW`; open blockers
  B1/C1/D1/D2/E1/F/PROV-1 remain (`OPEN-BLOCKERS.json`, sha `70b3cbd1...`).

## 2. Gaps vs WGS region birth (explicit, do not assume WMS supports these)

WMS currently **does not** provide:
- WGS `provider_type`/`identity_namespace`/payload binding (fixed copper
  provider); no WGS plan/recipe/seed fields;
- region authority query/virgin/edited/deleted/empty lifecycle semantics;
- durable intent/reservation primitive; staging area protocol; atomic
  region-publication API (storage publication is envelope generation HEAD, not
  WGS world materialization);
- receipt fields for plan canonical hash, recipe/version/seed, material
  authority pin, exclusions pin, `request_id`; no materialization prerequisite
  receipt separate from `COMMIT_RECEIPT`;
- generic rollback of live matter or resurrection protection across WGS
  materialized feature IDs (current `RESURRECTION_BLOCKED` is copper payload
  envelope semantics);
- integrated runtime acceptance/closure (B1/C1/D1/D2/E1/F/PROV-1 open) and
  OS/power-loss/lease-independent guarantees.

## 3. Candidate region-birth protocol (proposed; owner to ratify/implement in WMS)

Request binding (candidate schema `wgs.wms-materialization-request.candidate/1`):
`request_id`, world identity, region/zone identity, proposed identity namespace,
expected virgin head (and revision/epoch/fence if supported), plan canonical
hash, projection hash, recipe/version/seed/generator/ruleset/schema pins,
material authority pin (catalog/schema/authority status/receipt hashes),
exclusions manifest pin/hash, exact receipt scope. Authority comes from WMS
policy/state, never a caller boolean or checksum.

Proposed stages (must be implemented/owned by WMS; WGS only prepares request):
1. **Authority query**: read-only check of region lifecycle/head, WMS health,
   namespace/reparse/lock/authority policy; returns typed state/receipt.
2. **Durable intent/reservation**: persist request identity + expected head
   (or equivalent WMS reservation/intent) before any materialized allocation;
   uniqueness keyed by world/region/plan/request; typed refusal for stale,
   conflicting, wrong namespace, non-virgin.
3. **Staging**: allocate/materialize into owner-approved staging/transient
   space (no live-world publication); WGS/test provider writes staged data
   only; failures roll back staged work; no live region visible.
4. **Validation**: check staged payload invariants, plan/recipe/seed/material/
   exclusion pins, geometry/shape/volume/mass/energy/temperature, exclusions
   coverage, cleanup of temporary objects, resource budget, receipt scope.
5. **Durable commit/publication**: single owner-controlled atomic publication
   (WMS/zone-register or equivalent) with durable generation/receipt bound to
   exact scope; publication idempotent only for exact repeat, conflicting
   payload refused.
6. **Recovery/cleanup**: on recovery, inspect intent/HEAD/staging; either
   finalize exact committed transaction if durable proof complete, refuse/no-op
   exact repeat, or clean staging/return to pre-intent state; never double
   create or stealth fallback to legacy/generator.

## 4. Crash-window matrix (candidate expectations; owner must implement/tests)

| Crash window | Expected recovery | Forbidden result | Owner |
|---|---|---|---|
| Before durable intent | no region materialized; safe retry/virgin | partial body/actor, silent legacy fallback | WMS + provider |
| After intent, before allocation | intent detectable; cancel/expire or exact resume; no body | orphan live body / second virgin | WMS + provider |
| During allocation/staging | staging orphan cleaned/quarantined; live region untouched; retry or refuse typed | published half-region / double create | Provider + WMS |
| After staging validation, before durable commit | staged data recoverable or discarded; no live publish | live world first, receipt later (unsafe) | WMS |
| After durable commit, before publication | committed generation/read receipt reconciles; publication completed/retried idempotently | re-materialize duplicate / stale overwrite | WMS + provider |
| After publication, before cleanup | live region + receipt authoritative; cleanup idempotent; no re-create | duplicate bodies/actors; second virgin | Provider + WMS |
| Exact repeat after full commit | `UNCHANGED_IDEMPOTENT`/no-op prerequisite only; **not** rematerialization grant | reset/replace/duplicate world | WMS + provider |
| Torn/corrupt/unavailable storage | typed `IO_ERROR/STORAGE_NOT_HEALTHY/HEAD_CORRUPT`, fail closed; no fallback | fake receipt/bootstrap on IO | WMS |
| Tombstoned/deleted/edited region | refuse replay/resurrection typed | resurrect deleted feature/IDs | WMS + provider |

## 5. Forbidden cases / required typed failures

Double creation; repeat of virgin; replay across world/region/namespace; stale
revision/epoch/fence; wrong plan/recipe/seed/material/exclusion pin; forged or
duplicated receipt; checksum forgery; unknown/corrupt/unavailable/mismatch;
already-generated edited/deleted/empty region; resurrection tombstone; exact
repeat considered rematerialization permission; synthetic TEST_ONLY receipt
treated as runtime grant. Existing WGS synthetic evaluator
(`evaluate_wms_evidence`) already exercises these vectors on synthetic evidence
and always keeps `materialization_allowed=false`; future runtime tests must
prove them against real WMS + provider with owner slot.

## 6. Minimal test vectors for WMS/provider owners

1. Virgin region + valid authority/reservation/staging/commit/publish -> one
   body; exact receipt bound to full scope; cleanup no leftovers.
2. Exact repeat same request after committed state -> no-op only; no second
   create; explicit no-grant for rematerialization.
3. Wrong world/region/namespace; stale epoch/revision/fence; wrong plan/recipe/
   seed; wrong material/exclusions pin; wrong request/receipt id -> typed reject
   before allocation/publication.
4. Duplicate/conflicting transaction/receipt id; forged checksum; corrupt/
   unavailable/torn store -> fail closed; no bootstrap/fallback.
5. Edited/deleted/empty/tombstoned region -> reject replay/resurrection; no
   automatic rollback of live matter.
6. Crash injection at each matrix row (process crash, not just unit seam) x2
   after owner enables test-only barriers/slot; prove recovery expectations.
7. Failure during staging/validation/publication -> staged cleanup, live region
   unchanged, no receipt until durable commit/publication prerequisites met.

**No WGS production transaction is implemented; owner must first resolve WMS
canonical runtime contract/provider extension and open B1/C1/D1/D2/E1/F/PROV-1.**
