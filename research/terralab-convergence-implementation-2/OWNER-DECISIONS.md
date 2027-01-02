# Решения владельца

Открытые варианты не включать в production default и не трактовать как утвержденные.


## A: IMP2-04A
# OWNER-DECISIONS — IMP2-04A

| id | вопрос | статус | факт 04A |
|---|---|---|---|
| 03C-F1 | duplicate-only батч — успех? | **РЕШЕНО в коде** (успех) | `ProcessBatch`: нет новых pending → success; pending flush сохранён |
| 03C-F2 | WaitDurable: только target или stop? | **РЕШЕНО в коде** | true только при достижении target; stop → false |
| 03C-F3 | RetryNow: один батч или дренаж? | **РЕШЕНО в коде** | дренаж до пустой/без прогресса; контракт в заголовке |
| 03C-F4 | rebuild: streaming или лимит? | **OPEN (владельцу)** | добавлен opt-in `RebuildMaxRecords`; streaming — решение владельца |
| 03C-F5 | caller-retry контракт | **РЕШЕНО в коде+доке** | контракт в заголовке + тест; политика вызова — у вызывающего (owner C у admission) |
| 03C-F6..F8 | bytes/tmp/auto-compact | OPEN | не менялось |
| 03C-F9 | Stats sync | PARTIAL → OPEN | копия под мьютексом; полная синхронизация писателей — решение |
| 03C-F10 | Windows (ssize_t, NTFS, lock) | PARTIAL → OPEN | int64_t сделан; реальная сборка/политика блокировки — решение владельца |
| 03C-F11 | 1M замер | OPEN | отдельное окно |
| 02A#1..6 | orphan policy, Windows publish, locks, backpressure consumer, wiring, superseded | OPEN | не принимались |



## B: IMP2-04B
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



## C: IMP2-04C
# OWNER-DECISIONS — IMP2-04C

1. **P0-1 форма фикса**: принять copy/rewalk (0/5000, но +698/5000 repeat enqueues) или делать per-edge bit cursor
   (0 повторных обходов, сложнее и новый код без теста) — решает владелец. Сейчас интегрирован rewalk.
2. **Ре-включение bound/cap в production**: NO (default OFF). Требуется регресс на целевом масштабе и решение по
   SliceRouter retry (P2-2) до любого включения.
3. **P1-4**: вводить ли cap на enqueues (сделает Drain O(Bound×Budget) → O(1) по работе) — это изменит fairness;
   нужен отдельный тест starvation/fairness.
4. **P2-2 SliceRouter.cpp:113**: добавить retry-цикл в SliceRouter (cross-owner) до включения bound.
5. **1M**: отдельным окном с замером VmHWM/временем (200k занял ~1.9 с компиляции/прогона; 1M не гонялся).
6. **Durable overflow с A**: не создавался; нужен контракт «refused → caller retry → journal» (A).
7. Открытые решения 02C/01C (#V limit, remote call-site, ARS/governor confirmation) остаются.

