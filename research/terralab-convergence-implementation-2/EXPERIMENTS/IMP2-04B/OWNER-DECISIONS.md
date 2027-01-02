# OWNER-DECISIONS — IMP2-04B (nothing auto-activated)

| id | question | status / recommendation |
|---|---|---|
| D-2 | Conductivity model / migration policy | OPEN. Default Legacy unchanged. Migration validation tightened (P2-3) but still opt-in. |
| D-6 | NaN policy | OPEN. Magical/electrical legacy behaviour unchanged; only a wrong comment fixed (P2-4). |
| R-07 | Refused heat ownership/carry | OPEN. Refusal unchanged: no release, no carry; counters untouched. |
| R-09 | Magical contract canonical choice | OPEN. Separate contract unchanged in arithmetic. |
| RV-01 / P0-1 | Receipt before effect | **Seam + two-phase fixed in B**: reserve→write→finalize with Pending replay, abort frees key. Owner to confirm the API shape (`ReservePairAtomic` + `FinalizeApplied` + `EffectMatchesEnergy`) is acceptable for the tagged call-site. |
| RV-02 / P0-2 | Cross-restart idempotency | **OPEN — needs A**: wire `IDurableReceiptAdapter` to A's durable journal. Without it `CheckDurableBeforeCommit` refuses (fail-closed). No second journal. |
| RV-03 / P1-2 | FTxnKey in untagged call-sites (`RuneFieldSI.h:17`, `MaterialContactReactions.cpp:327`, `RunePhysicsWorldSubsystem.cpp:615`) | OPEN — cross-owner. Conflict status now exists for tagged callers. |
| RV-04 / P1-3 | Thread safety | **FIXED** (one recursive mutex; TSan clean). Owner to confirm the lock cost is acceptable on the game thread. |
| RV-05 / P1-1 | Step invariance | OPEN — decision needed: accept as limitation or add accumulation/debt (C). B documents, does not invent. |
| RV-06 | Duplicate reconciliation of a stale body | OPEN — A durable reconciliation. |
| RV-07 / P2-1 | Scope overflow / revision bump | **FIXED** fail-closed, no aliasing. |
| RV-08 / P2-2 | Refusal telemetry double counters | OPEN — telemetry only, not changed. |
| RV-09 / P2-3 | Migration validity | **FIXED** validation + real roundtrip + fail-closed analysis. |
| RV-10 / P2-4 | Magical NaN comment | **FIXED** (comment); D-6 OPEN. |
| new-02/new-03/new-04 | FTxnKey adoption, ledger saturation, baseline EC source | OPEN (ledger saturation now fail-closed on scope and entries). |
| push | Own branch publication | **NOT_ATTEMPTED** — no credential in environment; bundle + patches preserved. Not a GitHub push. |
