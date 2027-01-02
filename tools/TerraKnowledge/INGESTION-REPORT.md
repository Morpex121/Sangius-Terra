# INGESTION-REPORT — TERRALAB-KNOWLEDGE-BASE-2 (IMP2)

## Исходный архив и инвентаризация
- Архив: `TERRALAB-CONVERGENCE-IMPLEMENTATION-2-FINAL.zip`  SHA256 `f24420e0ca1cb3d1b27c4b34a6a93b760f5fa843bac589a49c9ad3f91f460397` (52 926 288 байт).
- Внешних членов: 414; вложенных ZIP: 14 (CRC ok: 14); групп одинаковых SHA256: 63.
- В санитизированное зеркало скопировано 387 файлов архива (+2 SPF-проекции)  1 678 652 байт; санитизировано путей: 41 файлов.
- Исключены из зеркала и сохранены только в исходном архиве (его SHA в отчёте): CAMPAIGN.md/INPUT/PROGRESS.json/оригинальные MANIFEST+SHA256SUMS, 14 вложенных ZIP, 3 git bundle, 2 UNVERIFIED ZIP. Код из архива не исполнялся.
- Канонические финальные кандидаты: `04A` commit `1a7e519d...`, `04B` commit `17336c50...`, `04C` commit `90ca8b95...`; их patch apply check PASS, bundle verify rc=0, source-copy hashes совпали; GitHub publication NOT_PUBLISHED_REF_ABSENT. 01/02/03 — промежуточные/ревью, помечены SUPERSEDED для артефактов.
- Карантин: IMP2-01A-SHA-MISMATCH.zip (e0ea9ab97076…, 78299 Б), IMP2-02A-SHA-MISMATCH.zip (391cc348cef5…, 16612195 Б) — помечены UNKNOWN/UNVERIFIED, не используются как канон.

## Что извлечено в SQLite/FTS5
- Структурированный импорт: 180 фактов (branches=3, candidates=16, claims=14, contracts=16, decisions=25, defects=36, frontier=14, measurements=31, tasks=12, tests=13), 58 связей, 7 сохранённых конфликтов; SPF-фактов: 4.
- Активная БД: kinds `branches=179, builds=1, candidates=16, claims=14, commits=1761, contracts=1473, decisions=1536, defects=146, documents=14670, frontier=14, measurements=32, performance=2, runes=44, symbols=14195, systems=62, tasks=44, tests=1570`; edges=57829; stale=0; schema=2; FTS5; integrity_check=ok; foreign_key_check пуст.
- Дельта к KB1: documents +393, symbols +470, edges +895, tasks +12, contracts +16, defects +36, measurements +31; конфликтов: 7 (ранее 0).
- Содержание: 12 отчётов/задач (01–04 A/B/C), 30 строк performance CSV, 13 изменённых путей/3 патча/3 bundle-проверки, 10 ключевых контрактов + 3 пакета контрактов + shared boundary, 36 дефектов/ограничений, 15 открытых решений, 10 отвергнутых подходов, 14 пунктов frontier, 14 claims конфликтов; SPF: thermal_enthalpy + thermal_bridge + SPF-THERMAL-BRIDGE-PARITY (23/23 PASS) + gate.
- Технические исходники/тесты/логи/патчи сохранены в зеркале; сырые prompt/session URL, приватные каталоги и coordinator PROGRESS не публикуются в зеркале; исходные SHA256 файлов сохранены в ARCHIVE-INVENTORY.json.

## Статусы (строгое разделение измерений)
| Состояние | Что означает в KB2 | Количество |
|---|---|---|
| DESIGN_ONLY | shared-boundary proposal (imp2-contract:shared-boundary); no runtime code | 1 contract |
| RESEARCH_PROTOTYPE | 13 changed source paths + 3 branches/patches as candidates; default OFF/not wired | 16 candidate facts |
| STANDALONE_TESTED | 01A/01B/01C/02A/02B/02C/04A/04B/04C standalone g++ tests; UE/GPU/Chaos/Windows runtime NOT_RUN | 9 task records |
| ENGINE_INTEGRATED | none | 0 |
| UE_RUNTIME_VERIFIED | none; UE/UHT/runtime NOT_RUN | 0 |
| GPU_VERIFIED | none; GPU/D3D12/RTX3060 NOT_RUN | 0 |
| PARTIAL | 03A/03B/03C cross-review records and partial/fixed findings | 3 task records + partial defects |
| BLOCKED | cross-owner durable adapter, SliceRouter retry, current-mirror reconciliation | 8 frontier items |
| SUPERSEDED | 01/02 intermediate artifacts superseded per agent by 04A/04B/04C | 9 task artifact_state=SUPERSEDED |
| REJECTED | rejected approaches/forbidden claims (legacy one-shot durable, scope aliasing, etc.) | 10 rejected decisions |
| UNKNOWN | 2 UNVERIFIED outer-SHA-mismatch archives quarantined | 2 quarantine facts |

