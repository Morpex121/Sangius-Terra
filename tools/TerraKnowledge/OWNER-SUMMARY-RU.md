# TERRALAB-KNOWLEDGE-BASE-3 — сводка владельцу (RU)

## Что сделано
- KB3 создана на базе KB2 (`a38a5179b2fc75226c0cd6144789e0c3948873dc`) и фактических результатов CE1 (`0a782ca4716f48515d4dc30dca5b12b5ae1c0a74` / mirror `9f2ac7b475abfb52f2adc25c0fa8fc7a706ea1b7`); архив CE1 проверен по SHA256/CRC/manifest/суммам.
- Производственный код не изменялся; `master` не изменялся; CE1 mirror и KB2 остаются доступными.
- В KB3: portable SQLite (`52.17 МиБ`, schema v2/FTS5, integrity ok, FK 0, stale 0), 17 CE1 результатов, 17 экспериментов/систем/контрактов, 227 editor tests, 39 client scenarios, 15 performance profiles, 10 конфликтов (7 KB2 + 3 CE1), 26 frontier-пунктов, 8 Linux-sandbox задач для Haiku, карта вычислительных ограничений и cross-domain research map.

## Что подтверждено фактически (аудит KB3)
- CE1 архив/хеши/CSV пересчёт/DriveCompare: PASS. 17/17 source hashes совпали с commit `0a782ca4716f48515d4dc30dca5b12b5ae1c0a74` и mirror `9f2ac7b475abfb52f2adc25c0fa8fc7a706ea1b7`.
- Editor 227/227 (отчёт CE1 проверен), baseline 79/79 — подмножество.
- **Важно**: 39 runtime-попыток client.json = 37 PASS + 2 исходных FAIL (`Full-Win60`, `Full-WinSupport`), затем исправленные fixture/повторы; не скрывать.
- **Сохранение**: 82.572 → 15.0243 мс — это только async capture на игровом потоке (Full-WholeWorld); окно max 35.357 мс, фон worker/serialize/poll 49–206 мс. Полная стоимость сохранения не равна 15 мс.
- **WMS 1M**: 1,000,000 записей — standalone индекс производных квитанций (publish 20.238 с, reopen 2.376 с, readback PASS, peak WS 18.08 МиБ); не 1M полных сохранений и не журнал физических воздействий (10M/random/power-loss NOT_RUN).
- **Паровой привод**: Pair30/60 совпал 0.0 Дж на 720 aligned samples; Fixed30/60 delta 29.007132 Дж; применимо только к фиксированным 30/60 этого профиля.
- **Разрез**: масса 2275.62252 кг, остаток ±2.27e-13 кг; энергия 7.8092→8.8092 Дж при budget 1 Дж; CE1_SUPPORT targets=0 (доставка конкретному соседу не доказана).
- **Независимый UE/Win64/GPU rerun, VRAM, 30-мин soak, 1M C++ rerun — NOT_RUN** в этой сессии; статусы CE1 не повышены.

## Открытые вопросы владельцу (не решены KB3)
1. **OD-CE1-01**: журнал индивидуальных физических воздействий B→A — operation IDs, политика насыщения, сверка журнала с эффектом (связан с new-01/RV-02).
2. **OD-CE1-02**: универсальная палитра материалов — охват, источник истины, интеграция библиотеки материалов (D-2).
3. **OD-CE1-03**: протокол и пороги 30-минутного soak (владелец проводит сам).
4. **OD-CE1-04**: допустимые формулировки заявлений о сохранении (capture vs full) и WMS 1M (index vs game saves).
Плюс 39 решений KB2 сохранены без изменений (D-2, D-6, R-07, R-09, new-01..04, RV-*, REQ-*, F*, 02A#*, 02C#*, и др.); ничего не применено автоматически.

## Что дальше (приоритеты)
- P0: локализовать пик после разреза (87.43 мс на scenario3 frame33) и снизить полное окно сохранения/сериализацию; ввести CPU/RAM/GPU/VRAM телеметрию на целевом ноутбуке.
- P1: durable journal (owner-gated), асинхронная инкрементальная персистентность, каскадная потеря опор, адаптивное время, масштабирование N объектов, 30-мин soak.
- P2: универсальная палитра/интеграция библиотеки материалов.
- Haiku Linux sandbox: `KB3-L01..L08` (см. `RESEARCH-FRONTIER.json` и `AGENT-QUICKSTART.txt`), без заявлений UE/GPU.
- `TERRALAB-GRAND-RESEARCH-2` ещё выполняется; его результаты не подтверждены и не импортированы. KB3 готов к последовательному импорту RESEARCH-RESULT/Knowledge-Delta v1.

## Где смотреть
`AUDIT-REPORT.md`, `INGESTION-REPORT.md`, `LIMITATIONS.md`, `KNOWLEDGE-CONFLICTS.md`, `OWNER-DECISIONS-RU.md/.json`, `RESEARCH-FRONTIER.json`, `COMPUTATIONAL-BOTTLENECKS.json`, `CROSS-DOMAIN-RESEARCH-MAP.json`, `IMPLEMENTATION-CANDIDATES.json`, `MIGRATION-REPORT.md`, `TEST-REPORT.md`, `PERFORMANCE-REPORT.md`, `PUBLICATION-REPORT.md`.
