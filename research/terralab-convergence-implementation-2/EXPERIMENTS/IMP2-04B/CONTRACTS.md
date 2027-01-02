# CONTRACTS — IMP2-04B (agent B: physics; changes in own branch only)

## Ownership (unchanged)
- B: `Materials/MaterialHeatDebitContract.h`, `Materials/MaterialConductivityContract.h`,
  `Materials/MaterialProfile.*`, `Physics/MaterialReactions.*`.
- A: durability journal / exact receipt / reconciliation (no A file touched; no second journal).
- C: admission / debt / retry (no C file touched).
- No save schema, no defaults, no formulas changed; D-2/D-6/R-07/R-09 remained OPEN.

## Two-phase receipt (P0-1)
- `ECommitStatus`: `Committed=0, Refused=1, Duplicate=2, StaleRevision=3, Pending=4, Conflict=5` (additive).
- `FReservation { bValid, bPair, Key, NewEnergyA/B, AppliedA/B, ReqHeatA/B, Revision }`.
- `ReserveAtomic(Base, Heat, Model, Rec, Key, Out, ExpectedRevision=0, bCheckRevision=false)` → `Pending`
  (effect NOT confirmed, revision not bumped) | Duplicate | Conflict | StaleRevision | Refused.
- `ReservePairAtomic(BaseA, HeatA, BaseB, HeatB, Model, Rec, Key, Out, ...)` → same.
- Caller writes the body, then `FinalizeApplied(Key, *OutRevision)` → the entry becomes Applied, revision bumps.
- `AbortReserved(Key)` → entry Aborted, key freed, no revision bump; a later Reserve reuses the slot (key unique).
- `EffectMatchesEnergy(StoredEnergyJ, Reservation, bSecondSide)` → true if the body already holds the target
  (replay after a crash between write and finalize does not write again).
- A replay of a Pending key returns `Pending` (re-drive), never `Duplicate`. `Duplicate` only for Applied.
- `CommitAtomic` / `CommitPairAtomic` (one-shot API): unchanged for untagged callers; for a reserved key they return
  `Pending`, for an aborted key they allow a fresh commit; payload mismatch → `Conflict`.

## Durable seam (P0-2)
- `enum class EDurableState { Unknown, NotApplied, Applied }`.
- `struct IDurableReceiptAdapter { QueryApplied(Key); RecordApplied(Key, NewA, NewB); }`.
- `DurableReceiptAdapter()` holds an optional pointer (default nullptr); `bDurableReceiptWired()`.
- `CheckDurableBeforeCommit(Key)`: no adapter → `Refused` (fail-closed); Applied → `Duplicate`;
  NotApplied → `Pending`; Unknown → `Refused`. B never claims cross-restart durability.

## Thread safety (P1-3)
- `AtomicLedgerMutex()` — one `std::recursive_mutex`; held in CommitAtomic, CommitPairAtomic, ReserveAtomic,
  ReservePairAtomic, FinalizeApplied, AbortReserved, ResetAtomicLedger, CheckDurableBeforeCommit.
  TSan clean. Single-threaded callers pay one uncontended lock.

## Bounded tables (P2-1)
- MaxScopes=64, MaxEntries=256. Scope overflow → `EnsureScope` nullptr → operation Refused
  (`ScopeTableFullEvents`), no aliasing, no revision bump.
- Entry table full → `Commit`/`Reserve` refuse before any revision bump (`LedgerFullEvents`).

## Migration (P2-3/P2-4)
- `TryMigrateLegacyToCanon` refuses baseline < 0, stored < 0, stored > baseline·1.0001, non-finite; OutEC untouched.
- `AnalyzeMigration` sets `bValid=false` and zero fields on non-finite input (fail-closed).
- `CanonRoundTripStable` inverts sigma back to baseline and re-derives sigma (real check, tolerance 1e-4·(1+|S|)).
- Magical comment corrected (legacy NaN Ox -> 0.5*base); behaviour untouched; D-6 OPEN.

## Units
- Energies J (float); revisions/sequences dimensionless; RequestA/B in J (refusal telemetry); no seconds in ledger.
