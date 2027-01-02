# LIMITATIONS — IMP2-04A

1. **F4 PARTIAL**: `RebuildFromRecords` остаётся O(N) (200k = +48896 KiB). Добавлен только opt-in cap
   `RebuildMaxRecords` (fail-closed до аллокации, 0 = старое поведение). Streaming rebuild — OPEN.
2. **F10 PARTIAL**: `ssize_t` заменён на `int64_t`; реальной MSVC/UE сборки нет, Windows runtime NOT_RUN.
   `SyncDirectory` на Windows — no-op (задокументировано в Platform.h), `CreateHardLinkW` требует NTFS.
3. **F9 PARTIAL**: `Stats()` отдаёт копию под мьютексом, но worker-поток пишет часть счётчиков вне Mutex.
   TSan не запускался в этом окне.
4. **F6/F7/F8 OPEN**: логический учёт bytes; temp после краша; auto-compact false. F11: 1M worker выполнен (peak VmHWM 11016 KiB), но rebuild-путь остаётся O(N).
5. Изменения — только standalone C++20 в ветке A; UE/GPU/Chaos/Windows runtime — NOT_RUN.
6. Push не выполнялся (нет авторизованного доступа), доставка bundle+patch.
