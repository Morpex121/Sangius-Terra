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

<!-- KB2-FINAL:BEGIN -->
# TERRALAB-KNOWLEDGE-BASE-2 — FINAL AUDIT AND PUBLICATION

- Ветка: `research/terralab-knowledge-base-2`. Коммит аудита/содержимого:
  `1896d899b5cf8b6837ad49a8de902b2ecd6a092d` (предыдущий KB2 content `2f604247…`;
  KB1/cloud-lab baseline до публикации `49f2cf217118db3808c2a4668f2cf3bf25ce6277`).
- Публикация подтверждена без force: ветка `research/terralab-knowledge-base-2` и
  fast-forward `cloud-lab` указывают на `1896d899b5cf8b6837ad49a8de902b2ecd6a092d`
  (проверено `git ls-remote`); `research/terralab-knowledge-base-1` осталась на
  `49f2cf217118db3808c2a4668f2cf3bf25ce6277`; master не менялся. Следующий
  metadata-коммит добавляет только этот корневой отчёт, PROGRESS/HANDOFF и
  манифесты/checksums; tools/KB внутри архива соответствуют `1896d899…`.
- Финальный архив: `C:\Users\Hasee\Desktop\projekt\TERRALAB-KNOWLEDGE-BASE-2-FINAL.zip`
  (вне Git), размер **17 954 897** байт, **93** члена (91 файл по MANIFEST + MANIFEST.json +
  SHA256SUMS), SHA256 **47e020e3f68114a96d509b4e915ad9e8dd17b179093a2ea7656e85d5cd1e4095**;
  sidecar `TERRALAB-KNOWLEDGE-BASE-2-FINAL.zip.sha256`. CRC проверен, member set и все
  SHA256SUMS сошлись; самоссылочного хеша архива внутри архива нет (SHA публикуется здесь
  и в sidecar). Полная БД 412 МБ в Git/архив не входит; внутри portable `knowledge.sqlite`
  45 088 768 Б (1167 mirror-источников, schema 2, FTS5, integrity/FK ok, conflicts=7, stale=0).
- Чистый клон опубликованного `cloud-lab` (`git clone --depth 1 --branch cloud-lab`,
  HEAD `1896d899…`): `verify_snapshot.py` — **PASS 6639 checksums, 6636 provenance rows,
  120 records, 23 task fixtures**; 46/46 unit-тестов OK; `build_index.py` — 6470 документов;
  `validate.py --strict` — schema 2, FTS5, stale=0, conflicts=7; `portable.py` — 1167
  источников; 19/19 E2E сценариев; `examples/three_haiku_cycle.py` — 3 агента/3 пакета/
  24 item/3 конфликта/3 duplicate/source unchanged/strict PASS; bootstrap archive mode
  (`--archive ... --sha256 ...`) — status OK, context SHA256SUMS проверен.
- Аудит импорта: 414 внешних членов, 14 вложенных ZIP (CRC 14/14), 63 групп дублей;
  12/12 канонических envelopes == STATE.tsv; outer folder vs zip payload 0 отличий;
  13/13 SOURCE-CHANGES == CHANGESET-MANIFEST; 3/3 cumulative patch `git apply --check` rc=0;
  3/3 bundle verify/fetch/ancestry/source blob PASS. UNVERIFIED `01A`/`02A` остаются
  QUARANTINED/UNKNOWN (01A — более ранний envelope `b781bfa`; 02A — только REPORT.md/
  SHA256SUMS delta, sources/logs идентичны). `03B LIMITATIONS.md` отсутствует в архиве.
- Знания: 180 структурированных фактов, 58 рёбер, 7 конфликтов (7 открыто, 0 разрешено;
  architectural=4, version-related=2, baseline-related=1; обе стороны сохранены).
  39 записей `OWNER-DECISIONS-RU.md` / `OWNER-DECISIONS.json` (31 OPEN, 2 OPEN_CONFIRMATION,
  4 BLOCKED, 1 FIXED_CANDIDATE_OWNER_CONFIRM, 1 POLICY_PROPOSED; ничего не применено).
  `RESEARCH-FRONTIER.json` v2 — 14 пунктов с evidence/prerequisites/acceptance/confidence/
  environment и картой 3 Linux-направлений (владелец назначает темы); `RESEARCH-COVERAGE.json`,
  `IMPLEMENTATION-CANDIDATES.json`, `CODEX-HANDOFF.md` обновлены: pinned `0c4a83f4…` vs
  production mirror `877a84ad…` (mirror commit `10a56e59…`), 13 изменённых source-файлов;
  A — 6 новых путей + WMS/Windows адаптации; B — MaterialProfile/Reactions без mirror-конфликта,
  но defaults/untagged/UE risk; C — `TerraWakeCascade.h` изменён 30+/4-, `SliceRouter.cpp`
  менялся → rebase/retry. `PORTABLE-COVERAGE.json`: portable содержит все 180 IMP2 facts,
  7 conflicts, SPF parity и mirror inventory; пробелы local-origin (8200) / mirror вне
  allowlist (5303) и способы их получения документированы.
