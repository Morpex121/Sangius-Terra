# Отчёт end-to-end сценариев контекста

Команда: `python scenario_suite.py --db knowledge.sqlite --out scenarios.json`.
Каждый сценарий собирается отдельным процессом Python через `build_context.py` из полной
локальной базы (`877a84ad`), затем проверяется скриптом `scenario_suite.py`.

## Что проверяется для каждого из 15 сценариев

- размер каждой части (сумма распакованных байтов) ≤ бюджета профиля;
- `MANIFEST.json`, `LINKAGE.json`, `categories.json`: совпадение part/parts, наличие
  соседних частей, точные SHA256SUMS для всех файлов;
- уникальность ID записей по всем частям, равенство `included_record_ids` фактическим записям;
- точное совпадение байтов полных источников и склеенных `chunks/` (по offset) с payload БД,
  проверка полного sha256; отсутствие потерянных source payload;
- полнота обязательного набора: 17 `OWNER-*`, системы области, текущие контракты области,
  ведущая задача (если `--task`), замыкание зависимостей при `--include-dependencies`;
- `categories.json` содержит `relevant_sources` и `excluded` вида `{counts, items}`.

Все 15 сценариев прошли: `passed=15`, `mandatory_missing=0` во всех, `split_scenarios=4`
(S03, S10, S13, S14), максимальное время подготовки 0,916 с (свежий процесс),
максимальный распакованный объём 820 594 байта, максимальный ZIP 269 045 байт.
На переносимой БД тот же набор также прошёл 15/15: максимум подготовки 0,772 с,
распаковано 800 238 байт, ZIP 224 807 байт (без local-источников).

| Сценарий | Профиль | Частей | Обязат. ID | Записей | Источников | Chunked source | Распаковано, Б | ZIP, Б | Подготовка, с |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| S01-SPH-hydrodynamics | SMALL | 1 | 31 | 59 | 0 | 0 | 81 811 | 23 966 | 0,285 |
| S02-ARS-spatial-index | STANDARD | 1 | 22 | 54 | 14 | 0 | 347 296 | 84 297 | 0,270 |
| S03-WMS-world-persistence | STANDARD | 2 | 29 | 73 | 9 | 0 | 820 594 | 174 992 | 0,564 |
| S04-WGS-remote-simulation | SMALL | 1 | 26 | 34 | 0 | 0 | 46 643 | 13 869 | 0,267 |
| S05-thermal-phase | EXTENDED | 1 | 34 | 72 | 36 | 0 | 732 237 | 197 064 | 0,343 |
| S06-electricity-magnetism | STANDARD | 1 | 33 | 60 | 14 | 0 | 378 853 | 101 459 | 0,281 |
| S07-SMS-destruction | STANDARD | 1 | 27 | 72 | 21 | 0 | 347 788 | 96 610 | 0,296 |
| S08-adaptive-time | MICRO | 1 | 19 | 21 | 0 | 0 | 27 483 | 10 247 | 0,235 |
| S09-mass-forest-fire | STANDARD | 1 | 31 | 63 | 13 | 0 | 411 220 | 109 294 | 0,269 |
| S10-rune-interactions | MICRO | 7 | 108 | 130 | 0 | 0 | 166 370 | 60 297 | 0,433 |
| S11-physical-visualization | SMALL | 1 | 20 | 38 | 0 | 0 | 45 609 | 14 771 | 0,270 |
| S12-cross-system-transaction | STANDARD | 1 | 28 | 55 | 19 | 0 | 436 284 | 122 072 | 0,289 |
| S13-R3-activation | MICRO | 25 | 136 | 201 | 12 | 3 | 714 235 | 269 045 | 0,916 |
| S14-SMS-support-loss | CUSTOM (64 KiB) | 5 | 32 | 109 | 3 | 0 | 224 782 | 80 788 | 0,423 |
| S15-world-first | EXTENDED | 1 | 45 | 159 | 3 | 0 | 250 218 | 64 199 | 0,451 |

«Обязат. ID» — независимо вычисленное множество обязательных записей для области сценария
(владелец + контракты + системы + задача); «Записей» — все записи, попавшие в пакет вместе с
дополнительными тестами/research/forbidden/defects. В S13 три обязательных больших источника
упакованы чанками и успешно восстановлены побайтно; в S03/S10/S14 сработал linked split.

## Трёх- и пятиагентный процесс

- `python examples/three_agents.py <db>`: три независимых агента, параллельный возврат
  `return_delta.py`, последовательный импорт координатором → `agents=3, conflict_pairs=3,
  repeat_imports=3, source_unchanged=true`; исходная БД не изменена.
- `python examples/five_agents.py <db>`: `agents=5, claims=10, conflict_pairs=10,
  repeat_imports=5, source_unchanged=true`.
- `tests/test_knowledge.py::test_30_three_agents_parallel` дополнительно проверяет
  последовательный импорт трёх независимых пакетов и идемпотентность повторов.

## Границы

