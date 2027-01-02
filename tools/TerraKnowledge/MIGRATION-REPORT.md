# MIGRATION-REPORT KB2 → KB3

## Совместимость схемы и идентификаторов
- SQLite schema остаётся **v2**, FTS5 включён; `meta.baseline` остаётся `877a84ad77f8194a78be740f8e2af65b0dfa2d9d` (production mirror baseline KB2), добавлено `meta.kb_version=3`, `meta.ce1_source_commit=0a782ca4716f48515d4dc30dca5b12b5ae1c0a74`, `meta.ce1_mirror_commit=9f2ac7b475abfb52f2adc25c0fa8fc7a706ea1b7`, `meta.ce1_kb2_commit=a38a5179b2fc75226c0cd6144789e0c3948873dc`.
- Все идентификаторы KB2 сохранены: миграционная проверка подтвердила 0 потерянных fact id, 0 потерянных task id, 0 потерянных conflict id; 7 конфликтов KB2 + 3 новых CE1 = 10 open; stale=0; integrity_check=ok; FK=0.
- Старые IDs задач KB2 (`TASK-001`, `TASK-A..E`, `IMP2-01A..04C`, `TASK-*`) **не переименованы**. Новые задачи: `KB3-F01..F12` (frontier) и `KB3-L01..L08` (Linux sandbox).
- Старые Knowledge-Delta v1 архивы импортируются без изменений: CE1 delta v1 принят на копии KB3 DB (17 items, 0 conflicts), повторный импорт -> `duplicate=true`. `research_io.py` и `ingest_package.py` совместимы.
- `bootstrap_kb2.py` остаётся работоспособным для KB3 DB/архива (проверка baseline 877a, schema 2, FTS5); новый `bootstrap_kb3.py` — преемник с GitHub-режимом и KB3-проверками.

## Счётчики
- `active_sources`: KB2 `1167` → KB3 `1267` (Δ 100)
- `candidates`: KB2 `16` → KB3 `29` (Δ 13)
- `claims`: KB2 `14` → KB3 `27` (Δ 13)
- `conflicts`: KB2 `7` → KB3 `10` (Δ 3)
- `contracts`: KB2 `199` → KB3 `216` (Δ 17)
- `decisions`: KB2 `45` → KB3 `49` (Δ 4)
- `defects`: KB2 `68` → KB3 `78` (Δ 10)
- `documents`: KB2 `1167` → KB3 `1267` (Δ 100)
- `edges`: KB2 `57009` → KB3 `62628` (Δ 5619)
- `experiments`: KB2 `—` → KB3 `17` (Δ —)
- `frontier`: KB2 `14` → KB3 `55` (Δ 41)
- `measurements`: KB2 `32` → KB3 `32` (Δ 0)
- `performance`: KB2 `2` → KB3 `18` (Δ 16)
- `results`: KB2 `—` → KB3 `17` (Δ —)
- `symbols`: KB2 `14195` → KB3 `15339` (Δ 1144)
- `systems`: KB2 `62` → KB3 `79` (Δ 17)
- `tasks`: KB2 `21` → KB3 `42` (Δ 21)
- `tests`: KB2 `966` → KB3 `1251` (Δ 285)

## Что добавлено
- CE1 mirror: `research/terralab-convergence-engine-1/` (54 архивных файла без санитизации, `ARCHIVE-INVENTORY.json`, `AUDIT-CE1.json`, `SOURCE-INVENTORY.json`, 32 source snapshot файла, 11 tools/ce1).
- CE1 structured import: `knowledge/ce1-import.json` (426 facts: 17 results, 17 experiments, 17 systems, 17 contracts, 227 editor tests, 39 client scenarios, 16 performance, 9 defects, 13 candidate audits, 20 commits, 4 owner questions, audit claims, 3 conflicts).
- KB3 curation: `knowledge/kb3-curation.json` (26 frontier items: 14 KB2 updated by CE1 delta + 12 new CE1/KB3 frontier areas; 8 Linux-sandbox tasks; edges).
- Отчёты/реестры KB3 в корне архива; KB2 final reports сохранены в `history/kb2/`.

## Карта миграции ID
- `kb2:*` -> без изменений; новые `ce1-result:*`, `ce1-experiment:*`, `ce1-system:*`, `ce1-contract:*`, `ce1-defect:*`, `ce1-owner-question:*`, `ce1-candidate-audit:*`, `ce1-editor-test:*`, `ce1-client:*`, `ce1-perf:*`, `ce1-commit:*`, `ce1-conflict:*`; KB3 `kb3-frontier:*`, `KB3-F01..F12`, `KB3-L01..L08`.
- KB2 archive/branch `research/terralab-knowledge-base-2` и CE1 technical mirror `integration/terralab-convergence-engine-1@9f2ac7b4` сохраняются доступными; cloud-lab обновляется fast-forward без force.

## Риски миграции
- Старые контекст-пакеты KB2, ссылающиеся на KB2 DB, продолжают работать; для KB3 использовать новый исходный архив/ветку и профили MICRO/SMALL/STANDARD/EXTENDED/CUSTOM.
- Статусы CE1 не повышены: `reported_status` сохранён как reported, `audit_status` ограничен проверкой артефактов; независимый UE/Win64/GPU rerun — NOT_RUN.
