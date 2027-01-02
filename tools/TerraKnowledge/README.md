# TerraLab Knowledge Base 3 — Sangius Terra / Adaptive Matter

KB3 — машиночитаемая инженерная память проекта (Python 3 stdlib + SQLite/FTS5), созданная на KB2 и фактических результатах CE1 (`TERRALAB-CONVERGENCE-ENGINE-INTEGRATION-1`). Производственный код не изменялся.

## Быстрый старт
```sh
python3 bootstrap_kb3.py --db knowledge.sqlite --task KB3-L01 --profile SMALL --out-context L01.zip
# или из GitHub branch:
python3 tools/TerraKnowledge/bootstrap_kb3.py --github --workspace /tmp/kb3 --task KB3-L01 --profile SMALL --out-context /tmp/L01.zip
python3 validate.py --db knowledge.sqlite --strict
python3 query.py --db knowledge.sqlite --task KB3-L01 --json
python3 query.py --db knowledge.sqlite --system K5 --contracts --json
python3 query.py --db knowledge.sqlite --conflicts --json
python3 build_context.py --db knowledge.sqlite --task KB3-L01 --target SMALL --out L01.zip
```

## Состав
- `knowledge.sqlite` — portable DB: schema v2/FTS5, meta `kb_version=3`, 17 CE1 results, 17 experiments/systems/contracts, 227 editor tests, 39 client scenarios, 15 profiles, 26 frontier items, 8 Linux tasks, 10 open conflicts (7 KB2 + 3 CE1), 0 stale.
- `research/terralab-convergence-engine-1/` — CE1 mirror + evidence + source snapshot + tools/ce1 (в Git-ветке; в архиве сводка/отчёты и БД).
- `history/kb2/` — сохранённые KB2 final отчёты; KB2 отдельно доступен в ветке `research/terralab-knowledge-base-2` и архиве KB2.
- Машиночитаемые реестры: `KNOWLEDGE-DELTA.json`, `SYSTEM-DEPENDENCIES.json`, `CONTRACT-DELTA.json`, `RESEARCH-COVERAGE.json`, `RESEARCH-FRONTIER.json`, `COMPUTATIONAL-BOTTLENECKS.json`, `CROSS-DOMAIN-RESEARCH-MAP.json`, `IMPLEMENTATION-CANDIDATES.json`, `OWNER-DECISIONS-RU.json`, `PORTABLE-COVERAGE.json`.
- Отчёты: `AUDIT-REPORT.md`, `INGESTION-REPORT.md`, `MIGRATION-REPORT.md`, `TEST-REPORT.md`, `PERFORMANCE-REPORT.md`, `PUBLICATION-REPORT.md`, `OWNER-SUMMARY-RU.md`, `KNOWLEDGE-CONFLICTS.md`, `REJECTED-APPROACHES.md`, `LIMITATIONS.md`, `CODEX-HANDOFF.md`.
- Инструменты: `bootstrap_kb3.py` (+совместимый `bootstrap_kb2.py`), `ce1_import.py`, `kb3_audit.py`, `research_io.py`, `ingest_package.py`, `build_context.py`, `query.py`, `validate.py`, `portable.py`, `release_kb3.py`, `kb3_report.py`, `kb3_security_audit.py`, `schemas/`, `examples/`, `tests/`.

## Статусы и границы
- CE1 `reported_status` сохранён как reported (не verified/approved в KB3); `audit_status=ARTIFACT_AUDIT_CONFIRMED; independent rerun NOT_RUN`.
- 227/227 GameEditor проверены по отчёту; client.json 39 попыток = 37 PASS + 2 FAIL с исправленными fixture/повторами.
- 82.57→15.02 мс — только async game-thread capture; окно 35.357 мс/фон 49–206 мс.
- WMS 1M — standalone индекс производных квитанций, не 1M игровых сохранений/физический журнал.
- UE/Win64/GPU rerun, VRAM, 30-min soak, 1M C++ rerun — NOT_RUN. GRAND-RESEARCH-2 — IN_PROGRESS_UNCONFIRMED.
- См. `LIMITATIONS.md`, `KNOWLEDGE-CONFLICTS.md`, `AUDIT-REPORT.md`, `OWNER-DECISIONS-RU.md`.
