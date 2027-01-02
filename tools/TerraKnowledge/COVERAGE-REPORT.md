# Охват базы знаний (baseline 877a84ad…)

Данные получены из `validate.py --strict` на полной локальной БД и переносимой БД,
собранной `portable.py` из allowlist чистого зеркала (без local/raw/private). Все числа —
измеренные факты индекса; наличие файла в индексе не означает доказанность каждого вывода.

## Полная локальная БД vs переносимый срез

| Показатель | Полная локальная БД | Переносимый срез |
|---|---:|---:|
| Активных источников (путей) | 14 277 (6 077 mirror + 8 200 local) | 775 (только mirror) |
| Уникальных blob по SHA256 | 7 017 | 775 |
| Записей `facts` (включая исторические) | 34 744 | 15 912 |
| Уникальных Git-коммитов (карточки) | 1 761 | 4 |
| Системы реестра + отдельный срез K5 | 62 | 62 |
| Рун / подтверждённых статических dispatch | 44 / 44 | 44 / 44 |
| Лексических записей C++ (symbols) | 13 725 | 13 725 |
| Связей (dependencies) | 56 934 | 56 114 |
| Карточек контрактов | 1 457 | 183 |
| Дефектов/пробелов разных ревизий | 110 | 32 |
| Решений (decisions) | 1 511 | 20 |
| Задач (tasks) | 32 | 9 |
| Performance / measurements | 2 / 1 | 2 / 1 |
| Builds | 1 | 1 |
| Branches | 176 | 112 |
| Тестовых карточек (все виды доказательств) | 1 546 | 942 |
| Подтверждённых OWNER-* (approved) | 17 | 17 |
| Конфликтов в `conflicts` / stale | 0 / 0 | 0 / 0 |

Размер файлов: полная БД 405 741 568 байт; переносимая 38 395 904 байт. В переносимой
версии нет локальных исследовательских архивов, сырых логов и приватных путей.

## Что проиндексировано и как разделены измерения

- Код UE (`project/Source/Game`, 6 077 mirror-путей в полной БД), канон (`GAME-DESIGN-CANON`),
  реестр систем/контрактов (`manifests/INTEGRATION-STATUS.json`, `SYSTEMS.json`, `CONTROL.json`),
  реестр рун и `RuneEffects.cpp`, документы SAR/SPF, исследовательские пакеты и архивы
  Qwen/Haiku/DeepSeek/Opus/Codex (в доступной форме), RD2/RD3, журналы и CSV.
- Санитизированный дайджест пяти Codex-брифов `knowledge/CODEX-BRIEFS-2026-12-DIGEST.md`
  входит в allowlist portable.py; сырые промпты/сессии не публикуются.
- 60 курируемых записей и 17 связей (`knowledge/curated.json`): 19 decisions (включая
  `OWNER-11..17`), 19 contracts, 12 defects, 9 tasks, 1 system; плюс история `history.jsonl`.
- Каждая запись хранит `path`, `rev`, `section`/строки, `proof`, `trust` и вычисляемую
  `validity`; автоматические конфликты (`conflicts`) — 0, отсутствующих ссылок в
  `references_used` — 0. Смысловые противоречия и границы доказательств — 19 строк в
  KNOWLEDGE-CONFLICTS.md; незакрытые пробелы — 20 пунктов в MISSING-SOURCES.md.

Измерения не смешиваются: наличие кода (реализация), подключение (интеграция), тип
доказательства, результат проверки, свежесть и состояние активации — отдельные поля/статусы.
Research-модель ≠ production; Portable C++ PASS ≠ UE PASS; UE Automation PASS ≠ ручная
приёмка; CPU PASS ≠ GPU PASS; source-only PASS ≠ runtime PASS; исторические ревизии не
повышают статус текущей без нового доказательства.

## Проверки и воспроизведение

- `python validate.py --strict` — schema 2, FTS5, 17 owner, 79 выбранных automation,
  2 D3D12-профиля, 44 руны, 62 системы; stale=0, conflicts=0.
- `python -m unittest discover -s tests -v` — 32 теста (fresh/repeat/incremental, remove/
  rename/stale/recovery, changed, idempotent, conflict, wrong revision, baseline change,
  archive defenses, provenance, 5 agents, snapshot, interrupted update, RSS/latency,
  reproducibility, real return, migration, failed update, missing ref, UTF-16, profiles,
  linked split, chunk reassembly, sensitive rejection, 3-agent parallel).