Ни один IMP2-факт не повышен до ENGINE_INTEGRATED/UE_RUNTIME_VERIFIED/GPU_VERIFIED. Standalone PASS не равен UE PASS; documentation != implementation; implementation != correctness; success autonomous test != engine integration. Исторические 01/02/03 не перезаписывают 04, обе версии сохранены (см. KNOWLEDGE-CONFLICTS.md, conflicts=7).

## Инструменты и воспроизводимость
- `tools/TerraKnowledge/imp2_import.py` — read-only проверка ZIP/CRC/SHA, рекурсивный инвентарь, санитизация зеркала, генерация `knowledge/imp2-import.json`; повторный запуск над тем же архивом даёт те же данные.
- `extract.py`/`register.py` — индексация зеркала, FTS5, символы SOURCE-CHANGES, импорт структурированных фактов/связей/конфликтов.
- `portable.py` — allowlist расширен зеркалом IMP2, `knowledge/imp2-import.json`, SPF thermal-bridge-parity; переносимая БД содержит 1167 источников, 45 088 768 байт (измерено; итоговая portable 45 088 768 Б).
- `build_context.py` — IMP2/SPF записи доступны как обязательные файлы IMP2-задач и как optional research records с учётом профиля; текущие обязательные контракты KB1 не изменены; лимиты профиля не усекают обязательные файлы.
- `tests/test_imp2.py` — 7 новых приёмочных тестов (всего 46/46); `scenario_suite.py` — 19/19 сценариев (добавлены IMP2-04A/B/C и 03A).

Машиночитаемые отчёты: `KNOWLEDGE-DELTA.json`, `SYSTEM-DEPENDENCIES.json`, `CONTRACT-DELTA.json`, `RESEARCH-COVERAGE.json`, `RESEARCH-FRONTIER.json`, `IMPLEMENTATION-CANDIDATES.json`.

<!-- KB2-AUDIT:BEGIN -->
<!-- KB2-AUDIT:BEGIN -->
## Финальный аудит KB2

- Проверены/зафиксированы: 12 canonical envelopes, 13 source changes, 3 patches, 3 bundles, 2 quarantine UNVERIFIED, 03B missing LIMITATIONS; 180 facts/58 edges/7 conflicts (open=7, resolved=0; классификация architectural=4, version-related=2, baseline-related=1).
- `OWNER-DECISIONS-RU.md/.json` — 39 записей (31 OPEN, 2 OPEN_CONFIRMATION, 4 BLOCKED, 1 FIXED_CANDIDATE_OWNER_CONFIRM, 1 POLICY_PROPOSED); ничего не применено. `RESEARCH-FRONTIER.json` v2 — 14 пунктов с evidence/prerequisites/acceptance/confidence/environment и картой 3 независимых Linux-направлений (владелец назначает темы).
- `IMPLEMENTATION-CANDIDATES.json` v2: baseline comparison (0c4a83f4 vs 877a84ad; 13 source files changed), transfer conflict map A/B/C, platform differences, integration order, NOT_RUN, 1M analysis (expected bounded backpressure; NOT full 1M durable). `CODEX-HANDOFF.md` обновлён.
- Portable parity/пробелы — `PORTABLE-COVERAGE.json`; bootstrap/форматы — `BOOTSTRAP.md`, `RESEARCH-TASK.json`, `RESEARCH-RESULT.json`, `research_io.py`, `bootstrap_kb2.py`; тесты 46/46; безопасность — `SECURITY-AUDIT.json` (0 secrets, 0 новых Windows путей/email). Полный отчёт — `AUDIT-REPORT.md`.
<!-- KB2-AUDIT:END -->
<!-- KB2-AUDIT:END -->
