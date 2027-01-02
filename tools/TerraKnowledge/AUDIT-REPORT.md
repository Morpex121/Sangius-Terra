# AUDIT-REPORT — TERRALAB-KNOWLEDGE-BASE-2

## 1. Независимая проверка импорта и карантина

- Оригинал архива не изменялся: SHA256 `f24420e0ca1cb3d1b27c4b34a6a93b760f5fa843bac589a49c9ad3f91f460397`, 52926288 Б; 414 внешних членов, 14 вложенных ZIP (14/14 CRC OK), 63 группы дубликатов.
- Канонические 12 envelopes: SHA256 каждого `EXPERIMENTS/IMP2-*/TL-IMP2-*.zip` == `STATE.tsv` artifact_sha256; содержимое outer folder == payload zip (0 отличий); `SOURCE-CHANGES` 13/13 совпадает с `CHANGESET-MANIFEST.csv`; 3/3 патча `git apply --check` rc=0 на base `0c4a83f4`; 3/3 bundle `git bundle verify` + fetch rc=0, base ancestor rc=0, blob hashes совпали; `03B LIMITATIONS.md` отсутствует в архиве.
- `UNVERIFIED` (карантин сохранён, статус UNKNOWN): `IMP2-01A-SHA-MISMATCH.zip` (`e0ea9ab9…`, 78 299 Б) — более ранний envelope: 15 members совпадают, 5 отличаются (BASELINE указывает `b781bfa` вместо `74515e3`, старые REPORT/CHECKPOINT/commit.patch/SHA256SUMS, lock вместо bundle+RECOVERED-NOTE); `IMP2-02A-SHA-MISMATCH.zip` (`391cc348…`, 16 612 195 Б) — 25 members совпадают, отличаются только REPORT.md (одна строка метрик) и SHA256SUMS, в каноне добавлен RECOVERED-NOTE. Внутренний CRC valid, но outer SHA не совпал; карантин не снят, канон = exact-State envelopes.
- Зеркало `research/terralab-convergence-implementation-2/`: 389 санитизированных файлов (387 архива + 2 SPF), 1 678 652 Б; 41 файл с заменой sandbox/Windows путей; исключения: CAMPAIGN/INPUT/PROGRESS/original manifests, 14 zip, 3 bundle, 2 UNVERIFIED — объяснены в `ARCHIVE-INVENTORY.json` и покрыты SHA256 исходников. Секретов/новых личных путей в зеркале нет.

## 2. Факты, конфликты и статусы

- `knowledge/imp2-import.json`: 180 фактов, 58 рёбер, 7 конфликтов; SQLite: 180 новых активных фактов импорта (плюс KB1), конфликтов 7, stale=0, schema 2, FTS5, integrity/FK OK. Старые знания KB1 сохранены.
- Конфликты: 7 открытых, 0 разрешено автоматически; классификация — architectural (4: conductivity, step-invariance, rewalk-vs-cursor, one-shot-vs-two-phase), version-related (2: unverified outer SHA, old C6 test), baseline-related (1: 0c4a83f4 vs 877a84ad). Обе стороны сохранены; см. `KNOWLEDGE-CONFLICTS.md`.
- Статусы: `ENGINE_INTEGRATED=0`, `UE_RUNTIME_VERIFIED=0`, `GPU_VERIFIED=0`; IMP2 01/02/04 = `STANDALONE_TESTED/PARTIAL`, 03 = `PARTIAL`, промежуточные SUPERSEDED, rejected 10, UNKNOWN/quarantine 2. SPF parity 23/23 — isolated corpus, не UE runtime.

## 3. Baseline и кандидаты

- Pinned `0c4a83f4f4d2c227c5c6eacb695287c810329f9a` vs production mirror `877a84ad77f8194a78be740f8e2af65b0dfa2d9d` (mirror commit `10a56e59…`): diff 30 modified + 5 added; source-level 13 изменённых файлов (SliceRouter.cpp, WaterSph*, SimLoadGovernor*, TerraSystemLinks, TerraVisualResidency, TerraWakeCascade.h и др.).
- A: 6 путей отсутствуют в pinned/current (новые файлы), риск интеграции в WMS/FWsEventLog и Windows backend; B: MaterialProfile/Reactions идентичны pinned/current, contracts новые — низкий текстовый конфликт, но высокий интеграционный/default/UE риск; C: `TerraWakeCascade.h` изменён 30+/4- между pinned и current, `SliceRouter.cpp` также менялся — высокий риск, требуется rebase. Подробно: `IMPLEMENTATION-CANDIDATES.json`, `CODEX-HANDOFF.md`.

## 4. 1M worker аудит

`RAW-LOGS/IMP2-04A/LOGS/test_02a_1m_on_04a.log` строки 33–38: `N=1000000 queued=28161 refused=971839 durable=28161 batches=56 queue_max=8192 cap=8192 rss_delta_kib=7260 enqueue_ms=563.65 drain_ms=314.74`. Драйвер (`test_imp2_02a.cpp:199-238`) делает tight-loop 1M попыток Enqueue с `MaxQueueRecords=8192` и не повторяет отказы. Вывод: **ожидаемое bounded backpressure**, не дефект durability; admitted=durable; **не полный 1M durable** и недостаточно для такого заявления. Критерии будущего эксперимента — в `IMPLEMENTATION-CANDIDATES.json.one_million_worker_analysis.future_experiment_criteria`.

## 5. Безопасность

- `scan_secrets.py` / `kb2_security_audit.py`: 0 secret candidates; 3514 personal regex-совпадений проверены по фактическим значениям: 3112 historical Windows owner paths (existing baseline evidence; 0 новых), 207 hex/SHA false positives, 188 decimal-fraction numeric false positives, 7 public open-source license/contact адресов в existing baseline. Реальных приватных телефонов/новых email/секретов не обнаружено; новые коммиты не расширяют приватные пути/секреты. Исторические локальные пути уже присутствуют в истории репозитория; переписывание истории не выполнялось, владелец уведомлён в отчёте. Полная классификация — в `SECURITY-AUDIT.json`.
- Проверка diff с baseline `49f2cf21`: изменены только `research/`, `tools/`, `knowledge/`, manifests/root reports; `project/Source/` — 0 изменений (production/physics не тронуты).

## 6. Проверки и ограничения

- 46/46 unit-тестов (32 KB1 + 7 IMP2 + 7 audit; см. TEST-REPORT.md), 19/19 E2E на полной и portable, three_agents/five_agents, verify_snapshot, strict validation — результаты в TEST-REPORT.md и финальном отчёте.
- NOT_RUN: UE/UHT/Win64, Chaos, GPU/D3D12/RTX3060, NTFS/runtime, packaged/manual/soak, 10M, полный 1M durable, SPF current runtime bridge. 03B LIMITATIONS.md отсутствует в источнике.
