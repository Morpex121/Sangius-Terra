# Sangius Terra — Cloud Lab (инженерное зеркало)

Лёгкое самодостаточное зеркало проекта Sangius Terra / Adaptive Matter для
распределённой разработки ИИ-агентами **без Unreal Engine**. Историческая ветка
`master` публичного репозитория (снимок 17.11.2026, ~9.7 ГБ) не тронута; это
независимая компактная ветка `cloud-lab`.

## Клонирование (облачный агент)

```bash
git clone --depth 1 --single-branch --branch cloud-lab https://github.com/Morpex121/Sangius-Terra.git
cd Sangius-Terra
```

Только эта ветка, только её компактная история (~88 МБ рабочее дерево,
.git ~16 МБ).
UE не требуется: исходники, контракты, документация, исследования и CPU-тесты
самодостаточны. Debian/Python 3.13+/GCC или clang достаточно.

## Что внутри

| Путь | Содержимое |
|---|---|
| `CANON.md` | игровой канон (копия из проекта, авторитет по дизайну) |
| `SYSTEM-MAP.md` | карта систем A–O: состояние, исходники, контракты, тесты, ограничения |
| `STATUS.md` / `NEXT.md` | текущее состояние и приоритеты (на 29.12.2026) |
| `AGENTS.md` | правила работы агентов в этом зеркале |
| `project/Source/` | C++ модуль игры (767 файлов, коммит 075d1957) |
| `project/Config/` | ini-конфиги + Game.uproject |
| `project/Contracts/` | specs (49) + R3Contracts (заголовки межсистемных контрактов) |
| `project/Documentation/` | канон, отчёты интеграции, атлас физики, данные каталога (materials.csv 5286 ID) |
| `project/External/SPF` | Sangius Physics Framework (master f57118ec) |
| `project/External/SAR` | Sangius Adaptive Runtime (main 20b3162) |
| `research/` | 53 исследовательских пакета по категориям + `_source/` (C++-дельты research-веток) |
| `tests/standalone/` | CPU-тесты: python-раннер + C++-харнесы (CMake) |
| `tasks/` | протокол задач, шаблон, backlog (pending/active/review/completed) |
| `tools/` | packaging (сборка/синхронизация зеркала), validation (проверки), workspace |
| `manifests/` | SOURCE-BASELINE.json, SYSTEMS.json, RESEARCH.json, TESTS.json, INTEGRATION-STATUS.json, PROVENANCE.csv, SHA256SUMS |
| `tools/ue-reference/` | UE-скрипты сборки/тестов (справочно, UE_REQUIRED, в облаке не запускать) |

## Быстрый старт

1. Прочитай `AGENTS.md`, `NEXT.md`, `SYSTEM-MAP.md`.
2. Выбери задачу в `tasks/pending/` (или получи TASK-ID от оркестратора).
3. Запусти CPU-тесты: `python tests/standalone/run_standalone.py` (или точечно).
4. Работай только в разрешённых путях задачи. Результат: патч + тесты +
   REPORT.md / LIMITATIONS.md / HANDOFF.md / MANIFEST.json / SHA256SUMS.
5. Передай результат локальному интегратору (Codex) через ветку/патч/архив.

## Происхождение и актуальность

- Базовый коммит: `075d1957` (`codex/r3-alpha1-integration`, 27.12.2026 23:51 +0500),
  потомок `master edf378e7`. Полные SHA и состояние рабочих деревьев —
  `manifests/SOURCE-BASELINE.json`.
- Каждый файл зеркала сопоставлен с исходным путём и коммитом:
  `manifests/PROVENANCE.csv` (repo, ref, path, sha256).
- Документы с пометкой `WORKING_TREE_UNCOMMITTED@2026-12-29` взяты из рабочего
  дерева интеграции (правки DeepSeek ещё не закоммичены): реестр пакетов,
  очередь интеграции, атлас физики, DefaultGame.ini.
- Незакоммиченные изменения исходников R3A (~100 файлов) в зеркало НЕ включены;
  их список зафиксирован в SOURCE-BASELINE.json. Синхронизация после коммита —
  `tools/packaging/sync_mirror.py` (dry-run по умолчанию).

## Бюджет

Основной инженерный snapshot (`project/` без External): ~20.1 МБ.
SPF+SAR: ~40.5 МБ. Research: ~23.5 МБ. Всего: ~88 МБ (цель ≤100 МБ).
Каждый research-пакет ≤20 МБ. Бинарные ассеты, Content, логи, скриншоты,
трейсы и секреты исключены; перечень исключений — в PUBLICATION-REVIEW.md
пакета CLOUD-LAB-SYNC-1 (локально у владельца).

## Статус публикации

Опубликовано 29.12.2026 с явного подтверждения владельца: ветка `cloud-lab`
в https://github.com/Morpex121/Sangius-Terra.git (коммит 6fec040).
Проверено: `git clone --depth 1 --single-branch --branch cloud-lab` даёт
5450 файлов / ~84 МБ, один коммит. Мастер-ветка (`aaddc11e`, исторический
снимок 17.11.2026) не изменена; force-push не использовался.
