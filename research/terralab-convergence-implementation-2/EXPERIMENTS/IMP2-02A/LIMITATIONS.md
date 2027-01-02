# LIMITATIONS — IMP2-02A

1. **Windows cross-compile NOT_RUN**: `x86_64-w64-mingw32-g++` отсутствует, `apt-get install` требует root.
   Windows-ветка проверена только `-fsyntax-only` с самодельным `windows.h`-shim — это НЕ Windows SDK,
   НЕ линковка и НЕ runtime. Windows runtime NOT_RUN, UE-сборка на Windows NOT_RUN.
2. **Windows-семантика durability**: `SyncDirectory` на Windows возвращает true (нет аналога POSIX dir fsync);
   надежда на `MOVEFILE_WRITE_THROUGH` в `ReplaceDurable`. `PublishNoReplace` использует `CreateHardLinkW` —
   требует NTFS, на FAT/ReFS падает (fail-closed, не перезаписывает). Не проверено на реальном томе.
3. **Блокировки advisory**: `flock`/`LockFileEx` не принудительны — внешний писатель, не уважающий lock,
   не будет остановлен. Автоблокировка на уровне индекса не встроена (`AcquireExclusiveLock` — API, не
   вызывается из `Open()`).
4. **Worker-семантика**: `Enqueue` кладёт в очередь и возвращает `Queued` — это НЕ durable receipt;
   до `Flush` состояние `Committed`. При переполнении очереди возвращается отказ (`QueueFullCount/Bytes`),
   который вызывающий обязан обработать (в текущем коде приложения-потребителя нет).
5. **Нет реального wiring**: `FExactDedupIndex`/`FPersistWorker` не вызываются из `FWsEventLog`/WMS
   (production call-sites не компилировались). `RebuildFromRecords` — API, не автоматика.
6. **Orphan-политика** остаётся открытой (OWNER-DECISIONS.md): auto-adopt не включён, только fail-closed.
7. **Замеры**: worker-бенч на 20k/120k, один прогон, без p95; 1M и 10M не гонялись. Микробенчмарк ≠ FPS.
8. **Известные хвосты IMP2-01A**: разреженный индекс O(N/64) в RAM; дисковая амплификация компактификации;
   `Compact`/`Flush` синхронные внутри себя (async-обёртка — только worker-очередь, не сам Flush).
9. **UE/GPU/Chaos NOT_RUN**; 198/19 — только UE_REPORTED; push не выполнялся (только финал 04).
