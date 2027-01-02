# TerraKnowledge 1 · Sangius Terra / Adaptive Matter

Независимый индекс для Python 3.10+ и SQLite с JSON1. Проверен на Python 3.14.7 и SQLite 3.50.4 с FTS5. Нет загрузки зависимостей, расширений SQLite или вызовов моделей. Запускайте команды здесь. В переносимой поставке база уже собрана. В ветке Git есть инструменты, входы и краткий JSONL-индекс.

## Быстрый старт

```sh
python validate.py --strict
python query.py "thermal conductivity"
python query.py --symbol ApplyFieldDelta --json
python query.py --system ARS --defects
python query.py --system WMS --contracts
python query.py --system K5 --evidence ue-automation
python query.py --system K5 --evidence ue-runtime
python query.py --system SPH --dependencies --json
python query.py --commit 877a84ad --limit 3
python query.py --kind runes --limit 44 --json
python build_context.py --system SPH --task TASK-001 --target SMALL --out water.zip
python build_context.py --defect DEF-R2-WMS-COPPER-OFF --include-dependencies --target STANDARD --out latency.zip
python build_context.py --system WMS --target EXTENDED --out persistence.zip
python build_context.py --task TASK-C --target MICRO --out C.zip
```

Профили: MICRO 32 КиБ, SMALL 128 КиБ, STANDARD 512 КиБ, EXTENDED 1024 КиБ, CUSTOM с обязательным `--budget-kib`. Псевдонимы: haiku/haiku-standard → STANDARD, haiku-micro → MICRO, haiku-small → SMALL, deepseek-integration/codex-native/opus-audit → EXTENDED. Неизвестный профиль отклоняется. Если обязательные записи, обязательные источники и полный criteria.json не помещаются в бюджет, пакет автоматически делится на связанные части `<out>.zip`, `<stem>.part2.zip`, …; каждая часть ≤ бюджета. Полный `criteria.json` находится в части 1, остальные части содержат только указатель на него. Большие обязательные источники режутся на `chunks/...` с offset/length/sha256 в `MANIFEST.json` (`chunked_sources`); сборка — сортировка по offset, конкатенация, проверка sha256. Обязательные элементы никогда не усекаются. `LINKAGE.json` и `MANIFEST.json` содержат part/parts/linked_parts; `categories.json` содержит локальные ID части, `global_category_counts` и компактный `excluded` вида `{counts, items}`. Секретные/персональные шаблоны отклоняются до создания любого ZIP.

Запрос ue-runtime для K5 намеренно пуст. Нагрузочный тест K5 относится к UE Automation. Трассы D3D12 показывают работу систем мира, без доказательства доставки событий каждому физическому адресату при разрушении.

## Обновление у координатора

```sh
python build_index.py --root ../.. --db coordinator.sqlite
python update_index.py --root ../.. --db coordinator.sqlite
python query.py --db coordinator.sqlite --include-stale --kind contracts --json
python ingest_package.py knowledge-delta.zip --db coordinator.sqlite
python query.py --db coordinator.sqlite --conflicts --json
python export.py --db coordinator.sqlite --out snapshot-01 --snapshot
python validate.py --db coordinator.sqlite --files ../..
python -m unittest discover -s tests -v
python examples/three_agents.py knowledge.sqlite
python examples/five_agents.py knowledge.sqlite
python scenario_suite.py --db knowledge.sqlite --out scenarios.json
python benchmark.py --db knowledge.sqlite --out metrics.json
```

В чистом Git-клоне для базы по умолчанию выполните `python build_index.py` без --db. Для локального расширения передайте --extra с подготовленным каталогом текстовых материалов при каждой индексации. Папка не должна находиться внутри --root. В рабочем каталоге владельца тот же путь к материалам можно передавать через локальный сценарий запуска. Не запускайте индексатор на домашнем каталоге. При пропаже всего --extra обновление отменяется. Пустой каталог означает удаление всех прежних документов этого источника.

`portable.py --db new.sqlite` создаёт компактную базу из разрешённого списка чистого зеркала. Для офлайн-пересборки из полученного компактного снимка используйте новую папку и новую базу.

