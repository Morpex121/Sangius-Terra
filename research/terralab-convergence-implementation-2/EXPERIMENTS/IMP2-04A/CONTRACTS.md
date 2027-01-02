# CONTRACTS — IMP2-04A (изменения контрактов)

## Изменённые контрактные утверждения (WorldSimPersistWorker.h)
- **Durable**: запись становится Durable только после успешного `FExactDedupIndex::Flush()` (fsync+manifest).
  **Новое (F1)**: батч, не добавивший новых pending (все дубликаты/conflict/bad-input), — УСПЕХ без Flush;
  ошибкой I/O считается только реальный сбой Flush (I/O/manifest/segment). Pending при этом не теряется.
- **WaitDurable (F2)**: `true` только при `DurableCount >= Target`; `bStop` будит ожидание, но возвращает `false`.
- **RetryNow (F3)**: дренирует RetryQueue батчами до пустой очереди; `false` при проходе без прогресса
  (I/O сломан) или если worker не запущен. Авто-retry в worker-потоке отсутствует.
- **Caller-retry (F5)**: отказ `Enqueue` (`QueueFullCount/QueueFullBytes`) — не потеря: вызывающий повторяет
  тот же key; журнал (FWsEventLog) авторитетен, sidecar сходится реплеем.
- **Rebuild (F4)**: `FDedupConfig.RebuildMaxRecords` (0 = без изменений) — fail-closed до O(N) аллокации.
- **Stats (F9)**: возвращает копию под мьютексом (не live-ссылку).
- **Portable (F10)**: `int64_t` вместо POSIX `ssize_t` в index.cpp.

## Неизменные инварианты
- Журнал авторитетен, индекс/ledger производны; второй durable authority не создан.
- Refusal ≠ loss; Pending ≠ durable; состояния Pending/Committed/Durable/Retryable/Failed различимы.
- Save schema/defaults/семантика рун не менялись.
