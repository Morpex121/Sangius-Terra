# CODEX-HANDOFF — KB3 / CE1

- KB3 создана на `research/terralab-knowledge-base-3` от KB2 `a38a5179b2fc75226c0cd6144789e0c3948873dc`; производственный код и `master` не изменялись.
- CE1 source `0a782ca4716f48515d4dc30dca5b12b5ae1c0a74`, mirror `9f2ac7b475abfb52f2adc25c0fa8fc7a706ea1b7`, archive SHA256 `211be9867cf75e98229bd7b48432c1c83980ad379fba8a7520cdbe5a3a810f01`; 17 CE1 результатов/экспериментов/систем/контрактов импортированы, 227 editor tests, 39 client scenarios, 15 profiles, 10 open conflicts, 26 frontier items, 8 Linux tasks.
- Не повышать статусы CE1: `reported_status` остаётся reported; `audit_status=ARTIFACT_AUDIT_CONFIRMED; independent rerun NOT_RUN`. Повторный UE/Win64/GPU rerun, VRAM и 30-мин soak — NOT_RUN.
- Открытые вопросы владельцу: OD-CE1-01 (журнал физических воздействий B→A), OD-CE1-02 (универсальная палитра/библиотека материалов), OD-CE1-03 (soak), OD-CE1-04 (формулировки сохранения/WMS 1M), плюс 39 решений KB2 без изменений.
- Критичные технические долги: пик после разреза 87.4307 мс (scenario 3 frame 33); полное окно сохранения 35.357 мс/фон 49–206 мс; доставка опорному соседу (targets=0); 1M/10M receipt limits; отсутствие универсальной палитры; FPS-инвариантность не доказана.
- Для GRAND-RESEARCH-2: импортировать результаты только после получения как RESEARCH-RESULT -> Knowledge-Delta v1, последовательно на копию/координатор; не считать незавершённую кампанию подтверждённой.
- Инструменты: `bootstrap_kb3.py` (GitHub/archive/db), `kb3_audit.py`, `research_io.py`, `ingest_package.py`, `build_context.py`, `release_kb3.py`; legacy `bootstrap_kb2.py` совместим.
- Артефакты: `AUDIT-REPORT.md`, `INGESTION-REPORT.md`, `MIGRATION-REPORT.md`, `TEST-REPORT.md`, `PERFORMANCE-REPORT.md`, `PUBLICATION-REPORT.md`, `OWNER-DECISIONS-RU.*`, `RESEARCH-FRONTIER.json`, `COMPUTATIONAL-BOTTLENECKS.json`, `CROSS-DOMAIN-RESEARCH-MAP.json`, `IMPLEMENTATION-CANDIDATES.json`.
