# TRANSACTION_CONTRACT — D2

Implementation: `src/cpp/CrossSystemTransaction.h` (`FTransactionEngine`),
harness `tests/harness/core.py` (`TransactionEngine`).

## Lifecycle
`snapshot → proposal → validate → reserve → commit | rollback`.

Proposal carries `op_id`, `idem_key`, `expected_epoch`, list of
`{object, from_owner, to_owner}`. All objects are validated before reserve.
Reserve marks holds only; state/epoch do not change. Commit verifies every hold,
updates owner/version atomically, increments epoch, records idempotency key.
Rollback clears exactly this proposal's holds; pre-reserve digest is restored.

## Rules
- One owner per object; `from_owner` must equal current owner or `OWNER_CONFLICT`.
- `expected_epoch != current` → `STALE_EPOCH`; stale acceptance is mutant M03.
- Duplicate `idem_key` is an idempotent replay with unchanged hash; no double apply.
- Duplicate object in one proposal rejected; empty proposal rejected.
- Atomic multi-owner swap: commit is all-or-nothing; validation failure leaves
  state and epoch unchanged.
- Deterministic ordering: transfers sorted by object id; conflict winner is the
  smallest `op_id`, independent of submission/traversal order.
- Failure injected between reserve and commit returns error and exact pre-reserve
  hash (E02, mutation M12 killed).
- Bounded queues/continuation token: ARS planner (E15) retains starved work in
  bounded backlog and returns a continuation token; mutation M13 drops it and fails.
- Bounded work under budget exhaustion never loses work silently.

## Atomicity and crash recovery boundary
D2 transaction engine is single-threaded in-memory atomic commit. It does NOT
claim a distributed transaction or durable crash recovery. Durable journal,
snapshot, region handoff and crash recovery belong to WMS (D11); harness E14
only checks deterministic replay and truncated-journal recovery semantics.
No pointers or transient GPU buffers are serialized as authority.
