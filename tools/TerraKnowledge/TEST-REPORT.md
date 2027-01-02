# TEST-REPORT — KB3 фактические проверки

## Summary
- PASS: **10**, FAIL: **0**, NOT_RUN: **7**.
- Политика: FAIL блокирует публикацию; NOT_RUN не считается PASS и не имитируется.
- Машиночитаемый результат: `KB3-CHECKS.json`; аудит CE1: `AUDIT-REPORT.md`; миграция: `MIGRATION-REPORT.md`.

## Проверки (фактически выполнены)
| ID | Статус | Проверка |
|---|---|---|
| `sqlite_integrity_fk_schema` | PASS | SQLite integrity, FK, schema and strict validation |
| `ce1_archive_evidence_provenance` | PASS | CE1 archive SHA/CRC/checksums, 17 result provenance, CSV recompute, DriveCompare |
| `ce1_structured_import` | PASS | CE1 structured facts, tests, performance and no status promotion |
| `fts_search_index` | PASS | FTS5 search index integrity and CE1/KB3 query smoke |
| `migration_kb2_to_kb3` | PASS | KB2 -> KB3 migration preserves facts, tasks, conflicts, sources |
| `idempotent_import_rebuild` | PASS | Rebuild idempotence and old Knowledge-Delta v1 reimport duplicate detection |
| `sequential_three_agents` | PASS | Sequential import of three independent agent results with conflicts/duplicates |
| `context_generation` | PASS | Independent context generation (KB3-L01 and legacy IMP2-04A) |
| `provenance_integrity` | PASS | Fact provenance and file reference SHA256 integrity |
| `production_code_unchanged` | PASS | No production/source mirror code changes in KB3 branch |
| `kb3_archive_integrity` | NOT_RUN | KB3 archive CRC/SHA256SUMS/MANIFEST self-check |
| `ue_editor_rerun` | NOT_RUN | Independent Unreal Editor 227/227 rerun on this machine |
| `windows_client_rerun` | NOT_RUN | Independent Win64 D3D12 client scenario rerun |
| `gpu_vram_hardware` | NOT_RUN | GPU/VRAM and target hardware measurement |
| `soak_30min` | NOT_RUN | 30-minute stability soak |
| `index_1m_rerun` | NOT_RUN | Independent 1M receipt index compile/run rerun |
| `grand_research_2` | NOT_RUN | TERRALAB-GRAND-RESEARCH-2 results import |

## Дополнительные фактические прогоны
- `python -m unittest discover -s tests -v`: **52/52 OK** (46 KB2/совместимых + 6 KB3, ~3.2 s, локально).
- `scenario_suite.py` на KB3 portable DB: **19/19 PASS**, max_prep ~0.86 s, 7 linked-split сценариев, mandatory_missing=0.
- `examples/three_haiku_cycle.py` на копии KB3 DB: 3 агента/3 пакета, конфликты на общий id обнаружены, повторный импорт duplicate, исходная DB не изменена.
- `portable.py` собрал KB3 portable DB из KB3-ветки: integrity=ok, FK=0, FTS5, schema=2, `kb_version=3`, conflicts=10, stale=0.
- `kb3_audit.py` выполнил пересчёт 15 CSV-профилей (расхождения только округление), `DriveCompare.py`: Fixed30/60 rc=1, Pair30/60 rc=0.
- Старый Knowledge-Delta v1 (CE1 архив) импортирован на копию KB3 DB: 17 items, 0 conflicts, stale=false; повторный импорт -> `duplicate=true`.
- Три последовательных агентских пакета: 3 packages, 3 конфликта на общий id с разными payload, повторный пакет -> duplicate.
- Контексты KB3-L01 SMALL и legacy IMP2-04A SMALL: CRC/SHA256SUMS/MANIFEST/criteria PASS.
- Секреты/персональные данные новых файлов: 0 секретов, 0 новых Windows-user путей; CE1 архив: 0 совпадений (`SECURITY-AUDIT.json`).
- Production code mirror: `git diff a38a5179 -- project/Source Game/Source` пуст; рабочее дерево KB3 не меняет production.

## NOT_RUN (не имитируется)
- Независимый UE Editor 227/227 rerun — нет UE-среды в этой сессии; проверены отчёт/JSON/хеши CE1.
- Win64 D3D12 client scenario rerun — NOT_RUN; `client.json` содержит 37 PASS + 2 исходных FAIL с исправленными fixture/повторами.
- GPU/VRAM измерение RTX 3060 Laptop 6GB — NOT_MEASURED.
- 30-минутный soak — NOT_RUN (владелец).
- 1M receipt index компиляция/прогон — NOT_RUN (нет MSVC/g++); проверены `INDEX-1M/FAULT/READBACK.txt`.
- TERRALAB-GRAND-RESEARCH-2 — IN_PROGRESS, результаты не получены/не импортированы/не подтверждены.

## Границы
Прохождение автоматизированных тестов CE1 не является доказательством полной работоспособности всех физических взаимодействий: проверены конкретные сценарии (см. `AUDIT-REPORT.md`, `RESEARCH-COVERAGE.json`, `LIMITATIONS.md`).