```sh
python portable.py --db knowledge.sqlite --restore corpus
python build_index.py --root corpus --db rebuilt.sqlite
python validate.py --db rebuilt.sqlite --strict --files corpus
```

При смене версии подготовьте согласованные SOURCE-BASELINE и CONTROL. Отчёт тестов с иным SHA блокирует обновление. У старых источников остаются версии и история в changes. При повторном запуске читаются байты, сравниваются SHA256 и ревизия. Повторный разбор пропускается при совпадении. Смена всего baseline создаёт новую версию с повторной проверкой. Одинаковые тела хранятся в blobs один раз, пути и свидетельства остаются отдельными. Изменения проходят через BEGIN IMMEDIATE. PRAGMA user_version=2. При открытии v1 на запись добавляются scope, новые таблицы и представления. Версии старше 2 отклоняются. Не прерывайте копирование файла вручную, используйте export.py --snapshot в новый каталог.

## Карта данных и доверия

- SCHEMA.sql описывает sources → blobs, facts → tags, references_used, edges, packages, conflicts, changes. Представление evidence возвращает путь, SHA256, ревизию индекса, время наблюдения UTC, раздел или строки и вычисленную актуальность. Словарь полей в schemas/fields.json. Неизвестные данные пусты или отсутствуют.
- Поле rev фиксирует baseline индекса. Даты и оригинальные SHA прошлых исследований ищите в data, источнике и реестре research. seen относится к импорту. scope historical сохраняет исторические материалы. Их результаты не доказывают работу нового кода.
- Для привязанных ссылок изменение SHA или удаление файла делает утверждение stale-source. Старый baseline ответа даёт stale-revision. Заменённый документ получает superseded. По умолчанию эти записи скрыты. Текстовый поиск показывает и архивные материалы для исследования. Фильтруйте структурированные доказательства по proof и validity. Транзитивные последствия изменения физической модели требуют ручной проверки.
- C++ разбирается лексически, без компилятора. Сигнатура может быть неполной, строки обозначают найденное объявление, одноимённые вызовы и выборка related_tests по тегу могут быть ложными. Маркеры confirmed указывают прямую точку в тексте. declared означает запись реестра, inferred означает предположение. historical не используется для замыкания текущих зависимостей.
- Профили в profiles.json задают бюджет распакованных байтов, лимиты дополнительных файлов, тестов и глубину. Обязательные записи (владелец, контракты области, система, задача/дефект, критерии), полный criteria.json и перечисленные required-источники всегда входят в linked-пакет; лимиты профиля ограничивают только дополнительные тесты, research, forbidden и источники. При нехватке места пакет делится на linked-части; обязательный контракт не сокращается. Уменьшите задачу, например TASK-001 вместо TASK-C, или выберите больший профиль/--budget-kib. В manifest и categories.json записаны причины исключения и счётчики. Для повторяемости сравнивайте одну версию данных, Python и zlib.
- 32 приёмочных теста покрывают профили, linked split, chunk-сборку, отказ на секретах, трёх- и пятиагентные сценарии, переименование/устаревание/восстановление и смену baseline. Санитизированный дайджест пяти Codex-брифов — `knowledge/CODEX-BRIEFS-2026-12-DIGEST.md` — входит в переносимый allowlist portable.py; сырые промпты и сессии не публикуются. Пробелы: MISSING-SOURCES.md; противоречия: KNOWLEDGE-CONFLICTS.md; замеры и сценарии: PERFORMANCE-REPORT.md, SCENARIO-REPORT.md.
- Полнотекстовый индекс FTS5 создаётся при наличии модуля, иначе создаётся таблица с поиском LIKE. Для смены движка поиска пересоберите из источников. В готовом снимке FTS5 нужен одноимённый модуль SQLite.

## Обмен

Координатор раздаёт копии снимка или контексты A–E. Агент получает отдельную папку, меняет items.json и notes.md, при необходимости добавляет changes.patch, metrics.csv, tests/ и results/. Затем выполняет `python return_delta.py worker-C`. Полученный knowledge-delta.zip координатор импортирует последовательно. Рабочее дерево исходников автоматически не изменяется.

