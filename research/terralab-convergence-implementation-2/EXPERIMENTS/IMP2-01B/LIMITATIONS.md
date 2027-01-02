# LIMITATIONS — IMP2-01B

1. UE_NOT_RUN / GPU_NOT_RUN / CHAOS_NOT_RUN / WINDOWS_NOT_RUN. All runs are standalone g++ 14.2.0.
2. Call sites are modelled, not compiled in UE: AddHeatEnergy, ApplyFieldDelta, ApplyContactReaction
   are mirrored line-for-line in the driver against the real contract header.
3. FAtomicLedger is in-memory and derived — bounded (64 scopes / 256 entries), not durable.
   Durability/journal/receipts remain A's ownership. Pending != durable is preserved.
4. Real callers do not yet pass FTxnKey: RuneFieldSI.h:17, MaterialContactReactions.cpp:327,
   RunePhysicsWorldSubsystem.cpp:615 use the untagged overload (same atomic commit, no duplicate or
   revision guard). Wiring keys/revisions is the next step and touches files outside B's ownership.
5. Bounded ledger saturation is fail-closed (refusal) — a long simulation with more than 256 distinct
   keyed transactions will refuse new keyed transactions until reset/compaction. Scoped cleanup is not
   implemented (owner/C decision; bounded compaction is A's scope).
6. Legacy default bit-identical verified on an 8x8 grid and the 31/31 + 23/23 suites; not a proof for
   all float inputs.
7. R-05 migration discontinuity, R-07 refused reaction heat ownership, R-09 magical conductivity are
   documented only; no behaviour change (stage 02B scope).
8. Save schema unchanged; no version migration; D-2 and D-6 remain OPEN owner decisions.
9. Push not attempted in this window (allowed only at final stage 04); no creds requested/disclosed.
10. The legacy lazy-initialisation write is now deferred to commit time; for accepted debits the final
   state is identical (verified by L1/L3 and the 31/31 + 23/23 suites), for refused debits the state is
   intentionally left untouched (this is the fix, not a legacy change: legacy macro never refuses).
