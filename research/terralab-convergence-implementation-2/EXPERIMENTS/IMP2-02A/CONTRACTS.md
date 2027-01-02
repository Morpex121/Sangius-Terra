# CONTRACTS — IMP2-02A (владелец A: durability/journal receipt)

## Ownership (без изменений)
- **A**: `WorldSimNative/WorldSimDedupIndex.{h,cpp}`, `WorldSimNative/WorldSimDedupPlatform.{h,cpp}`,
  `WorldSimNative/WorldSimPersistWorker.{h,cpp}` — durability/journal receipt.
- **B**: физический validate/commit/ledger (`Physics/*`, `Materials/*`). **C**: admission/retry/debt (`World/*`).
- Пересечений нет; существующие файлы вне зоны A не менялись.

## Платформенный контракт (WorldSimDedupPlatform.h)
| | POSIX | Windows |
|---|---|---|
| Sync | fsync | FlushFileBuffers |
| SyncDirectory | open+fsync | нет аналога (MOVEFILE_WRITE_THROUGH), возвращает true |
| ReplaceDurable | rename+dir fsync | MoveFileExW(REPLACE_EXISTING\|WRITE_THROUGH) |
| PublishNoReplace | link (EEXIST) | CreateHardLinkW (NTFS, падает при существовании) |
| AcquireExclusiveLock | flock LOCK_EX\|LOCK_NB | LockFileEx EXCLUSIVE\|FAIL_IMMEDIATELY |
- `close()/CloseHandle()` НЕ является durability. Публикация = Sync → (ReplaceDurable | PublishNoReplace).
- `BackendName()` = "posix" | "windows".

## Состояния события (WorldSimPersistWorker.h)
`Pending` (в очереди) → `Committed` (в pending-буфере индекса, ещё НЕ durable) → `Durable` (Flush+manifest
повреждены... успешно завершён), плюс `Retryable` (Flush отказал, батч сохранён) и `Failed` (BadInput/Conflict).
- `Enqueue()` не делает disk I/O; результат: `Queued | QueueFullCount | QueueFullBytes | WorkerStopped | BadInput`.
- Очередь ограничена по числу записей И по байтам. `Shutdown()` дренит и делает финальный Flush.
- Отказ ≠ потеря: батч уходит в RetryQueue и переигрывается явным `RetryNow()`.
- `DurableCount` инкрементируется только после успешного `FExactDedupIndex::Flush()`.

## Неизменное (из IMP-04A / IMP2-01A)
- Журнал авторитетен; индекс производный; `RebuildFromRecords` — восстановление.
- Orphan/устаревший манифест → fail-closed; `superseded`-поколения до ack; формат v1 не изменён.
- Дубликат = точное совпадение ключа и digest; конфликт digest → отказ; pending ≠ durable.
