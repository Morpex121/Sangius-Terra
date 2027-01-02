# OWNER-DECISIONS — IMP2-03C (для владельца A и координатора)

1. **F1 (P0)**: как трактовать батч из одних дубликатов — успех (рекомендация) или отдельный статус; кто отвечает
   за Shutdown при RetryQueue>0 (сейчас Shutdown false навсегда).
2. **F2 (P1)**: контракт `WaitDurable` — только target или ещё и stop-статус (сейчас ложный true).
3. **F3 (P1)**: `RetryNow` — один батч или дренаж до пустого; нужен ли лимит попыток.
4. **F4 (P1)**: rebuild — стриминговый (бюджет `CompactBufferBytes`) или явный лимит N с документированием O(N);
   до 1M прогнать с замером VmHWM.
5. **F5 (P1)**: caller-retry контракт (кто и как повторяет `QueueFull*`), нужен ли bounded retry-хелпер и тест
   покрытия до N.
6. **F6/F7/F8/F9 (P2)**: логический vs RSS-учёт bytes; уникальные temp-имена и очистка stale temp; статус
   «committed, compaction degraded»; синхронизация `Stats()`.
7. **F10 (P2)**: решение по Windows — реальная MSVC/UE сборка, замена `ssize_t`, NTFS-требование `CreateHardLinkW`,
   жёсткая блокировка в `Open()` (owner #3 из 02A).
8. **F11 (P2)**: 1M worker отдельным окном с замером памяти.
9. Открытые решения 02A (#1 orphan policy, #2 Windows publish path, #3 locks, #4 backpressure consumer, #5 wiring,
   #6 superseded storage) — остаются открытыми; C их не принимал.