- `python scenario_suite.py --db knowledge.sqlite --out scenarios.json` — 15/15 сценариев,
  mandatory_missing=0, 4 split-сценария, 3 chunked-источника в S13.
- `python examples/three_agents.py <db>` и `examples/five_agents.py <db>` — независимые
  возвраты и последовательный импорт (3/5 агентов, конфликты 3/10, повторы duplicate).
- `python benchmark.py ...` и `python portable.py ...` — см. PERFORMANCE-REPORT.md;
  `python tools/validation/verify_snapshot.py` — контроль целостности снимка.
- `python audit_baseline.py --repo <путь-к-Game-репозиторию>` — сверка исходников с
  baseline `877a84ad`: совпали 793 файла Game/Source, остальные 8 объектов — 7 exe и
  резервная копия (не исходники).

## Незакрытые пробелы

Честный список — в MISSING-SOURCES.md: RD4, CONVERGENCE-IMPLEMENTATION-1/2, сырые
Codex-сессии, точная привязка packaged exe R2/R3 к SHA, полный запуск packaged/R3/UE/GPU,
SMS RD1–RD3 review, общий WMS lifecycle (кроме scoped TT5 Copper), SPH runtime stepping
OFF, runes packaged runtime и др. Эти пробелы не заполняются предположениями и остаются
`NOT_RUN`/`UNKNOWN`/`BLOCKED` до появления доказательств.

<!-- KB2:BEGIN -->
<!-- KB2:BEGIN -->
## KB2 · IMP2: охват нового архива

- Проверено 414 внешних членов, 14 вложенных ZIP (CRC 14/14), 63 группы дубликатов, 2 UNVERIFIED quarantine.
- Зеркало: 387 файлов архива + 2 SPF-проекции = 389 файлов (1678652 Б); исключено 27 (приватные prompt/координатор, дубли ZIP/bundle, UNVERIFIED).
- Структурированные факты: 180; по типам: branches=3, candidates=16, claims=14, contracts=16, decisions=25, defects=36, frontier=14, measurements=31, tasks=12, tests=13.
- Итоговая БД: active_sources=14670, documents=14670, symbols=14195, tasks=44, contracts=1473, defects=146, measurements=32, edges=57829, conflicts=7, stale=0.
- SPF выбранная пара: thermal_enthalpy + thermal_bridge, evidence SPF-THERMAL-BRIDGE-PARITY, gate SPF-THERMAL-BRIDGE-1 23/23 PASS (isolated corpus, не UE runtime).
- Статусы и ограничения: см. INGESTION-REPORT.md, LIMITATIONS.md, KNOWLEDGE-CONFLICTS.md; ни один кандидат не помечен ENGINE_INTEGRATED/UE_RUNTIME_VERIFIED/GPU_VERIFIED.
<!-- KB2:END -->
<!-- KB2:END -->

<!-- KB2-AUDIT:BEGIN -->
<!-- KB2-AUDIT:BEGIN -->
## KB2 · охват после финального аудита

- Канонические пакеты: 12/12 exact STATE SHA; 13/13 source changes; 3/3 patch apply check; 3/3 bundle/source blobs. Quarantine сохранён для 2 UNVERIFIED zip; 03B LIMITATIONS отсутствует.
- Полная БД: 14 670 active sources (8200 local + 6470 mirror), 14 670 documents, 14 195 symbols, 44 tasks, 1 473 contracts, 146 defects, 32 measurements, 57 829 edges, 7 conflicts, stale 0. Portable: 1167 mirror sources, 1 167 documents, 14 195 symbols, 21 tasks, 199 contracts, 68 defects, 32 measurements, 57 009 edges, 7 conflicts; IMP2/SPF parity 180 facts/7 conflicts/SPF gate.
- 39 owner decisions (источники/SHA/варианты/последствия) и 14 frontier items с evidence/prerequisites/acceptance/confidence/environment обновлены; rejected=10 сохранены; ограничения и NOT_RUN не скрыты. Детали пробелов portable — `PORTABLE-COVERAGE.json`.
<!-- KB2-AUDIT:END -->
<!-- KB2-AUDIT:END -->
