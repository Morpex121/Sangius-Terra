# REPORT — IMP2-03C: read-only review of A (IMP2-02A, commit 4ab647e0)

**Статус: REVIEW COMPLETE, findings 1×P0, 4×P1, 6×P2. Изменений не вносил (CHANGES.tsv = none). Ветка A не тронута,
push не выполнялся. UE/GPU/Chaos/Windows runtime NOT_RUN, 1M worker NOT_RUN.**

## 0. Что проверено фактически
- Приложенный кумулятивный патч 02A применён к чистому клону pinned base `0c4a83f4` (`git apply --check` OK),
  SHA256 6/6 совпали с BASELINE 02A (`de2c02cd…`, `abd443de…`, `465d08c1…`, `59665eaf…`, `1d1ac4c4…`, `4c335e9e…`).
- Приложенный `test_imp2_02a.cpp` собран и **перезапущен**: 20k → **42/42 PASS, rc=0** (`LOGS/repro_02a_20k.log`);
  120k перезапущен: **42/42 PASS, rc=0** (`LOGS/repro_02a_120k.log`, queued=11465 refused=108535 — F5).
- Написаны и выполнены независимые негативные пробы `REPRO/neg_03c.cpp`, `REPRO/neg2_03c.cpp` → `LOGS/neg_03c.log`,
  `LOGS/neg2_03c.log`: **8 PASS / 2 FAIL** (FAIL = найденные дефекты A, не дефекты теста) + 4 INFO-наблюдения.
- Windows: `-fsyntax-only -D_WIN32` с минимальным MSVC-подобным shim → 3/3 rc=0, но это **только синтаксис**;
  cross-compile/runtime NOT_RUN (mingw нет).

## 1. Findings (severity, source path+line, команда, expected/actual, предложение владельцу)

### F1 — P0: батч только из дубликатов навсегда «застревает» в RetryQueue; Shutdown всегда false
- **Source**: `project/Source/Game/WorldSimNative/WorldSimPersistWorker.cpp:112-155` (`ProcessBatch`: `Flush` false →
  `return false`), `:186-232` (`RunOnce`: `!bOk` → `RetryQueue.insert`), `:254-268` (`RetryNow`);
  `WorldSimDedupIndex.cpp:1336-1346` (`Flush`: `if (Pending.empty()) { OutError="nothing pending"; return false; }`).
- **Команда**: `/tmp/revbuild/neg2` (P1: 2 одинаковых Enqueue при `BatchRecords=1`) и `/tmp/revbuild/neg03c` (N2).
- **Expected**: дубликат — валидный исход (DuplicateSamePayload); батч завершён, `DurableCount` согласован, Shutdown ok.
- **Actual**: `INFO P1 enqueued=2 durable=1 dup=1 retryable=1 flush_failures=1` → `shutdown_ok=0 err=unflushed records
  remain after shutdown: 1`. Во втором батче все записи — дубликаты уже закоммиченного pending → `Flush()` возвращает
  false «nothing pending» → батч возвращается в RetryQueue → `RetryNow()` снова даёт false (P2: 4 вызова, left=8).
  Итог: событие-дубликат навсегда блокирует Shutdown и навсегда даёт `Retryable`.
- **Предложение**: в `ProcessBatch` различать «нечего flush’ить, потому что все записи — дубликаты» (успех) от реальной
  ошибки I/O; либо `Flush()` при пустом pending возвращать true, если батч полностью обработан как дубликаты;
  `RetryNow`/`Shutdown` не должны считать такой батч незавершённым. Добавить негативный тест «duplicate-only batch».

### F2 — P1: `WaitDurable()` возвращает true при `bStop`, даже если цель не достигнута (ложный durable-сигнал)
- **Source**: `WorldSimPersistWorker.cpp:105-110`: предикат `DurableCount >= TargetDurableCount || bStop.load()`.
- **Команда**: `/tmp/revbuild/neg03c` (N3: `Shutdown`, затем `WaitDurable(999999, 10)`).
- **Expected**: `false` (цель 999999 не достигнута). **Actual**: `INFO N3 wait_after_stop target_unreachable ret=1`.
- **Предложение**: возвращать только `DurableCount >= Target`; остановку сообщать отдельным полем/статусом.

