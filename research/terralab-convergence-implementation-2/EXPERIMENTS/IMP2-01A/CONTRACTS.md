# CONTRACTS — IMP2 (этап 01A, владелец A: durability/journal receipt)

## Ownership IMP2
- **A**: durability/receipt — `WorldSimNative/WorldSimDedupIndex.{h,cpp}` (журнал авторитетен, индекс производный).
- **B**: физический validate/commit/ledger (файлы `Physics/*`, `Materials/*`).
- **C**: bounded admission/retry/debt (файлы `World/*`).
- Прямого пересечения файлов нет; интерфейс A→B/C: `FDedupLookup{Outcome,Seq,EventId,Message}`,
  `EDedupOutcome{Accepted,DuplicateSamePayload,Conflict,RefusedBadInput,RefusedIO}`.
- **Pending ≠ durable**: `CheckAndRecord => Accepted` записывает в pending; durable только после `Flush`
  (fsync+link+manifest). `RefusedIO` = отказ, не потеря. `Conflict` = ключ с другим digest, состояние не меняется.
- **Идентификатор**: stable scoped key + digest; `Seq` монотонен; при дубликате возвращается первый `Seq/EventId`.
- **Journal authoritative, sidecar derived**: индекс можно потерять и восстановить `RebuildFromRecords(journal)`;
  второй authority не создаётся. `Open()` fail-closed на orphan/stale.

## Контракт компактификации (IMP2-01A)
| Свойство | Гарантия |
|---|---|
| Память | O(fan-in) + 2×64 KiB на читатель/писатель + 32-bit CRC pass + (N/stride) разреженных ключей; файл целиком не читается |
| Fan-in | `CompactFanIn` ограничивает число одновременно открытых runs |
| Точность | Побайтовое сравнение полного ключа; ключ с разным digest → отказ |
| Overflow | проверка Count/offset/length/размера файла; при нарушении fail-closed |
| Публикация | temp → fsync → link (no overwrite) → unlink temp → fsync dir; затем манифест |
| Поколения | старые сегменты остаются на диске, перечислены `superseded` в манифесте до ack следующим `Open()` |
| Crash | до манифеста — старые сегменты + pending целы; после — новый манифест ссылается на новую генерацию, superseded удаляются при Open |
| Orphan | fail-closed + `RebuildFromRecords` как явный recovery |
