# REPORT — TERRALAB-CONVERGENCE-IMPLEMENTATION-2 / IMP2-01A (этап 01, окно 0–30)

**Статус: IMPLEMENTED / AUTONOMOUS_PASS (17/17 + регрессии 26/26 и 19/19) / PARTIAL (10M не запускался; async/Windows/UE — NOT_RUN).**
Ветка `terralab/convergence-impl-2-persistence` от `b781bfade7ea22914f48d7e04c6c6823c2b3da11`
(база `0c4a83f4f4d2c227c5c6eacb695287c810329f9a`), новый коммит **`74515e361efddc07066bc87dd329d41ed30f3be5`** (reconstructed=false).

## 1. Воспроизведение дефекта R-04 на исходном коде

`Compact()` в ветке IMP-04A собирал все записи в `std::map<std::string,FDedupRecord>` и затем
в `std::vector` — O(N) RAM на пике. Baseline (IMP-01A, 1M): **rss_delta = +403 572 KiB**, диск 54 MiB,
write 29 119 мс. `ReadSegmentInfo()` и `WriteSegment()` дополнительно грузили/собирали файл целиком
(`ReadWholeFile`, `std::string Bytes` на весь сегмент).

## 2. Что реализовано (реальные C++ изменения)

Только `project/Source/Game/WorldSimNative/WorldSimDedupIndex.{h,cpp}` (владелец A, 0 пересечений с B/C).

**Потоковая компактификация (k-way merge, ограниченный fan-in):**
- `FSegmentStreamReader` — чтение записи с `pread` по таблице смещений, фиксированный 64 KiB буфер.
- `FSegmentStreamWriter` — temp-файл данных + temp-файл смещений, фиксированные 64 KiB буферы,
  счётчик записей патчится в заголовок, таблица смещений и 28-байтовый трейлер дописываются,
  CRC считается потоково по `[0, CrcEnd)`; публикация `fsync → link() → unlink temp → fsync dir`
  (без перезаписи).
- `Compact()` — слияние runs группами по `CompactFanIn` (по умолчанию 8, в тестах 4) до одного run;
  каждый промежуточный проход — валидный сегмент (`tmp-merge-*.dedup`), удаляется после успеха.
  Точная дедупликация — побайтовое сравнение полного ключа, при совпадении ключа с разным digest —
  отказ `compaction conflict for key` (не «hash равен ⇒ дубликат»).
- **Поколения:** манифест пишется до подмены состояния; старые сегменты НЕ удаляются при компактификации,
  а перечисляются строками `superseded <name>`; удаляются только при следующем `Open()` после проверки
  новой генерации (ack). Список superseded переносится между компактификациями.
- `ReadSegmentInfo()` — потоковая верификация (magic/version/layout/CRC по 64 KiB окну + проход по
  таблице смещений) и разреженный индекс (1 ключ на 64 записи) без загрузки файла целиком.
- `WriteSegment()` — потоковый, без `std::string` на весь сегмент.
- Проверки overflow: `Count > (FileSize-16)/8`, `OffsetsBegin > FileSize`, `FileSize != CrcEnd+GTrailer`,
  `DataEnd != OffsetsBegin`, длины полей > 4096, обрыв записи/таблицы → fail-closed.
- `Open()`: `superseded`-сегменты допустимы и удаляются только после успешной валидации;
  неизвестный сегмент на диске по-прежнему даёт `manifest is stale` (fail-closed); orphan без манифеста —
  fail-closed (сохранено из IMP-04A).

Конфиг: `CompactBufferBytes = 32 MiB` (настраиваемая цель, НЕ production requirement), `CompactFanIn = 8`,
`CompactSparseStride = 64`. Метрики: `CompactionPasses`, `CompactionDuplicatesRemoved`,
`CompactionTempPeakBytes`, `CompactionRecordsEmitted`.

## 3. Измерения (сопоставимые нагрузки, `-O2`, один прогон)

| N | write_ms | RSS delta | baseline IMP-01A RSS delta | сегментов | диск | merges/passes |
|---|---|---|---|---|---|---|
| 20 000 | 97 | **+6 468 KiB** | — | 3 | 1.0 MiB | 0 |
| 120 000 | 2 559 | **+16 964 KiB** | +12 656 (IMP-01A, иной кэш/сегменты) | 7 | 10.3 MiB | 1/1 |
| 1 000 000 | 36 534 | **+20 016 KiB** | **+403 572 KiB** (IMP-01A) | 3 | 454 MiB | 15/15 |

1M: пик в процессе +19 488 KiB, `emitted=7 987 200` записей через 15 проходов, диск 454 MiB
(против 54 MiB ранее — плата за потоковость и хранение superseded-поколений до ack).
`run_1m.log`: `SUMMARY pass=17 fail=0`, reopen ok, 2000/2000 дублей с диска, `reopen_ack_removes_superseded`.
`run_120k.log`: 17/17. `run_20k.log`: 17/17.

## 4. Негативные контроли (все PASS)

`neg_truncated_fail_closed` (обрезка 10 байт → `segment end magic mismatch`),
`neg_corrupt_crc_fail_closed` (порча байта → `segment crc mismatch`),
`neg_orphan_fail_closed` (манифест удалён → `orphan segments without manifest: recovery required`),
`old_gen_listed_in_manifest` + `old_gen_files_kept` (5 файлов на диске до ack),
`reopen_ack_removes_superseded` (сегментов 1 после Open),
`compaction_equivalence_60_of_60`, `dup_2000_after_reopen`.

## 5. Регрессии

- `LOGS/check_04a_on_imp2.log` — 26/26 PASS (контрпримеры ревью C, включая R-01/R-01b/R-02/R-03).
- `LOGS/regression_imp01a_on_imp2.log` — 19/19 checks, 7/7 negatives DETECTED, rc=0.

## 6. Git / артефакты

- Ветка `terralab/convergence-impl-2-persistence` от `b781bfa`, коммит `74515e361efddc07066bc87dd329d41ed30f3be5`.
- `PATCHES/imp2-01a-cumulative-from-base.patch` (94 025 Б) — `git diff --binary` от `0c4a83f4`, `apply --check` PASS.
- `PATCHES/imp2-01a-delta-from-b781bfa.patch` (64 210 Б) — `git diff --binary` от `b781bfa`, `apply --check` PASS.
- `PATCHES/imp2-01a-commit.patch`, `PATCHES/terralab-convergence-impl-2-persistence.bundle` (16.5 МБ) —
  `git bundle verify` PASS, содержит `74515e3 refs/heads/terralab/convergence-impl-2-persistence`,
  complete history. `git clone` из bundle не проходит, потому что базовый mirror shallow (нет parents
  `0c4a83f4`) — это свойство базы, не bundle.
- Push не выполнялся (только финал 04). Секрет-скан diff чист.

## 7. Что НЕ сделано в этом окне

- **10M не запускался** (риск 4.6+ GiB диска и >6 мин; лимит окна 30 мин) — PARTIAL.
- R-05 async/батчевый I/O — окно 02 (не заявляется).
- R-06/R-08/R-09 wiring/transient cap/retryable — окно 02 (не заявляется).
- Windows backend: `#error` под `_WIN32` остаётся (не заявляется).
- Связка с `FWsEventLog`/WMS: `RebuildFromRecords` есть, production wiring отсутствует (не заявляется).
- UE/GPU/Chaos NOT_RUN; 198/19 — только UE_REPORTED. Push не выполнялся (только финал 04).
