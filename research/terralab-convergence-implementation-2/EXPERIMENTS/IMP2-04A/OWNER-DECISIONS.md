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