- 1M worker: `N=1000000 queued=28161 refused=971839 durable=28161 batches=56 queue_max=8192
  cap=8192 rss_delta_kib=7260` — EXPECTED_BOUNDED_BACKPRESSURE, не дефект durability, но
  НЕ полный 1M durable; критерии будущего retry-loop эксперимента в
  `IMPLEMENTATION-CANDIDATES.json.one_million_worker_analysis`.
- Безопасность: 0 secret candidates; 3514 personal regex-совпадений проверены по фактическим
  значениям: 3112 historical Windows owner paths (existing baseline evidence; 0 новых),
  207 hex/SHA false positive, 188 decimal-fraction numeric false positive, 7 public
  open-source license/contact в existing baseline. В новых/изменённых 450 файлах — 107
  numeric/hex false positives, 0 новых Windows путей/email/секретов; `publishable_new_files_clean=true`.
  История не переписывалась; исторические локальные пути уже присутствовали в baseline
  history — владелец уведомлён; KB2 не расширяет публикацию приватных данных.
- Production/physics: `git diff --name-only 49f2cf21..HEAD` не содержит `project/Source/`
  (изменены только research/tools/knowledge/docs/manifests); патчи IMP2 к production не
  применялись. `git status` чистый после metadata-коммита.
- Проверки: 46/46 unit (32 KB1 + 7 IMP2 + 7 audit); 19/19 E2E на полной и portable;
  `three_agents.py` 3/3/3; `five_agents.py` 5/10/5; `three_haiku_cycle.py` — симуляция
  (real_haiku_runs=0, не реальные запуски Haiku); bootstrap offline DB/archive OK.
  Производительность: инкремент KB1→KB2 6,58 с (build 5,36 с), portable build 10,74 с /
  peak RSS 52 793 344 Б / 45 088 768 Б; полная БД 412 172 288 Б (локально, gitignored),
  clean incremental copy 411 435 008 Б; query/context — десятки МБ RSS (см.
  PERFORMANCE-REPORT.md). Цель <512 МиБ типовых операций по измерениям выполнена;
  реальная Linux-песочница Haiku (~1.81 GiB / 30 мин / 3 сессии) не запускалась.
- Артефакты (в архиве и `tools/TerraKnowledge/`): `OWNER-SUMMARY-RU.md`, `AUDIT-REPORT.md`,
  `INGESTION-REPORT.md`, `KNOWLEDGE-DELTA.json`, `SYSTEM-DEPENDENCIES.json`,
  `CONTRACT-DELTA.json`, `RESEARCH-COVERAGE.json`, `RESEARCH-FRONTIER.json`,
  `IMPLEMENTATION-CANDIDATES.json`, `CODEX-HANDOFF.md`, `KNOWLEDGE-CONFLICTS.md`,
  `MISSING-SOURCES.md`, `REJECTED-APPROACHES.md`, `LIMITATIONS.md`,
  `THREE-HAIKU-WORKFLOW.md`, `AGENT-QUICKSTART.md/.txt`, `TEST-REPORT.md`,
  `PERFORMANCE-REPORT.md`, `SCENARIO-REPORT.md`, `COVERAGE-REPORT.md`,
  `PUBLICATION-REPORT.md`, `OWNER-DECISIONS-RU.md/.json`, `PORTABLE-COVERAGE.json`,
  `RESEARCH-TASK.json`, `RESEARCH-RESULT.json`, `schemas/research-*.schema.json`,
  `SECURITY-AUDIT.json`, `AUDIT-BASELINE.json`, `BOOTSTRAP.md`, `bootstrap_kb2.py`,
  `research_io.py`, `examples/three_haiku_cycle.py`, `tests/test_kb2_audit.py`.
- Ограничения/NOT_RUN: UE/UHT/Win64, Chaos, GPU/D3D12/RTX3060, Windows NTFS/runtime,
  packaged/manual/soak, 10M, полный 1M durable, SPF current runtime bridge, реальные
  запуски Haiku; `03B LIMITATIONS.md` отсутствует; 39 owner decisions OPEN/BLOCKED.
<!-- KB2-FINAL:END -->
