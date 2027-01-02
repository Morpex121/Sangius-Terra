# CHECKPOINT — IMP2-03C (окно 60–90, read-only review A)

- Старт 12:44 +05, упаковка ~12:58 +05 (до 13:10 +05). Только ревью, без изменений кода.
- Reviewed: 02A commit 4ab647e0dd83a0fea478cbe99e8b6bf56cbfad00 (ветка terralab/convergence-impl-2-persistence),
  pinned base 0c4a83f4; приложенный патч применён к чистому клону, SHA 6/6 совпали.
- Findings: F1 P0 (duplicate-only batch → вечный Retryable/Shutdown false), F2 P1 (WaitDurable ложный true),
  F3 P1 (RetryNow не дренит), F4 P1 (rebuild O(N) памяти, +48.9 MiB/200k), F5 P1 (отказы не ретраятся в тесте:
  11465/108535), F6–F11 P2.
- Прогоны: приложенный тест 42/42 PASS (20k), мои негативные 8 PASS/2 FAIL, Windows syntax-only 3/3 rc=0.
- Моя ветка terralab/convergence-impl-2-runtime без изменений (69dc3b04…), push не выполнялся.
- Артефакты: REPORT/CONTRACTS/TESTS/LIMITATIONS/OWNER-DECISIONS/CHECKPOINT, BASELINE.json, CHANGES.tsv (none),
  REPRO/ (patch + test_imp2_02a.cpp + neg_03c.cpp + neg2_03c.cpp), SRC/WorldSimNative (копия байт A),
  LOGS/ (raw), SHA256SUMS, TL-IMP2-03C.zip (+ outer SHA).
- 04 не начинаю до сигнала.
