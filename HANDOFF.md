# HANDOFF — TERRALAB-KNOWLEDGE-BASE-2 (CONVERGENCE INGESTION)

Локальная рабочая ветка: `research/terralab-knowledge-base-2` от
`49f2cf217118db3808c2a4668f2cf3bf25ce6277` (KB1/cloud-lab). **Публикации в remote/cloud-lab
не было** — только локальный коммит; production/physics не изменялись.

## Коммит
Локальный коммит содержимого: `2f604247426c204f105f796bc37213e1e3916d25`
(ветка `research/terralab-knowledge-base-2`); remote/cloud-lab не обновлялись.

## Исходник и зеркало
- Архив: `TERRALAB-CONVERGENCE-IMPLEMENTATION-2-FINAL.zip` (не изменялся), SHA256
  `f24420e0ca1cb3d1b27c4b34a6a93b760f5fa843bac589a49c9ad3f91f460397`, 52 926 288 байт,
  414 внешних членов, 14 вложенных ZIP, 63 группы дублей, 2 UNVERIFIED-quarantine.
- Санитизированное техническое зеркало: `research/terralab-convergence-implementation-2/`
  (389 файлов, 1 678 652 Б), инвентарь с исходными SHA256 и исключениями —
  `ARCHIVE-INVENTORY.json`. Приватные INPUT/CAMPAIGN/PROGRESS и дубли ZIP/bundle
  не копировались.

## Знание и инструменты
- `knowledge/imp2-import.json` — 180 структурированных фактов, 58 рёбер, 7 конфликтов.
- `tools/TerraKnowledge/imp2_import.py` — обратимая проверка/инвентарь/генерация импорта.
- `extract.py`/`register.py` — FTS5 + структурированные IMP2/SPF факты и конфликты.
- `build_context.py` — IMP2-задачи, обязательные файлы, optional research, статусы.
- `tests/test_imp2.py` — 7 новых тестов (итого 39/39).
- `scenario_suite.py` — 19 сценариев (15 KB1 + 4 IMP2), linked split/chunks.

## Артефакты
`tools/TerraKnowledge/`: `OWNER-SUMMARY-RU.md`, `INGESTION-REPORT.md`,
`KNOWLEDGE-DELTA.json`, `SYSTEM-DEPENDENCIES.json`, `CONTRACT-DELTA.json`,
`RESEARCH-COVERAGE.json`, `RESEARCH-FRONTIER.json`, `IMPLEMENTATION-CANDIDATES.json`,
`CODEX-HANDOFF.md`, `KNOWLEDGE-CONFLICTS.md`, `MISSING-SOURCES.md`,
`REJECTED-APPROACHES.md`, `LIMITATIONS.md`, `THREE-HAIKU-WORKFLOW.md`,
`AGENT-QUICKSTART.md`, `AGENT-QUICKSTART.txt`, `TEST-REPORT.md`,
`PERFORMANCE-REPORT.md`, `SCENARIO-REPORT.md`, plus root `MANIFEST.json`/`SHA256SUMS`.
Ограничения: UE/GPU/Windows runtime/Chaos/soak/10M не проверялись; IMP2 привязан к
pinned `0c4a83f4…`, текущее зеркало — `877a84ad…`; решения владельца остаются OPEN.
