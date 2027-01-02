# TerraLab · AGENT-QUICKSTART (KB2 / IMP2)

KB2 / IMP2: доступны задачи IMP2-01A..IMP2-04C (12) и контекстные пакеты по профилям MICRO/SMALL/STANDARD/EXTENDED/CUSTOM.
- Соберите пакет: python build_context.py --task IMP2-04A --target SMALL --out A.zip (аналогично B/C).
- В пакете: обязательные REPORT/CONTRACTS/TESTS/LIMITATIONS/OWNER-SUMMARY + KB1 контракты; research.jsonl — candidates/frontier/defects/decisions; forbidden.jsonl — rejected; criteria.json.
- Статусы: STANDALONE_TESTED/PARTIAL/RESEARCH_PROTOTYPE, integration_present=false; UE/GPU/Chaos/Windows runtime NOT_RUN; pinned 0c4a83f4 != current 877a84ad. Не выдавайте standalone PASS за UE PASS.
- Смотрите OWNER-SUMMARY-RU.md, RESEARCH-FRONTIER.json, IMPLEMENTATION-CANDIDATES.json, TEST-REPORT.md, LIMITATIONS.md; конфликты — query.py --conflicts.
- Возврат: notes.md + items.json (+ tests/results/changes.patch), python return_delta.py worker-X, только knowledge-delta.zip; SQLite не редактируйте.

Полная версия: `AGENT-QUICKSTART.txt`, `THREE-HAIKU-WORKFLOW.md`, `OWNER-SUMMARY-RU.md`.
