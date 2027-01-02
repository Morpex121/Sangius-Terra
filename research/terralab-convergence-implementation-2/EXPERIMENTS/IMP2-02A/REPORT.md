# REPORT — TERRALAB-CONVERGENCE-IMPLEMENTATION-2 / IMP2-02A (этап 02, T+30)

**Статус: IMPLEMENTED / AUTONOMOUS_PASS (42/42 + 2×17/17 + 19/19+7) / PARTIAL (Windows cross-compile NOT_RUN, Windows runtime NOT_RUN, 1M worker-бенч не гонялся) / UE·GPU·Chaos NOT_RUN.**

Предыдущий коммит `74515e361efddc07066bc87dd329d41ed30f3be5` → новый
**`4ab647e0dd83a0fea478cbe99e8b6bf56cbfad00`**, ветка `terralab/convergence-impl-2-persistence`
(база `0c4a83f4f4d2c227c5c6eacb695287c810329f9a`). Зеркало не тронуто (`porcelain=0`).

## 0. Переупаковка 01A (сделано первым действием)
`TL-IMP2-01A-RECOVERED.zip` — SHA256 `5dbfc29548501eb269b1f6906d5eebdf77a8aadd81000ab702bc283fc10f2d08`,
CRC32 `cceb4881`, 16 580 059 Б, **21/21 SHA256SUMS OK**. Из копии удалён только временный
`PATCHES/terralab-convergence-impl-2-persistence.bundle.lock`; содержимое (REPORT/TESTS/LIMITATIONS/CONTRACTS/
OWNER-DECISIONS/CHECKPOINT, CODE, LOGS, SOURCE-CHANGES, PATCHES, BASELINE.json, CHANGES.tsv) не менялось.
Добавлены `RECOVERED-NOTE.md` и перегенерированный `SHA256SUMS` (теперь покрывает commit.patch,
delta.patch, CHANGES.tsv, SOURCE-CHANGES и все payload кроме себя). Эксперимент 01A не повторялся.

## 1. R-05/R-07: платформенный backend (снят `#error` под `_WIN32`)
Новые файлы `WorldSimDedupPlatform.{h,cpp}`: единый интерфейс, две реализации.

| Операция | POSIX | Windows | Документированная гарантия |
|---|---|---|---|
| Sync | `fsync(fd)` | `FlushFileBuffers(h)` | данные+метаданные файла durable; `close()` НЕ durability |
| SyncDirectory | `open(dir)+fsync` | нет аналога; возвращает true | на Windows полагаемся на `MOVEFILE_WRITE_THROUGH` — записано как ограничение |
| ReplaceDurable | `rename(2)` + dir fsync | `MoveFileExW(REPLACE_EXISTING\|WRITE_THROUGH)` | манифест публикуется атомарно |
| PublishNoReplace | `link(2)` (EEXIST) | `CreateHardLinkW` (падает, если цель есть) | перезапись невозможна; требует NTFS — записано |
| AcquireExclusiveLock | `flock(LOCK_EX\|LOCK_NB)` | `LockFileEx(EXCLUSIVE\|FAIL_IMMEDIATELY)` | второй захват fail-closed, не «молча продолжать» |
| ReadAt/WriteAt/Seek/FileSize/ListDir/ProcessId | pread/pwrite/lseek/fstat/opendir/getpid | OVERLAPPED ReadFile/WriteFile, SetFilePointerEx, GetFileSizeEx, FindFirstFileW, GetCurrentProcessId | — |

`WorldSimDedupIndex.cpp` переведён с прямых POSIX-вызовов (14 `::open`, 41 `::close`, 8 `::pread`, 7 `::fsync`,
2 `::link`, 1 `::rename`, 23 `::unlink`, 3 `::stat`, 3 `::fstat`, 3 `::lseek`, opendir/readdir, getpid) на backend;
`#error` под `_WIN32` удалён. Формат сегмента/манифеста (v1) и вся семантика IMP-04A/IMP2-01A не изменены.

