# CHECKPOINT — IMP2-02C (окно 30–60, этап 02)

- Окно сжато (старт 12:44 +05 при границе 12:40): выполнены только P0 пункты этапа 02 и упаковка.
- pinned base 0c4a83f4f4d2c227c5c6eacb695287c810329f9a; prior 01C cf3c40a1f5c1f75c0ddf0f7eb018d8568477d279;
  branch terralab/convergence-impl-2-runtime (worktree sandbox/terra-impl2-C);
  new commit 69dc3b044b6b0570a9553ff0b521b3125cf5e1dd; header e94a8120… → 5e1c167c….
- Сделано: FMemoryReport (байты всех resident-структур), age ticks/seq раздельно, ServiceBudgetCap/MaxDrainedPerDrain,
  CountLostOrInconsistent, shrink guard + ResumeList, DrainedCount/DistinctCount/SeenCount.
- Тесты: driver_02c 34/34, bounded 35/35, driver_imp02c 41/41, regress 5/5, repros 4/4, все rc=0.
- Cumulative patch apply --check OK на чистом клоне (sha 5e1c167c), bundle verify OK, delta-патчи сохранены.
- Push: NOT_PUSHED (только 04). Прежняя ветка/master/cloud-lab не тронуты.
- Артефакты: REPORT/CONTRACTS/TESTS/LIMITATIONS/CHECKPOINT/OWNER-DECISIONS, BASELINE.json, CHANGES.tsv,
  PATCHES (cumulative + delta×2 + bundle), SOURCE-CHANGES, ADAPTERS, CODE, SRC, OLD, LOGS, RESULTS, SHA256SUMS, TL-IMP2-02C.zip.
- Не начинать 03/04 без сигнала координатора.