### F3 — P1: `RetryNow()` обрабатывает максимум один батч и не дренит RetryQueue
- **Source**: `WorldSimPersistWorker.cpp:160-170` (`Take = min(BatchRecords, RetryQueue.size())`), `:254-268`.
- **Команда**: `/tmp/revbuild/neg2` (P2: retryable=12, BatchRecords=4, после восстановления манифеста).
- **Expected**: один вызов (или документированный цикл) доводит RetryQueue до 0. **Actual**: `call=1 ok=0 left=8`,
  `call=2..4 ok=0 left=8` (после F1 остаток никогда не уходит).
- **Предложение**: цикл до опустошения или отсутствия прогресса; возвращать число обработанных; описать контракт.

### F4 — P1: `RebuildFromRecords()` не ограничен по памяти (O(N)), вопреки заявлению «bounded RAM»
- **Source**: `WorldSimDedupIndex.cpp:1883-1935`: `std::map<std::string,FDedupRecord> Merged` + `Sorted.reserve`.
- **Команда**: `/tmp/revbuild/neg03c` (N7: 200 000 записей).
- **Actual**: `hwm_before_kib=30504 hwm_after_kib=79400 delta_kib=48896` (≈250 Б/запись). При 1M — порядка 250 MiB;
  1M worker не гонялся. Путь восстановления — единственный не-стриминговый.
- **Предложение**: стриминговый rebuild (внешняя сортировка ранами с бюджетом `CompactBufferBytes`) либо явный лимит
  и документирование O(N).

### F5 — P1: отказ очереди не ретраится ни в worker, ни в приложенном тесте (120k: 11465 admitted / 108535 refused)
- **Source**: `WorldSimPersistWorker.cpp:75-102` (`Enqueue` возвращает `QueueFullCount/Bytes`, ретрая нет);
  приложенный `test_imp2_02a.cpp` bench-цикл: `if (R == Queued) ++Queued; else ++Refused;` — повторов нет,
  проверка только `Queued+Refused==N` и `durable==queued`.
- **Факт (приложенный raw log + повтор)**: `queued=11465 refused=108535` (9.6% покрытия sidecar за бурст).
  «Refusal ≠ loss» держится только потому, что журнал авторитетен и вызывающий обязан повторить — но контракт
  ретрая вызывающим и тест покрытия отсутствуют.
- **Предложение**: задокументировать caller-retry контракт и добавить тест, который повторяет отказы до durable
  (проверить, что покрытие доходит до N), либо дать bounded retry-хелпер.

### F6 — P2: байтовый учёт очереди занижает реальную память
- **Source**: `WorldSimPersistWorker.cpp:77` `Item.Bytes = Key.size()+Digest.size()+EventId.size()+sizeof(FQueueItem)`
  — не учтены ёмкости `std::string`, оверхед аллокатора, блоки deque. «Bounded by 32 MiB» — логический, не RSS-лимит.
- **Предложение**: документировать как логический учёт; при желании — мерить RSS под полной очередью.

### F7 — P2: временные файлы не чистятся после краша; имя temp манифеста не уникально
- **Source**: `WorldSimDedupIndex.cpp:91` `TempPath = Path + ".tmp"` (общее имя для всех процессов),
  `:226-228` `Path + ".tmp." + pid`; `Open()` чистит только superseded, temp не трогает; `IsSegmentFileName`
  игнорирует `seg-*.dedup.tmp.<pid>`.
- **Факт**: после нормального Flush tmp нет (N4: tmp_files=0; N5: manifest_tmp=0); после краша — накопление.
- **Предложение**: уникальные имена temp (pid+seq) и очистка stale temp в `Open()`.

