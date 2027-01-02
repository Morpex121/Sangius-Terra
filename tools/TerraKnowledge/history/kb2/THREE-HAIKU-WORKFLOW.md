# Три Haiku-агента · рабочий процесс

Цель: три независимых агента (например Haiku 5.5 в Linux-песочнице) изучают разные
пакеты одной базы знаний и возвращают совместимые дельта-пакеты. Координатор — единственный
писатель SQLite. Агенты никогда не открывают SQLite на запись и не импортируют чужие пакеты.

## Ограничения цели

- Python 3 + стандартный sqlite3; без UE, Windows, GPU, платных API, эмбеддингов и сервера.
- Ориентиры памяти: ~1.81 GiB RAM на песочницу; типовые операции KB измерены ниже 80 MiB
  (см. PERFORMANCE-REPORT.md). Сессия ~30 минут; три сессии работают параллельно.
- Каждый агент получает минимальный контекст: MICRO 32 KiB, SMALL 128 KiB, STANDARD 512 KiB,
  EXTENDED 1 MiB или CUSTOM `--budget-kib`. Большие профили выбираются только при необходимости.
- Лимиты профиля режут дополнительные тесты/research/forbidden/sources, но НЕ обязательные
  записи, контракты, владельческие решения, критерии, required-источники и полный criteria.json.

## Роли

| Роль | Что делает | Что не делает |
|---|---|---|
| Координатор Dot | validate, сборка контекстов, выдача трёх папок, последовательный ingest, разбор conflicts | не правит физику и не смешивает ответы вручную |
| Worker A/B/C | читает свой пакет, проверяет критерии, пишет notes.md/items.json/tests/results, возвращает knowledge-delta.zip | не пишет в SQLite, не исполняет чужой код, не перезаписывает ID других |
| Владелец | принимает решения по контрактам/физике и приёмку | не считается автоматическим PASS агента |

## Шаги координатора

1. `python validate.py --strict` — убедиться в целостности и baseline.
2. Собрать три пакета (пример):
   - `python build_context.py --task TASK-A --target SMALL --out work/A.zip`
   - `python build_context.py --task TASK-B --target STANDARD --out work/B.zip`
   - `python build_context.py --task TASK-C --target MICRO --out work/C.zip`
   Если пакет разбит на linked-части, передать ВСЕ части и предупредить: полный
   `criteria.json` в части 1; `chunks/` склеивать по `offset` из `MANIFEST.json` и сверять sha256.
3. Раздать три отдельные папки; у каждой свой worker-ID (`worker-A`, `worker-B`, `worker-C`).
   Не давать агентам общий SQLite и общие results-каталоги.
4. Собрать одноразовую копию БД для приёма: `python export.py --snapshot --out coordinator`.
5. Импортировать возвраты строго по одному:
   `python ingest_package.py work/A/knowledge-delta.zip --db coordinator/snapshot.sqlite`
   затем B, затем C. Повторный импорт того же архива идемпотентен (duplicate).
6. Проверить `python query.py --db coordinator/snapshot.sqlite --conflicts --json`,
   `query.py ... --include-stale ...`, `validate.py --db ...`. Пары conflicts и resolve-задачи
   сохраняются с provenance; автоматические конфликты не перезаписываются.
7. Сверить, что ответы не повышают статус без доказательств: агентские данные остаются
   `unverified`; PASS модели/CPU не равен UE/GPU/runtime PASS; исторические числа не
   переносятся на текущую ревизию.

## Шаги worker (Haiku)

1. Распаковать свой пакет (все linked-части в одну папку), сверить `SHA256SUMS`/`MANIFEST.json`,
   прочитать `START.txt`, `categories.json`, OWNER-* и контракты.
2. Проверить критерии задачи; отметить, что именно проверено, чем (команда/файл/строка),
   и что осталось NOT_RUN/UNKNOWN. Отрицательный контроль обязателен там, где он есть в критериях.
3. Заполнить `notes.md`, заменить пример в `items.json` (стабильный ID на предмет спора,
   разные ID для разных результатов, provenance с относительным путём и sha256).
4. Приложить при необходимости `tests/`, `results/`, `metrics.csv`, `changes.patch`.
5. Запустить `python return_delta.py worker-A` и вернуть только `knowledge-delta.zip`.

## Демонстрация и воспроизводимость

- `python examples/three_agents.py <db>` — три независимых параллельных возврата,
  последовательный импорт, 3 пары конфликтов, повторный импорт = duplicate, исходная БД не изменена.
- `python examples/five_agents.py <db>` — расширенный вариант на пять агентов.
- `python scenario_suite.py --db <db> --out scenarios.json` — 15 end-to-end сценариев
  (SPH, ARS, WMS, WGS, тепло/фазы, EM, SMS, адаптивное время, лесной пожар, руны, визуализация,
  кросс-системная транзакция и три задачи R3/WorldFirst).
- `python benchmark.py --db <db> --out metrics.json` — время и пиковая память свежих процессов.

<!-- KB2:BEGIN -->
<!-- KB2:BEGIN -->
## KB2 · IMP2: три независимых Haiku-агента

