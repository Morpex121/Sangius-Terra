# Knowledge Base 1 · итоговая публикация

- Baseline: `877a84ad77f8194a78be740f8e2af65b0dfa2d9d`.
- Ветка: `research/terralab-knowledge-base-1`, ответвлена от `cloud-lab`
  `0c4a83f4f4d2c227c5c6eacb695287c810329f9a`; предыдущая вершина ветки
  `10a56e59b20289b600895a5f52b068c5c80cd3c8`. Исходная история `cloud-lab` сохранена.
- Коммит содержимого KB 1: `9c652f5c6323e00ef66dd1c9b4d9863826eeb3a9` (инструменты,
  входы, 32 теста, отчёты, сценарии, дайджест Codex-брифов, манифесты и SHA256SUMS).
- Финальный архив: `TERRALAB-KNOWLEDGE-BASE-1-FINAL.zip`, 15 180 820 байт, 60 членов
  (58 файлов по внутреннему MANIFEST + MANIFEST.json + SHA256SUMS), CRC проверен,
  SHA256 `53bf00290c70b73bbe8743e3149904c511fb8c49aeb2c6c58ad07c71b550845a`.
  Распакованный каталог: `TERRALAB-KNOWLEDGE-BASE-1-FINAL/`.
- Содержимое архива: переносимая БД `knowledge.sqlite` (775 активных mirror-источников,
  38 395 904 байта, schema 2, FTS5, `integrity_check=ok`, внешние ключи без нарушений),
  `exports/`, `packages/A..E.zip`, инструменты, тесты, схемы, примеры, README/quickstart,
  `OWNER-SUMMARY-RU.md`, `COVERAGE-REPORT.md`, `PERFORMANCE-REPORT.md`,
  `SCENARIO-REPORT.md`, `KNOWLEDGE-CONFLICTS.md`, `MISSING-SOURCES.md`,
  `THREE-HAIKU-WORKFLOW.md`, `PUBLICATION-REPORT.md`.
- Чистый клон коммита `9c652f5c...` проверен: `verify_snapshot.py` — PASS (6213
  checksum, 6210 provenance rows, 120 records, 23 task fixtures); `build_index.py` —
  6077 файлов за 10,987 с; `validate.py --strict` — schema 2, FTS5, stale=0, conflicts=0;
  `unittest` — 32/32 OK; `portable.py` — 775 источников; `scenario_suite.py` — 15/15,
  mandatory_missing=0; `examples/three_agents.py` — 3 агента, 3 пары конфликтов,
  повторный импорт duplicate, исходная БД не изменена.
- Секреты/персональные данные: `scan_secrets.py` — 0 secret candidates; 3479
  personal-data candidates — ожидаемые WIN_USER_PATH/PHONE_RU/EMAIL-совпадения в
  исторических evidence (masked output, требуют ручного просмотра владельцем).
  Сырые логи, промпты Codex и приватные каталоги в поставку не входят.
- Ограничения: песочница Haiku (Linux, ~1.81 GiB RAM, 30 мин, 3 сессии), UE и GPU в этой
  сессии не запускались; их PASS не заявляется. Замеры KB — единичные на локальной
  Windows-машине, см. PERFORMANCE-REPORT.md. Пробелы источников — MISSING-SOURCES.md
  (20 пунктов), смысловые противоречия — KNOWLEDGE-CONFLICTS.md (19 строк).
- Публикация подтверждена: `git push` ветки `research/terralab-knowledge-base-1`
  и fast-forward `cloud-lab` выполнен без force и без изменения production/physics
  кода. `git ls-remote origin` подтвердил обе удалённые ссылки на коммите
  `4100b6f6ab933dd1b495a5d2ce0aa990b48fa711` (содержимое KB 1 — `9c652f5c...`).
  Следующий metadata-коммит добавляет только этот отчёт, обновлённые манифесты,
  provenance, SHA256SUMS и secret-scan; его SHA фиксируется в `git ls-remote` и в
  подтверждении сессии. master не менялся.

## Интеграция в cloud-lab

KB 1 добавляется в `cloud-lab` fast-forward-обновлением на вершину ветки
`research/terralab-knowledge-base-1`: сохраняются все прежние коммиты и файлы cloud-lab,
новые инструменты и данные лежат в `tools/TerraKnowledge/`, `knowledge/` и отчётных
файлах; master не меняется. Проверка состава cloud-lab после push — `git ls-remote`
и чистый клон с `tools/validation/verify_snapshot.py`.

# TerraLab · 877a84ad

Технический срез 877a84ad77f8194a78be740f8e2af65b0dfa2d9d. GameEditor 79/79 выбранных проверок. Два запуска L_TerraLab с рендером D3D12 по 720 кадров. В варианте B включён экспериментальный TerraDebtBudget. Сводка и отпечатки исходных журналов в manifests/CONTROL.json, замеры в evidence/877a84ad. Свежая упаковка и длительный прогон не проводились. Сборка affc69d9 и результат 198/198 относятся к предыдущей версии.

## Историческая справка · affc69d9

# Техническое зеркало Alpha05

Ветка cloud-lab. Предыдущий коммит зеркала 5eee6cd6170f382361dca848bdd4eba876964a51. Источник affc69d9109ec48e981a814aef873252a2013695. Обновление сохраняет историю. Сопоставление исходников выполняется по Git blob, список 22 изменившихся файлов приведён в evidence/alpha05/changes.csv. Файлы уровня project/Source исключают исполняемые артефакты и резервную копию. Сохранены предыдущие пакеты исследований и очередь. Оригинальные журналы, персональные настройки, плагины, сохранения и сборки в обновление не входят.

Целостность чистого клона проверяется tools/validation/verify_snapshot.py. Для объёма и SHA256 см. MANIFEST.json и SHA256SUMS. Состояние исполнения в STATUS.md.