Схема delta v1 находится в schemas/knowledge-delta.schema.json. Один стабильный ID на предмет спора. Хеш относится к приложенному источнику. Базовая версия — 40 строчных шестнадцатеричных символов. В каждом item задайте data, systems, kind и provenance. Агентские данные имеют статус unverified даже при собственном PASS. Различия одинакового ID образуют пары conflicts и задачи resolve. Для просмотра обеих записей используйте fid из conflicts в представлении evidence. Решения по физике и геймплею принимаются владельцем через проверенный источник и новую ревизию. Присланные данные не становятся автоматически обязательными для следующего пакета.

Принимаются ZIP и отдельные документы, результаты, CSV, JSON, Markdown, патчи. Для типизированного импорта нужен delta.json. Неописанные вложения доступны как артефакты и через текстовый поиск. ZIP проверяется в памяти без распаковки на диск, 512 элементов, 8 МиБ на запись, 32 МиБ на архив и сумму данных, ограничение коэффициента сжатия. Вложенные архивы не исполняются и не раскрываются. SHA256 подтверждает целостность, не личность отправителя. Не выполняйте чужие скрипты или патчи автоматически. Полный экспорт координатора содержит локальные материалы. Публичный снимок создавайте отдельно с ручным аудитом.

<!-- KB2:BEGIN -->
<!-- KB2:BEGIN -->
## KB2 (IMP2 ingestion)

Дополнительно к KB1:

```sh
python imp2_import.py --archive TERRALAB-CONVERGENCE-IMPLEMENTATION-2-FINAL.zip
python imp2_report.py
python build_context.py --task IMP2-04A --target SMALL --out A.zip
python scenario_suite.py --db knowledge.sqlite --out scenarios.json
python -m unittest discover -s tests -v
```

IMP2: 12 задач/ревью (01–04 A/B/C), 389 файлов санитизированного зеркала, 180 структурированных фактов (tasks/tests/contracts/defects/decisions/candidates/frontier/claims/measurements), 7 сохранённых конфликтов; 39 unit-тестов и 19 E2E сценариев. Статусы: RESEARCH_PROTOTYPE/STANDALONE_TESTED/PARTIAL/SUPERSEDED/REJECTED/UNKNOWN; 0 ENGINE_INTEGRATED/UE_RUNTIME_VERIFIED/GPU_VERIFIED. См. `INGESTION-REPORT.md`, `OWNER-SUMMARY-RU.md`, `CODEX-HANDOFF.md`, `RESEARCH-FRONTIER.json`, `IMPLEMENTATION-CANDIDATES.json`, `LIMITATIONS.md`.
<!-- KB2:END -->
<!-- KB2:END -->

<!-- KB2-AUDIT:BEGIN -->
<!-- KB2-AUDIT:BEGIN -->
## KB2 final audit and research bootstrap

```sh
python kb2_audit.py --full-db knowledge.sqlite --portable-db <portable.sqlite>
python kb2_security_audit.py
python bootstrap_kb2.py --db <portable.sqlite> --task IMP2-04A --profile SMALL --out-context A.zip
python research_io.py validate-result RESEARCH-RESULT.json
python research_io.py package result.json --task task.json --out knowledge-delta.zip
python examples/three_haiku_cycle.py <portable.sqlite>
python -m unittest discover -s tests -v
python release_kb2.py --db <fresh-portable.sqlite> --out ../TERRALAB-KNOWLEDGE-BASE-2-FINAL
```

Итоги аудита: 12 canonical packages verified; 2 UNVERIFIED quarantine; 180 facts/58 edges/7 open conflicts; 39 owner decisions (`OWNER-DECISIONS-RU.md/.json`); 46 unit-тестов; 19 E2E; bootstrap/форматы RESEARCH-TASK/RESULT; 1M analysis — expected backpressure, не полный 1M durable. См. `AUDIT-REPORT.md`, `OWNER-DECISIONS-RU.md`, `PORTABLE-COVERAGE.json`, `SECURITY-AUDIT.json`, `BOOTSTRAP.md`.
<!-- KB2-AUDIT:END -->
<!-- KB2-AUDIT:END -->
