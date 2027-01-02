# CONTRACTS — IMP2-01B (agent B: physics)

## Ownership split (IMP2 interface)
- B (this window, actual code): physical validate/commit atomicity of the material heat debit and the
  contact reaction. Files edited: Materials/MaterialHeatDebitContract.h, Materials/MaterialProfile.h,
  Materials/MaterialProfile.cpp, Physics/MaterialReactions.h, Physics/MaterialReactions.cpp.
  Materials/MaterialConductivityContract.h unchanged.
- A (not touched): durability journal / world receipt (authoritative on disk), compaction, Windows.
  The in-memory FAtomicLedger added here is DERIVED, bounded, not durable storage, and is NOT a second
  authority for durability. Pending != durable is preserved: this ledger records physical commits only.
- C (not touched): admission / debt / retry / fairness.
- Untouched: save schema (ZoneSaveGame.h, ZoneBodyPersistence/Restore), ChemTuning,
  MaterialContactReactions.cpp, RunePhysicsWorldSubsystem.cpp, EMNetworkSubsystem.cpp, WMS, master/cloud-lab.

## K1. Atomic commit contract — MaterialHeatDebitContract.h (NEW in IMP2-01B)
Units: energies in J (float); counts/revisions dimensionless.
- FTxnKey { ScopeId, Sequence, Generation } — stable scoped identity, monotonic per-scope sequence,
  restore/owner generation (0 = default).
- ECommitStatus { Committed, Refused, Duplicate, StaleRevision }.
- FCommitResult { Status, NewEnergyJ, AppliedDeltaJ, Revision };
  FPairCommit { Status, NewEnergyA/B, AppliedA/B, Revision }.
- FAtomicLedger — bounded (MaxScopes=64, MaxEntries=256), in-memory, derived: scopes with revision and
  committed count, entries for idempotency, counters StaleRevisionEvents, DuplicateEvents,
  LedgerFullEvents (entry table), ScopeTableFullEvents (scope table).
- CommitAtomic(BaseEnergyJ, HeatJ, Model, Rec, Key, ExpectedRevision, bCheckRevision).
- CommitPairAtomic(BaseA, HeatA, BaseB, HeatB, Model, Rec, Key, ExpectedRevision, bCheckRevision).
- ResetAtomicLedger().

Semantics (implemented and tested):
1. Validate-then-commit: inputs and revision checked before any state is written.
2. Refuse before mutation: on Refused/Duplicate/StaleRevision the result carries the unchanged base
   energy and AppliedDeltaJ == 0 (pair: both 0). A refusal is never reported as heat release.
3. Duplicate is idempotent: a committed key re-submitted returns Duplicate with no second mutation.
4. Stale revision is refused with no mutation.
5. Bounded and fail-closed: when the entry table is full, the transaction is refused (no mutation,
   LedgerFullEvents), so idempotency is never silently lost. Scope-table saturation is counted
   separately (ScopeTableFullEvents) — never silent unbounded growth.
6. Generation separates a restored body from pre-restore transactions.
7. Retry after refusal allowed (refusal != lost): a refused key leaves no entry; a later valid request
   with the same key commits once.
8. Accounting exactly once: refusal counters incremented by the contract only.

## K2. Call sites (actual code, not model)
- FMaterialProfile::AddHeatEnergy (MaterialProfile.cpp): the legacy lazy initialisation
  (InternalEnergy_J <= 0 && Temperature_K > 0) is evaluated as a BASE VALUE and no longer written
  before the debit is decided. A refused debit leaves the profile byte-identical. Macro off -> exact
  Alpha05 max(0,U+Q) arithmetic (bit-identical, verified 0/64). Macro on -> canon refusal.
  New helper ApplyCommittedEnergy(NewEnergyJ, MassKg) writes only an already-validated energy and
  re-derives Temperature_K/Phase/SolidFraction.
- FMaterialProfile::ApplyFieldDelta: one CommitAtomic on the exact base AddHeatEnergy would use;
  dQ = max(m,0) * cp(phase) * Delta.Temperature * dt_s [J]; writes via ApplyCommittedEnergy only
  when Committed. New transactional overload ApplyFieldDeltaTxn(..., Key, ExpectedRevision, bCheckRevision).
- MaterialReactions::ApplyContactReaction: both sides validated and committed in ONE CommitPairAtomic
  transaction. ContactReactionProgress consumed only after the pair commits; a refused pair leaves both
  profiles and the progress unchanged and records one refusal.
  New ApplyContactReactionTxn(..., Key, ExpectedRevision, bCheckRevision).
- Real call sites found (not modified): Runes/RuneFieldSI.h:17 -> ApplyFieldDelta;
  Materials/MaterialContactReactions.cpp:327 and Runes/RunePhysicsWorldSubsystem.cpp:615 ->
  ApplyContactReaction; AddHeatEnergy callers unchanged. These callers do not yet pass FTxnKey; the
  untagged path is the same atomic transaction with no duplicate/revision guard (stated limitation).

## K3. Not changed / open owner decisions
- Default macros remain 0 -> Legacy model; legacy arithmetic bit-identical (L1 0/64 diffs).
- Save schema unchanged; no version migration; D-2 (model switch policy) and D-6 stay OPEN.
- R-05 discontinuity, R-07 refused-energy ownership, R-09 magical conductivity: documented only (02B).
