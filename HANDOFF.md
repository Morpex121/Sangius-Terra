# HANDOFF — TERRALAB-KNOWLEDGE-BASE-2 (ФИНАЛЬНЫЙ АУДИТ И ПУБЛИКАЦИЯ)

Ветка: `research/terralab-knowledge-base-2`. Базовый published KB1/cloud-lab:
`49f2cf217118db3808c2a4668f2cf3bf25ce6277`. Коммит содержимого KB2:
`2f604247426c204f105f796bc37213e1e3916d25`; старт аудита: `a3bae933d9d54389fc24cb0dd5dd401a1e4362fe`.
Production-physics код не изменялся (`project/Source` diff = 0).

## Что проверено аудитом

- Оригинал `TERRALAB-CONVERGENCE-IMPLEMENTATION-2-FINAL.zip` не изменялся:
  SHA256 `f24420e0ca1cb3d1b27c4b34a6a93b760f5fa843bac589a49c9ad3f91f460397`, 52 926 288 Б,
  414 внешних членов, 14 вложенных ZIP (CRC 14/14), 63 группы дубликатов.
- 12/12 канонических envelopes совпадают с `STATE.tsv`, outer folder == payload zip (0 отличий);
  13/13 SOURCE-CHANGES совпадают с `CHANGESET-MANIFEST.csv`; 3/3 патча применимы (`git apply --check`
  rc=0 на `0c4a83f4`); 3/3 bundle verify/fetch/ancestry/source-blob PASS.
- UNVERIFIED `01A`/`02A` остаются в карантине/UNKNOWN: 01A — более ранний envelope
  (коммит `b781bfa`, старые REPORT/CHECKPOINT/patch, lock вместо bundle); 02A — отличаются
  только REPORT.md (одна строка метрик) и SHA256SUMS, источники/логи совпадают; внешний SHA
  не подтверждён, канон — exact-State envelopes. `03B LIMITATIONS.md` отсутствует.
- 180 структурированных фактов, 58 рёбер, 7 конфликтов; 7 открыто/0 разрешено автоматически;
  классификация: architectural (4), version-related (2), baseline-related (1). Обе стороны
  сохранены в БД и `KNOWLEDGE-CONFLICTS.md`.
- 39 решений владельца (`OWNER-DECISIONS.json` / `OWNER-DECISIONS-RU.md`): источники/строки/SHA,
  варианты, последствия, обратимость, отложенность, рекомендация; ничего не применено.
- Baseline: pinned `0c4a83f4…` vs production mirror `877a84ad…` (mirror commit `10a56e59…`):
  30 modified + 5 added; 13 source files изменены. A — 6 новых путей (WMS/FWsEventLog/Windows
  adaptations); B — MaterialProfile/Reactions идентичны pinned/current, contracts новые
  (defaults/untagged/UE risk); C — `TerraWakeCascade.h` изменён 30+/4-, `SliceRouter.cpp`
  менялся → rebase и retry обязательны. Подробно: `IMPLEMENTATION-CANDIDATES.json`,
  `CODEX-HANDOFF.md`.
- 1M worker (`IMP2-04A`): `N=1000000 queued=28161 refused=971839 durable=28161 batches=56
  queue_max=8192 cap=8192 rss_delta_kib=7260`. Это ожидаемое bounded backpressure (не дефект
  durability), но **не** полный 1M durable; критерии будущего retry-loop эксперимента —
  в `IMPLEMENTATION-CANDIDATES.json.one_million_worker_analysis`.
- Безопасность: 0 secret candidates; 3514 personal regex совпадений проверены по фактическим
  значениям: 3112 — исторические Windows owner paths в существующих evidence (KB2 новых не
  добавляет), 207 — hex/SHA false positives, 188 — дробные числовые false positives, 7 —
  публичные open-source license/contact адреса в existing baseline. Новые/изменённые файлы:
  только 103 numeric/hex false positive, 0 новых Windows путей/email/секретов. История не
  переписывалась; владелец уведомлён. Детали: `SECURITY-AUDIT.json`.
- Portable coverage: full 14 670 активных источников (8200 local + 6470 mirror) vs portable
  1167 mirror-источников; все 180 IMP2 фактов, 7 конфликтов, SPF parity и mirror inventory
  присутствуют в portable; пробелы local-origin/mirror вне allowlist и способы получения —
  в `PORTABLE-COVERAGE.json`.

## Инструменты и исследовательский цикл

- `tools/TerraKnowledge/bootstrap_kb2.py` + `BOOTSTRAP.md` — офлайн/опционально онлайн
  bootstrap с SHA256/integrity/FK/baseline/FTS5/smoke/context; протестирован на portable DB;
  архивный режим проверяется на финальном архиве.
- `tools/TerraKnowledge/research_io.py`, `RESEARCH-TASK.json`, `RESEARCH-RESULT.json`,
  `schemas/research-*.schema.json` — валидатор и конвертация результата в Knowledge-Delta v1.
- `examples/three_haiku_cycle.py` — симуляция трёх независимых Haiku-style workers на копии
  БД: 3 контекста, 3 пакета, 24 item, 3 конфликта, 3 duplicate при повторе, source DB
  unchanged, strict validate PASS. Это симуляция, не реальные запуски Haiku.
- `tests/test_kb2_audit.py` — 7 новых регрессий (итого 46/46).
- `AUDIT-REPORT.md`, `SECURITY-AUDIT.json`, `AUDIT-BASELINE.json` — детали аудита.

## Публикация и финальный архив

Статус публикации: **опубликовано без force**. Ветка `research/terralab-knowledge-base-2` и
`cloud-lab` указывают на `1896d899b5cf8b6837ad49a8de902b2ecd6a092d` (подтверждено
`git ls-remote`); KB1 осталась на `49f2cf217118db3808c2a4668f2cf3bf25ce6277`. Финальный архив:
`C:\Users\Hasee\Desktop\projekt\TERRALAB-KNOWLEDGE-BASE-2-FINAL.zip` (17 954 897 Б,
SHA256 `47e020e3f68114a96d509b4e915ad9e8dd17b179093a2ea7656e85d5cd1e4095`, 93 члена).
Чистый клон опубликованного cloud-lab: verify_snapshot PASS 6639 checksums/6636 provenance/
120 records/23 tasks; 46/46 tests; 19/19 scenarios; bootstrap archive mode OK. Следующий
metadata-коммит добавляет корневой PUBLICATION-REPORT/PROGRESS/HANDOFF и манифесты;
полная 412-МБ БД в Git не входит. Решения владельца остаются OPEN; новые исследования не запускались.
