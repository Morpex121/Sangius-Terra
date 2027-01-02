# BOOTSTRAP — TERRALAB-KNOWLEDGE-BASE-2 (Linux sandbox / офлайн)

Минимальный bootstrap проверяет переносимую БД/архив, делает read-only smoke-поиск и
собирает компактный контекстный пакет. Нужны только Python 3 (stdlib) и SQLite; FTS5
используется при наличии (без него query/build_context работают в LIKE-режиме). Сеть,
UE, Windows, GPU, платные API, embeddings и сервер не требуются.

## 1. Ожидаемые артефакты и целостность

- Опубликованный pinned baseline: ветка `cloud-lab` / тег коммита в
  `PUBLICATION-REPORT.md`; production mirror baseline `877a84ad77f8194a78be740f8e2af65b0dfa2d9d`.
- Финальный архив: `TERRALAB-KNOWLEDGE-BASE-2-FINAL.zip` + `.sha256`.
  SHA256 архива публикуется вне архива (в корневом `PUBLICATION-REPORT.md` и sidecar);
  внутри архива нет самоссылочного хеша.
- Внутри архива: `knowledge.sqlite` (portable, ~45 МБ, 1167 mirror-источников,
  schema 2, FTS5, integrity/FK OK), инструменты (`bootstrap_kb2.py`, `query.py`,
  `build_context.py`, `validate.py`, `research_io.py`), `RESEARCH-TASK.json`,
  `RESEARCH-RESULT.json`, `schemas/`, `examples/`, отчёты и машиночитаемые карты.
- Полная 412-МБ БД в Git/архив не входит; portable покрывает все IMP2/SPF факты и
  курируемые KB1 знания. Пробелы — `PORTABLE-COVERAGE.json`.

## 2. Офлайн-режим (рекомендуется для песочницы Haiku)

Передайте в песочницу архив и sidecar `.sha256` (или сам `knowledge.sqlite`):

```sh
# вариант A: из архива, с проверкой SHA256 (sidecar или --sha256)
python3 bootstrap_kb2.py --archive TERRALAB-KNOWLEDGE-BASE-2-FINAL.zip \
  --sha256 <EXPECTED_SHA256> --task IMP2-04A --profile SMALL --out-context A.zip

# вариант B: уже распакованная portable DB, без сети
python3 bootstrap_kb2.py --db knowledge.sqlite \
  --task IMP2-04B --profile STANDARD --out-context B.zip

# профили: MICRO 32 КиБ, SMALL 128 КиБ, STANDARD 512 КиБ, EXTENDED 1 МиБ,
# CUSTOM требует --budget-kib N. Обязательные файлы не усекаются: при нехватке
# бюджета создаются linked-части (`*.part2.zip`, ...), большие источники — chunks.
```

`bootstrap_kb2.py` проверяет:
- размер/CRC/безопасные пути архива и SHA256 (несоответствие → ERROR, exit 1);
- `PRAGMA integrity_check=ok`, `PRAGMA foreign_key_check` пуст, schema=2,
  baseline=`877a84ad…`, FTS5/like, counts, stale=0, conflicts=7;
- read-only поиск (`query.py --json`, по умолчанию `bounded frontier`);
- сборку контекста (`build_context.py --task ... --target ...`), CRC/SHA256SUMS пакета.
Исходная БД не изменяется; при отсутствии сети используется только локальный путь.

## 3. Онлайн-режим (не обязателен)

```sh
python3 bootstrap_kb2.py --url https://<trusted-host>/TERRALAB-KNOWLEDGE-BASE-2-FINAL.zip \
  --sha256 <EXPECTED_SHA256> --task IMP2-04C --profile MICRO --out-context C.zip
```

Требуется явный `--sha256`, проверяются размер/CRC/пути. При отсутствии сети/доверия
используйте офлайн-режим; bootstrap не полагается на доступность GitHub или иных API.

## 4. Три независимые сессии Haiku

- Каждая сессия — отдельная папка/процесс; общий portable DB открывается только на
  чтение (`--db`/распакованный архив). Каждый агент получает свой `--task` и свой
  `--out-context`; не пишет в SQLite и не импортирует чужие пакеты.
- Ориентиры: RAM ~1.81 GiB на песочницу; portable DB 45 МБ, query/context RSS
  измерены на уровне десятков МБ (см. PERFORMANCE-REPORT.md); одновременная работа трёх
  read-only сессий не требует общей записи. Сборка контекста на 19 сценариях — <1 с.
- Рабочий цикл: `RESEARCH-TASK.json` → контекст → исследование → `RESEARCH-RESULT.json`
  → `python research_io.py package result.json --task task.json --out knowledge-delta.zip`
  → координатор импортирует `knowledge-delta.zip` последовательно (`ingest_package.py`).
- Валидация: `python research_io.py validate-task ...`, `validate-result ...`.
  Успешный standalone/CPU тест не является UE/GPU/runtime PASS.

## 5. Smoke-проверка вручную

```sh
python3 validate.py --db knowledge.sqlite --strict
python3 query.py --db knowledge.sqlite --json "bounded frontier"
python3 query.py --db knowledge.sqlite --task IMP2-04A --json
python3 query.py --db knowledge.sqlite --conflicts --json
python3 build_context.py --db knowledge.sqlite --task IMP2-04A --target SMALL --out A.zip
python3 -m unittest discover -s tests -v
```

Ограничения: Linux sandbox не запускался как реальная Haiku-сессия в этой работе;
workflow трёх агентов проверен симуляцией на тестовой БД без загрязнения канона
(`examples/three_haiku_cycle.py`), а не реальными платными запусками Haiku.
