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
