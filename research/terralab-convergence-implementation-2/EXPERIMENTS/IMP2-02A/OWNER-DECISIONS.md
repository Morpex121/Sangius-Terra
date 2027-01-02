# OWNER-DECISIONS — IMP2-02A

1. **Orphan policy (открыто)**: `Open()` fail-closed при orphan-сегментах; auto-adopt по журналу не включён.
   Варианты: (a) требовать явный `RebuildFromRecords`, (b) авто-rebuild при наличии журнала, (c) удалять orphan.
   Сейчас (a).
2. **Windows-путь публикации**: `CreateHardLinkW` требует NTFS; допустимо ли это как требование для
   Windows-установок, или нужен другой no-overwrite путь (например, `MoveFileExW` без REPLACE + проверка)?
3. **Блокировки**: нужна ли жёсткая межпроцессная эксклюзивность индекса (вызов `AcquireExclusiveLock` из
   `Open()`), или достаточно advisory API?
4. **Backpressure-политика потребителя**: при `QueueFullCount/Bytes` — блокировать hot-path, отбрасывать с
   отказом (сейчас отказ возвращается), или расширять очередь? Ответ влияет на C (admission/debt).
5. **Wiring**: включать ли `FPersistWorker`/`RebuildFromRecords` в реальные `FWsEventLog`/WMS (нужен
   Windows-билд и решение владельца по точке вызова).
6. **Хранение superseded-поколений** и цель `CompactBufferBytes=32 MiB` — по-прежнему не утверждены.
