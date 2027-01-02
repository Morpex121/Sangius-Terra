# LIMITATIONS — IMP2-04B

1. UE_NOT_RUN / GPU_NOT_RUN / CHAOS_NOT_RUN / WINDOWS_NOT_RUN / soak NOT_RUN; standalone g++ 14.2.0 only.
2. Call sites are modelled line-for-line in drivers; contract headers are real branch code. Only
   `ApplyContactReactionImpl` (tagged path) was converted to two-phase; untagged callers keep the one-shot atomic
   path with no ledger entry and no guard.
3. P0-2 is PARTIAL: there is no durable storage in B's headers. `CheckDurableBeforeCommit` fails closed without an
   adapter; cross-restart idempotency requires A's journal wiring (not done, A owns it).
4. The one-shot `CommitPairAtomic`/`CommitAtomic` API still commits a receipt at call time (by design for untagged
   callers). A caller using the one-shot API and crashing before writing the body is NOT protected; only the
   reserve→finalize path is. The A repro `repro_p0_A` on the one-shot API still shows Duplicate on replay
   (`LOGS/repro_p0_A_on_new.log`) — this is expected and stated, not hidden.
5. `EffectMatchesEnergy` uses float equality against the reserved target; if the body was modified elsewhere
   between reserve and replay, the target is written again (bounded to the reserved target, not the request).
6. `FinalizeApplied` is mandatory after the write; a caller that never finalizes leaves the key Pending, so replays
   re-drive the effect (safe, idempotent through EffectMatchesEnergy) but Duplicate is never returned.
7. Step-invariance is NOT provided: outcome depends on request magnitude (one-shot −1000 J refused, 100×−10 J
   commits 10 times, U=0). Documented as a limitation; no accumulation/debt added (C's zone, owner decision).
8. Cross-process/durable reconciliation of a stale body after Duplicate (A's P2-5) is OPEN; A owns it.
9. `driver_imp201b.cpp` `C6_bounded_ledger_fails_closed` fails under the new fail-closed scope semantics because it
   depended on scope aliasing; left untouched as historical evidence, not a behaviour regression (one-scope
   equivalent passes).
10. Refusal telemetry double counters (P2-2) are NOT fixed; owner decision.
11. No push (no credentials in environment: `could not read Username for 'https://github.com'`); bundle + patches saved.