- Профили без изменений: MICRO 32 КиБ, SMALL 128 КиБ, STANDARD 512 КиБ, EXTENDED 1 МиБ, CUSTOM `--budget-kib`. Обязательные файлы IMP2-задач (REPORT/CONTRACTS/TESTS/LIMITATIONS/OWNER-SUMMARY) не усекаются; при нехватке бюджета пакет делится на linked-части, большие источники — на chunks.
- Готовые задачи: `--task IMP2-04A` (persistence), `--task IMP2-04B` (physics), `--task IMP2-04C` (runtime), а также 03A/03B/03C (reviews) и 01/02 задачи. Три агента могут получить три разные задачи/папки; координатор — единственный писатель SQLite.
- В контекстном пакете: `knowledge.jsonl` — обязательные записи/задача/контракты KB1; `research.jsonl` — IMP2/SPF candidates, frontier, defects, decisions, tests, contracts, measurements (в пределах профиля); `forbidden.jsonl` — rejected подходы; `criteria.json` — критерии задачи; исходные файлы задачи лежат в корне/`research/...` пакета по MANIFEST.
- Статусы разделены: `status` (DESIGN_ONLY/RESEARCH_PROTOTYPE/STANDALONE_TESTED/PARTIAL/BLOCKED/SUPERSEDED/REJECTED/UNKNOWN), `implementation_present`, `integration_present`, `evidence_type`, `check_result`, `freshness`, `activation_state`, `source_baseline`/`current_kb_baseline`. Автономный PASS не повышает до ENGINE_INTEGRATED/UE_RUNTIME_VERIFIED/GPU_VERIFIED; pinned 0c4a83f4 не равно 877a84ad.
- Что уже реализовано/проверено/открыто: `OWNER-SUMMARY-RU.md`, `RESEARCH-FRONTIER.json`, `SYSTEM-DEPENDENCIES.json`, `IMPLEMENTATION-CANDIDATES.json`, `CONTRACT-DELTA.json`, `RESEARCH-COVERAGE.json`, `REJECTED-APPROACHES.md`, `LIMITATIONS.md`. Для запросов: `python query.py --task IMP2-04A`/`--kind candidates`/`--kind frontier`/`--conflicts --json`.
- Возврат результата: как раньше — `notes.md`, `items.json` (стабильный ID, provenance с путём и SHA256, статус честный), `tests/`, `results/`, `changes.patch` только как данные; `python return_delta.py worker-X`; координатор импортирует `knowledge-delta.zip` последовательно. Конфликты сохраняются парами и задачами resolve.
- Демонстрация: `python examples/three_agents.py <db>` и `five_agents.py <db>` — независимые возвраты и последовательный импорт; `python scenario_suite.py --db <db>` — 19 сценариев, включая IMP2-04A/B/C и 03A.
<!-- KB2:END -->
<!-- KB2:END -->
<!-- KB2:END -->

<!-- KB2-AUDIT:BEGIN -->
<!-- KB2-AUDIT:BEGIN -->
## KB2 · финальный цикл исследований трёх Haiku (без назначения тем)

- Bootstrap: `python3 bootstrap_kb2.py --db knowledge.sqlite --task IMP2-04A --profile SMALL --out-context A.zip` (офлайн) или `--archive TERRALAB-KNOWLEDGE-BASE-2-FINAL.zip --sha256 <hex> ...`; проверяет SHA256/CRC/пути, integrity/FK/baseline/FTS5, smoke-поиск и SHA256SUMS контекста. См. `BOOTSTRAP.md`.
- Формат задачи/результата: `RESEARCH-TASK.json`, `RESEARCH-RESULT.json`, JSON Schema в `schemas/research-*.schema.json`, валидатор/упаковщик `research_io.py` (`validate-task`, `validate-result`, `package` → `knowledge-delta.zip` v1 для `ingest_package.py`). Поля: task_id, agent_id, baseline, scope, prerequisites, evidence, contracts, hypotheses, acceptance_criteria, results, reproduce_commands, measurements, limitations, negative_results, conflicts, implementation_candidates, hashes, status.
- Три независимых агента: каждый получает свой task/context отдельно, не пишет в SQLite и не импортирует чужие пакеты; координатор импортирует `knowledge-delta.zip` последовательно. Симуляция проверена `examples/three_haiku_cycle.py` (3 контекста/3 пакета/24 item/3 конфликта/duplicate повтор/исходная БД неизменна; real_haiku_runs=0).
- Открытые решения владельца: `OWNER-DECISIONS-RU.md/.json` (39 записей, статусы OPEN/BLOCKED и др.) — агент не принимает их сам. Параллельная карта Linux-only vs Windows/UE/GPU — в `RESEARCH-FRONTIER.json.parallel_map_for_three_haiku`; владелец выбирает темы; новые масштабные исследования не запускались.
- Статусы не повышаются без evidence: standalone PASS ≠ UE/GPU/runtime; SPF parity 23/23 — isolated corpus; pinned 0c4a83f4 ≠ current 877a84ad.
<!-- KB2-AUDIT:END -->
<!-- KB2-AUDIT:END -->