### F8 — P2: `Flush()` возвращает false при успешном коммите манифеста, если не удался auto-compact
- **Source**: `WorldSimDedupIndex.cpp:1404-1412` (`OutError="committed, auto-compact failed: ..."; return false;`).
- **Анализ кода (не воспроизведён end-to-end)**: worker трактует false как не-durable → батч в RetryQueue →
  повтор даёт duplicate-only батч → срабатывает F1 (вечный Retryable).
- **Предложение**: отдельный статус «committed, compaction degraded»; не возвращать батч в retry.

### F9 — P2: гонка данных в `Stats()` (чтение без мьютекса)
- **Source**: `WorldSimPersistWorker.cpp:130-140` (`StatsValue.FlushLatency*` в рабочем потоке без `Mutex`),
  `Enqueue` пишет под `Mutex`, `Stats()` отдаёт `const&` без синхронизации. Тест читает `W.Stats()` параллельно.
- **Предложение**: атомики/снимок под мьютексом; проверить TSAN.

### F10 — P2: Windows-путь не доказан (только syntax-shim), плюс `ssize_t` под MSVC
- **Source**: `WorldSimDedupIndex.cpp` 11 мест `const ssize_t N = Platform::Read*/Write*` (строки 95,136,162,237,371,
  476,574,587,1032,1080,1507,1718) и безусловные `#include <sys/stat.h>/<sys/types.h>` (строки 13-14).
  `Platform.cpp` Windows: `SyncDirectory` → `return true` (no-op, задокументировано), `PublishNoReplace` →
  `CreateHardLinkW` (нужен NTFS) + `DeleteFileW`, без directory durability; `AcquireExclusiveLock` advisory и в `Open()`
  не вызывается.
- **Факт**: `-fsyntax-only -D_WIN32` с моим минимальным shim — 3/3 rc=0; но Linux glibc сам даёт `ssize_t`, поэтому
  shim-проверка этот риск не видит. Cross-compile (mingw) и Windows runtime — NOT_RUN.
- **Предложение**: реальная сборка MSVC/UE; заменить `ssize_t` на `int64_t`/`Platform::I64` в коде индекса;
  проверить поведение `CreateHardLinkW`/`MoveFileExW` на целевом томе; решить вопрос жёсткой блокировки (owner #3).

### F11 — P2: пик RAM в worker-пути и 1M не проверены
- **Факт**: приложенный лог 120k: `rss_delta_kib=4164`, `queue_max=8192`; мой перезапуск 20k: 42/42.
  Реальный неограниченный путь — F4 (rebuild). 1M worker не гонялся (только 20k/120k).
- **Предложение**: 1M прогон отдельным окном с замером VmHWM и cgroup.

## 2. Что подтверждено как корректное (положительные проверки)
- `platform_backend_posix`, `PublishNoReplace` не перезаписывает (link EEXIST), `ReplaceDurable` (rename+dir fsync),
  `AcquireExclusiveLock` fail-closed (N/PASS в `neg_03c`/`repro_02a_20k.log`).
- Pending capacity: отказ явный (`RefusedIO`), состояние не мутирует, после `Flush` повтор принимается (N1 PASS).
- Сбой публикации сегмента сохраняет pending (N6 PASS); после успешного Flush tmp-файлов нет (N4/N5 PASS).
- Orphan fail-closed и `CheckAndRecord` → `RefusedIO` после orphan (42/42 PASS); replay после rebuild: accept=0 dup=100.
- Журнал авторитетен, индекс производный; состояния Pending/Committed/Durable/Retryable/Failed различимы.
- Windows cross-compile/runtime — NOT_RUN (честно заявлено в 02A).

## 3. Приоритеты для владельца A
1. **F1** (P0) — исправить до любого включения worker в production; добавить негативный тест duplicate-only batch.
2. **F2** (P1) — ложный `WaitDurable` = ложный durable receipt.
3. **F3** (P1) — дренаж RetryQueue.
4. **F4** (P1) — память rebuild (особенно перед 1M).
5. **F5** (P1) — контракт ретрая вызывающим + тест покрытия.
6. F6–F11 — P2, по возможности в том же патче.