Проверена упаковка и полнота контекста на уровне данных/архивов, а не выполнение физики
Unreal Engine или GPU-расчётов. Время подготовки — единичные измерения на локальной
Windows-машине; песочница Haiku не замерялась. См. PERFORMANCE-REPORT.md.

<!-- KB2:BEGIN -->
<!-- KB2:BEGIN -->
## KB2 · сценарии IMP2 и повторная проверка KB1

`python scenario_suite.py --db knowledge.sqlite --out scenarios.json`: **19/19** (15 KB1 + 4 IMP2), mandatory_missing=0; split=6; max_prep=0.932 s; max_unpacked=826444 Б; max_zip=274945 Б.
Переносимая БД: **19/19**; split=5; max_prep=0.841 s; max_unpacked=818691 Б; max_zip=229894 Б.

| Сценарий | Профиль | Частей | Обязат. ID | Записей | Источников | Chunked | Распаковано | ZIP | Подготовка, с |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| S01-SPH-hydrodynamics | SMALL | 1 | 31 | 59 | 0 | 0 | 82471 | 24072 | 0.28 |
| S02-ARS-spatial-index | STANDARD | 1 | 22 | 61 | 14 | 0 | 354225 | 85605 | 0.264 |
| S03-WMS-world-persistence | STANDARD | 2 | 29 | 80 | 9 | 0 | 826444 | 175871 | 0.544 |
| S04-WGS-remote-simulation | SMALL | 1 | 26 | 37 | 0 | 0 | 50115 | 14482 | 0.242 |
| S05-thermal-phase | EXTENDED | 1 | 36 | 84 | 36 | 0 | 748860 | 201637 | 0.332 |
| S06-electricity-magnetism | STANDARD | 1 | 33 | 65 | 14 | 0 | 384788 | 102363 | 0.275 |
| S07-SMS-destruction | STANDARD | 1 | 27 | 78 | 21 | 0 | 353582 | 97800 | 0.304 |
| S08-adaptive-time | MICRO | 1 | 19 | 24 | 0 | 0 | 30417 | 11195 | 0.22 |
| S09-mass-forest-fire | STANDARD | 1 | 31 | 72 | 13 | 0 | 420141 | 110851 | 0.271 |
| S10-rune-interactions | MICRO | 7 | 108 | 130 | 0 | 0 | 166370 | 60313 | 0.415 |
| S11-physical-visualization | SMALL | 1 | 20 | 40 | 0 | 0 | 47597 | 15383 | 0.253 |
| S12-cross-system-transaction | STANDARD | 1 | 30 | 61 | 19 | 0 | 448471 | 125683 | 0.294 |
| S13-R3-activation | MICRO | 25 | 138 | 203 | 12 | 3 | 721361 | 274945 | 0.932 |
| S14-SMS-support-loss | CUSTOM | 5 | 32 | 110 | 3 | 0 | 225107 | 80292 | 0.416 |
| S15-world-first | EXTENDED | 1 | 45 | 160 | 3 | 0 | 251873 | 63966 | 0.455 |
| S16-IMP2-04A-persistence | SMALL | 1 | 32 | 84 | 5 | 0 | 129491 | 39514 | 0.316 |
| S17-IMP2-04B-physics | STANDARD | 1 | 120 | 167 | 5 | 0 | 221479 | 55200 | 0.459 |
| S18-IMP2-04C-runtime | MICRO | 6 | 34 | 55 | 5 | 0 | 147603 | 68585 | 0.351 |
| S19-IMP2-03A-review | SMALL | 2 | 32 | 84 | 5 | 0 | 152527 | 52169 | 0.345 |

Для IMP2-задач проверены linked split/chunks, наличие обязательных файлов REPORT/CONTRACTS/TESTS/LIMITATIONS/OWNER-SUMMARY, категории, provenance и отсутствие усечения обязательных записей. Трёх-/пятиагентные workflows выполнены на KB2 БД.
<!-- KB2:END -->
<!-- KB2:END -->

<!-- KB2-AUDIT:BEGIN -->
<!-- KB2-AUDIT:BEGIN -->
## KB2 · финальный аудит: сценарии и три агента

- 19/19 сценариев на полной БД (split 6, max_prep 0,944 с) и 19/19 на portable (split 5, max_prep 0,776 с); mandatory_missing=0.
- `examples/three_haiku_cycle.py` (симуляция, не реальные Haiku): 3 независимых контекста IMP2-04A/B/C, 3 пакета Knowledge-Delta v1, 24 item, 3 добавленных конфликта (намеренное расхождение), 3 duplicate при повторном импорте, source DB byte-identical, strict validate PASS на temp copy.
- `three_agents.py`: 3 агента/3 конфликта/3 duplicate; `five_agents.py`: 5/10/5 duplicate; source unchanged.
- Bootstrap offline: SHA256/integrity/FK/baseline/FTS5/smoke/context проверены на portable DB; 5 hits, SMALL контекст 115 362 Б, SHA256SUMS проверен.
<!-- KB2-AUDIT:END -->
<!-- KB2-AUDIT:END -->
