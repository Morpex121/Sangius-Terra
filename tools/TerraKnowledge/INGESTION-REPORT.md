# INGESTION-REPORT — KB2 → KB3 (CE1)

## Источник
- Архив: `TERRALAB-CE1-KNOWLEDGE-DELTA.zip` (560461 байт, SHA256 `211be9867cf75e98229bd7b48432c1c83980ad379fba8a7520cdbe5a3a810f01`, 54 члена, CRC OK).
- CE1 technical mirror `9f2ac7b475abfb52f2adc25c0fa8fc7a706ea1b7`, source `0a782ca4716f48515d4dc30dca5b12b5ae1c0a74`, package `d3365641f6367f422f3fec48f428a227b3bda5ed`, KB2 `a38a5179b2fc75226c0cd6144789e0c3948873dc`.
- Зеркало: `research/terralab-convergence-engine-1/` — 54 файла архива сохранены побайтно (sanitized=0), плюс `ARCHIVE-INVENTORY.json`, `AUDIT-CE1.json`, `SOURCE-INVENTORY.json`, 32 source snapshot файла (26 изменённых от 877a + 6 используемых неизменённых) и 11 `tools/ce1` файлов из mirror.
- Structured import: `knowledge/ce1-import.json` — 426 facts, 119 edges, 3 conflicts.
- KB3 curation: `knowledge/kb3-curation.json` — 46 facts, 41 edges (26 frontier items = 14 KB2 updated + 12 new; 8 Linux sandbox tasks).
- Итоговая portable DB: 54702080 байт, 1267 активных источников, 18700 facts, 62628 edges, 10 conflicts (7 KB2 + 3 CE1, все open), stale=0, integrity=ok, FK=0.

## Идемпотентность
- `ce1_import.py` формирует детерминированный JSON (сортированные ключи/структуры); повторный запуск даёт тот же SHA `knowledge/ce1-import.json`.
- `build_index.py` на копии portable DB со staged-деревом: 1267 источников unchanged, 0 added/removed/changed, число facts не изменилось (`KB3-CHECKS.json`).
- `ingest_package.py` старый CE1 Knowledge-Delta v1 на копии KB3 DB: первый импорт 17 items / 0 conflicts / stale=false; второй импорт `duplicate=true`.
- Три последовательных агентских пакета (синтетическая проверка совместимости): 3 пакета, 3 конфликта на общий id с разными данными, повтор первого пакета `duplicate=true`.

## Статусы и ограничения
- CE1 reported statuses сохранены как `reported_status` (trust=reported); никакой CE1 fact не повышен до verified/approved.
- 17/17 результатов импортированы; 17 экспериментов, 17 систем, 17 контрактов, 227 editor tests, 39 client scenarios, 15 профилей, 9 ограничений-дефектов, 13 candidate audits, 20 commits, 4 owner questions.
- 3 новых conflict-scope записи фиксируют расхождения формулировок (editor vs client pass scope; save latency scope; WMS 1M scope), не скрывая их.
- Полный локальный 412-МБ DB/сырые логи/приватные сохранения не входят в portable; KB2 history сохранён в `history/kb2/` и в БД.
