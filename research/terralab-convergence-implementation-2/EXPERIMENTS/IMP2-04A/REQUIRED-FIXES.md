# REQUIRED-FIXES — IMP2-04A (что осталось до production-включения worker)

1. **F4 (P1)** — реализовать streaming rebuild (внешний merge с бюджетом `CompactBufferBytes`) ИЛИ
   официально принять `RebuildMaxRecords` как политику; прогнать 1M с VmHWM/cgroup.
2. **F9 (P2)** — полностью синхронизировать все счётчики Stats (atomic/снимок под Mutex) и прогнать TSan.
3. **F7 (P2)** — уникальные temp-имена (pid+seq) и очистка stale temp в `Open()`.
4. **F8 (P2)** — отдельный статус «committed, compaction degraded», не возвращать батч в retry.
5. **F6 (P2)** — задокументировать/усилить учёт bytes (реальный RSS под полной очередью).
6. **F10 (P2)** — реальная MSVC/UE сборка, проверка `CreateHardLinkW`/`MoveFileExW` на NTFS, решение по lock.
7. **F11 (P2)** — 1M прогон worker-пути с замером памяти.
8. **F5** — политика caller-retry в реальных call-sites (integration/wiring) — вне этого окна.