## 2. Worker: bounded по bytes и count, batching, backpressure, shutdown, propagation
Новые файлы `WorldSimPersistWorker.{h,cpp}`. `Enqueue()` не делает disk I/O — только кладёт в очередь
(измерено отдельно от `Flush`: avg 0.33–0.46 µs, max ~65 µs на запись; flush_ns_total 29–31 мс на 20k).
- Очередь ограничена `MaxQueueRecords` (4096) И `MaxQueueBytes` (32 MiB) — при переполнении возвращается
  `QueueFullCount`/`QueueFullBytes`, рост не безграничен (20k: queued 9 961 / refused 10 039, queue_max 8192 = cap).
- Батчи по `BatchRecords`/`BatchBytes`; `Shutdown()` дрейнит очередь, финальный `Flush`, join.
- Ошибка `Flush` распространяется: батч остаётся в `RetryQueue` (Retryable), `RetryNow()` — явный повтор;
  автоматического бесконечного спина нет (проверено: flush_failures=3337 при подменённом манифесте,
  retryable>0, затем retry после восстановления → успех).
- **Явные состояния**: `Pending → Committed → Durable` плюс `Retryable` и `Failed` (enum `EPersistState`
  + `PersistStateName`); `EnqueueResultName`: Queued/QueueFullCount/QueueFullBytes/WorkerStopped/BadInput.
- Событие НЕ подтверждается до durable-границы: `DurableCount` растёт только после успешного `Index.Flush()`.
  `Pending`/`Committed` не переживают рестарт как receipt (проверено `w2`).

## 3. Journal authoritative / reconciliation / orphan
- `FWsEventLog::Events` не изменялся; индекс — производный sidecar (`RebuildFromRecords`).
- Reconciliation после потери индекса: удалены manifest+segments → `Open` ok → `RebuildFromRecords(Journal)` →
  повтор журнала 100 записей: `accept=0 dup=100` (повтор не меняет мир дважды).
- Orphan (манифест есть, сегменты есть без ссылки / манифеста нет) — по-прежнему fail-closed;
  неподтверждённое событие не является durable receipt (`orphan.fail_closed`, `orphan.not_durable_receipt`).
  Политика auto-adopt остаётся открытым решением владельца (OWNER-DECISIONS.md).

## 4. Тесты (все rc=0)
| Лог | Команда | Результат |
|---|---|---|
| `LOGS/test_02a_20k.log` | `t3 20000 /tmp/imp2a_run` | **42/42 PASS** |
| `LOGS/test_02a_120k.log` | `t3 120000 /tmp/imp2a_120k` | 42/42 PASS, enqueue avg 1.912 µs, drain 233 мс, RSS +4.2 MiB |
| `LOGS/check_04a_on_02a.log` | `c6` (контрпримеры ревью C) | 26/26 PASS |
| `LOGS/regress_imp2_01a_120k.log` | `t2b 120000` (01A-компактификация) | 17/17 PASS |
| `LOGS/regress_imp01a_driver.log` | `drv06 all` | 19/19 checks, 7/7 negatives DETECTED |
| `LOGS/windows_syntax_shim.log` | `-fsyntax-only -D_WIN32` с ручным shim | 3/3 rc=0 (**только синтаксис, не Windows**) |

## 5. Windows: честно
`x86_64-w64-mingw32-g++` в песочнице отсутствует (`apt install` требует root). Cross-compile — **NOT_RUN**.
Windows-ветка проверена только `-fsyntax-only` с самодельным `windows.h`-shim (`INCLUDES/windows-syntax-shim.h`):
это НЕ Windows SDK, НЕ доказывает ни поведения, ни линковки, ни durability. **Windows runtime NOT_RUN.**
Blocker снят на уровне «кандидат собирается не только под POSIX»; реальная Windows-сборка UE — за Codex.

## 6. Не сделано
1M worker-бенч (только 20k/120k), 10M, вызовы `RebuildFromRecords` из production `FWsEventLog`/WMS
(реальные call-sites не компилировались — долина между sidecar и движком остаётся), Windows-бэкенд не
линковался и не запускался, `flock`/`LockFileEx` — advisory (внешний процесс может игнорировать).
