# TEST-REPORT — KB2 (IMP2 ingestion + final audit)

Дата/ветка: локальная `research/terralab-knowledge-base-2`; production baseline `877a84ad…`; IMP2 pinned `0c4a83f4…`. Все команды запускались локально; exit codes и результаты ниже являются фактическими. Независимые реальные запуски Haiku/UE/GPU/Windows не выполнялись.

## 1. Unit-тесты

- `python -m unittest discover -s tests -v`: **46/46 OK** (rc=0). Это 32 теста KB1 + 7 IMP2 + 7 новых audit-регрессий (`tests/test_kb2_audit.py`).
- `ACCEPTANCE.txt` обновлён полным выводом финального запуска.

| Тест | Что проверяет | Результат |
|---|---|---|
| test_01_schemas_and_templates | RESEARCH-TASK/RESULT schemas, шаблоны, отказ missing field и ложного UE promotion | PASS |
| test_02_research_package_ingest_overlap_conflict_idempotent | package→SHA256SUMS→ingest, same-payload overlap, intentional conflict, duplicate re-import | PASS |
| test_03_bootstrap_offline_db | офлайн bootstrap: integrity/FK/baseline/FTS/smoke/context | PASS |
| test_04_bootstrap_rejects_bad_sha_and_unsafe_zip | SHA mismatch и path traversal отклоняются | PASS |
| test_05_study_cycle_new_baseline_temp_only | baseline→research→package→import→audit→publication copy→new baseline только на temp БД; canonical copy byte-identical | PASS |
| test_06_audit_artifacts_and_owner_decisions | 39 OWNER-DECISIONS, источники/SHA, frontier enrichment, candidates/1M, portable parity, security audit | PASS |
| test_07_no_production_physics_diff | git diff `49f2cf21..HEAD` не содержит `project/Source/`; audit/bootstrap артефакты существуют | PASS |

## 2. E2E сценарии и агентные workflow

- `python scenario_suite.py --db knowledge.sqlite --out scenarios.json`: **19/19 PASS**, mandatory_missing=0, split_scenarios=6, max_prep=0,944 с, max_unpacked=826 444 Б, max_zip=274 946 Б.
- `python scenario_suite.py --db <portable-final.sqlite>`: **19/19 PASS**, split_scenarios=5, max_prep=0,776 с, max_unpacked=818 691 Б, max_zip=229 892 Б.
- `python examples/three_agents.py <portable>`: 3 агента, 3 пары конфликтов, repeat_imports=3 duplicate, source_unchanged=true (rc=0).
- `python examples/five_agents.py <portable>`: 5 агентов, claims=10, conflict_pairs=10, repeat_imports=5 duplicate, source_unchanged=true (rc=0).
- `python examples/three_haiku_cycle.py <portable>`: **симуляция** (real_haiku_runs=0, не реальные платные/модельные запуски): 3 независимых контекста (115 362 / 183 627 / 99 049 Б; 1/2/1 linked-частей), 3 пакета, 24 ingested item, 3 добавленных конфликта (намеренное расхождение + overlap без конфликта), 3 duplicate при повторном импорте, source DB unchanged, strict validate PASS (conflicts=10 в temp copy).
- Полный цикл baseline → research → package → import → audit → publication snapshot → new baseline проверен на temp БД в `test_05`; каноническая/исходная копия не изменялась.

## 3. Валидация БД и snapshot

- `python validate.py --db knowledge.sqlite --strict`: schema 2, FTS5, stale=0, conflicts=7, counts: documents=14670, symbols=14195, tasks=44, contracts=1473, defects=146, measurements=32, edges=57829, systems=62, owner=17, runes=44; integrity_check=ok, foreign_key_check пуст.
- `python validate.py --db <portable-final.sqlite> --strict`: schema 2, FTS5, stale=0, conflicts=7, documents=1167, symbols=14195, tasks=21, contracts=199, defects=68, measurements=32, edges=57009; integrity/FK ok.
- `python tools/validation/verify_snapshot.py`: после финальной генерации manifests — ожидается/подтверждается `PASS 6621 checksums, 6618 provenance rows, 120 records, 23 task fixtures` (финальный прогон — см. PUBLICATION-REPORT.md/коммит).
- Чистый клон опубликованной ветки/cloud-lab: verify_snapshot, strict validation, bootstrap smoke и основные сценарии поиска выполняются после публикации; результаты — в корневом `PUBLICATION-REPORT.md`.

## 4. Аудит импорта и карантина

- Архив: SHA256/CRC verified; 414 внешних членов, 14 вложенных ZIP (14/14 CRC OK), 63 группы дубликатов; оригинал не изменялся.
- 12/12 канонических envelopes == STATE.tsv; outer folder vs zip payload 0 отличий; 13/13 SOURCE-CHANGES совпали; 3/3 patch `git apply --check` rc=0 на `0c4a83f4`; 3/3 bundle verify/fetch/ancestor/source-blob PASS.
- UNVERIFIED `IMP2-01A-SHA-MISMATCH.zip` и `IMP2-02A-SHA-MISMATCH.zip`: CRC valid, но outer SHA mismatch; классифицированы (01A — более ранний envelope; 02A — REPORT/SHA256SUMS delta при совпадающих источниках/логах) и оставлены QUARANTINED/UNKNOWN. `03B LIMITATIONS.md` отсутствует.
- 180 facts / 58 edges / 7 conflicts; conflicts 7 open/0 resolved; классификация architectural=4, version-related=2, baseline-related=1; обе стороны сохранены. `stale=0`; status promotion=0.

## 5. Безопасность

- `python kb2_security_audit.py`: secret_candidates=0; personal regex matches=3514 классифицированы: historical_windows_user_path=3112 (existing baseline evidence; 0 новых), hex/numeric false positives=207+188, existing public open-source license/contact=7. Новые/изменённые файлы: 107 numeric/hex false positives, 0 новых Windows путей/email/секретов. `publishable_new_files_clean=true`. Исторические локальные пути в старой истории не переписывались; владелец уведомлён. См. `SECURITY-AUDIT.json`.
- Production/physics: `git diff --name-only 49f2cf21..HEAD` содержит только research/tools/knowledge/docs/manifests; `project/Source/` — 0 файлов.

## 6. Ограничения / NOT_RUN

UE/UHT/Win64 build, Chaos, GPU/D3D12/RTX3060, Windows NTFS/runtime, packaged/manual/soak, 10M и полный 1M durable, SPF current runtime bridge — **NOT_RUN**; автоматические standalone/isolated проверки не являются доказательством UE/GPU/runtime. Реальные запуски Haiku не выполнялись (workflow проверен симуляцией на temp DB). 03B LIMITATIONS.md отсутствует в исходном архиве. Решения владельца остаются OPEN/BLOCKED (39 записей).
