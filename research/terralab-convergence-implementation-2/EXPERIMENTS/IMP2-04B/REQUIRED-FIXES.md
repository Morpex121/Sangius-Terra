# REQUIRED-FIXES — IMP2-04B (what is done, what is still required)

## Done in this window (new commit 17336c50bffaf7be4c6281a0febb0f84bfa1dfaa)
1. **P0-1** — two-phase receipt: `ReserveAtomic` / `ReservePairAtomic` (state Reserved = `Pending`, revision not
   bumped, no Committed claim), `FinalizeApplied`, `AbortReserved`, `EffectMatchesEnergy`. `CommitPairAtomic` /
   `CommitAtomic` now return `Pending` for a reserved key instead of `Duplicate`. Crash-window checked: crash after
   reserve → replay applies once; crash after write before finalize → no double apply; third replay → Duplicate.
2. **Call-site** `Physics/MaterialReactions.cpp` `ApplyContactReactionImpl` (tagged path): reserve → write →
   `FinalizeApplied`; Duplicate returns early; Conflict/Stale/Refused return early. Untagged path unchanged.
3. **P0-2 seam** — `IDurableReceiptAdapter` + `CheckDurableBeforeCommit`: fail-closed without an adapter (Refused),
   Applied→Duplicate, NotApplied→Pending, Unknown→Refused. No durable storage created (A owns it).
4. **P1-2** — `Conflict` status for same key + different payload (payload stored in the entry as ReqHeatA/B);
   `ConflictEvents` counter.
5. **P1-3** — `AtomicLedgerMutex()` (recursive) guards `CommitAtomic`, `CommitPairAtomic`, `Reserve*`,
   `FinalizeApplied`, `AbortReserved`, `ResetAtomicLedger`, `CheckDurableBeforeCommit`. TSan: 0 warnings.
6. **P2-1** — `EnsureScope` returns nullptr (fail-closed, no aliasing); `Commit` refuses before bumping revision;
   callers honour the bool and return Refused. Entry table full: no revision bump.
7. **P2-3** — `TryMigrateLegacyToCanon` validates baseline ≥ 0, stored ≥ 0, stored ≤ baseline; `AnalyzeMigration`
   fail-closed (`bValid`); `CanonRoundTripStable` is a real invert-and-recompute check.
8. **P2-4** — corrected the magical NaN comment (legacy returns 0.5*base for NaN Ox; D-6 OPEN, behaviour unchanged).

## Still required (owner / other agent)
| id | required action | owner |
|---|---|---|
| REQ-1 | Wire `IDurableReceiptAdapter` to A's durable journal (exact receipt + reconciliation on load) | A (durability) — B provides the seam |
| REQ-2 | Wire `FTxnKey` into real untagged call-sites (`RuneFieldSI.h:17`, `MaterialContactReactions.cpp:327`, `RunePhysicsWorldSubsystem.cpp:615`) | cross-owner A/B/C |
| REQ-3 | Decide refusal telemetry canonical counters (`RefusedEvents` vs `RefusedPairEvents`, per-side fields) | owner (P2-2) |
| REQ-4 | Decide step-invariance policy: accumulation/debt for split requests (currently outcome depends on request magnitude) | owner / C |
| REQ-5 | Reconciliation of a stale body after Duplicate when the ledger says applied and the body was restored from a save | A (durable) |
| REQ-6 | If a bound/cap is enabled elsewhere, the old `CommitPairAtomic` one-shot API remains non-durable; document or remove the duplicate path | owner / B next |
| REQ-7 | Old test `driver_imp201b.cpp` `C6_bounded_ledger_fails_closed` encodes pre-04B scope-aliasing semantics (266 distinct scopes); update it to one scope or keep both | B next |
| REQ-8 | UE/UHT/Chaos/GPU/Windows verification of the new call-site | owner (NOT_RUN) |
