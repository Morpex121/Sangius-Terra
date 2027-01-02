# TerraLab · база знаний 1 (итоговая сводка владельцу)

**Версия игры 877a84ad**. Индекс, пакеты, журнал изменений и отчёты отделены от физического
кода. Сборка на рабочем столе осталась на affc69d9. В этой работе физика и production-код
не менялись.

## Что можно делать

Передайте Haiku один или несколько архивов из `packages/` (A–E) либо соберите контекст
`build_context.py`. В пакете есть задача, исходники, ограничения, критерии приёмки, ссылки
на тесты и скрипт возврата. Три (или пять) агентов могут работать независимо; координатор
принимает ответы через `ingest_package.py` последовательно. Импорт не исполняет присланный
код; противоречащие версии остаются видимыми вместе с задачей на разбор.

| Пакет | Задача | Ожидаемое решение |
|---|---|---|
| A | Сохранение мира и WMS | Отделить сбор снимка от проверки ревизии и записи |
| B | Физические транзакции | Проверить балансы на малых и больших величинах |
| C | Расписание, K5, ARS, SPH | Оценить отставание и задержки пробуждения |
| D | SMS и разрушения | Проверить удаление опоры и отмену разреза |
| E | Материалы, LOD и Niagara | Исключить обратную запись из представления в физику |

Профили контекста: MICRO 32 KiB, SMALL 128 KiB, STANDARD 512 KiB, EXTENDED 1 MiB,
CUSTOM `--budget-kib`. Если обязательные материалы не влезают, пакет автоматически делится
на linked-части (обязательные записи и полный criteria.json не усекаются), большие
обязательные источники — на chunks с проверкой sha256. Инструкции: `THREE-HAIKU-WORKFLOW.md`,
`AGENT-QUICKSTART.txt`, `DOT-QUICKSTART.txt`.

## Что подтверждено

- Весь набор проверок KB: 32/32 unit-теста (включая профили, linked split, chunks,
  rename/stale/recovery, смену baseline, 3- и 5-агентные сценарии, отказ на секретах);
  `validate.py --strict` проходит на полной и переносимой БД; 15/15 end-to-end сценариев
  контекста (SPH, ARS, WMS, WGS, тепло/фазы, EM, SMS, лес, руны, визуал, транзакция, R3).
- Три независимых агента: 3 пары конфликтов, повторный импорт duplicate, исходная БД не
  изменена; пять агентов: 10 пар конфликтов. В автоматическом `conflicts` полной/переносимой
  БД — 0; отсутствующих ссылок — 0. Смысловые противоречия — 19 строк в KNOWLEDGE-CONFLICTS.md;
  пробелы — 20 пунктов в MISSING-SOURCES.md (RD4, CONVERGENCE-IMPLEMENTATION-1/2, сырые
  Codex-сессии, packaged provenance и др.).
- Измерено на этой машине (Windows, Python 3.14.7, SQLite 3.50.4): полная первичная
  индексация 26,6 с / 72,5 МиБ пик; повтор 4,3 с; инкремент +1/−1 файл 4,6/4,5 с; сборка
  переносимой БД 9,6 с / 50,4 МиБ; размеры БД 405,7 МБ (полная) и 38,4 МБ (переносимая).
  Цель <512 МиБ типовых операций на замерах выполнена; песочница Haiku не замерялась.
- В исходном дереве совпали 793 экспортированных файла Game/Source. Остальные восемь
  объектов Git — семь exe и резервная копия. GameEditor успешно собран. Прошли 79 выбранных
  тестов версии 877a84ad; в ходе работы над индексом тесты UE не перезапускались. Сверены
  сохранённые результаты и девять первичных артефактов. Старый результат 198/198 — другая
  ревизия.
- Два сеанса в режиме игры с D3D12 и ограничением 30 FPS прошли по 720 кадров. После
  стартовой задержки SimLoad вернулся с уровня 1 к 0. Изменение ложного учёта ожидания
  подтверждает также GovIntentionalWait.
- В пробе K5 получено 200 000 запросов, 126 491 уникальная цель, 73 509 повторов и ноль
  потерянных целей. Отрицательный контроль обнаружил одну потерю. Очередь резерва достигала
  125 467, ожидание измерено в 126 490 операциях, без оценки времени в миллисекундах.
- Переключение индекса ARS проверялось в мире редактора. Пробуждения SPH учитываются
  раздельно. SPHOBS ограничен копиями 32–128 частиц. Проверены совпадение, искусственная
  ошибка и пропуск. У наблюдателя нет полномочий менять мир.

Всё это относится к указанным сценариям. Итоговый процент интеграции по числу файлов,
символов или тестов не вычислялся. Содержимое переносимого среза, размеры и SHA финального
архива — в COVERAGE-REPORT.md, PERFORMANCE-REPORT.md, `PUBLICATION-REPORT.md` и манифестах.

<!-- KB2:BEGIN -->
<!-- KB2:BEGIN -->
## TERRALAB-KNOWLEDGE-BASE-2 — CONVERGENCE INGESTION (IMP2)

- Исходный архив `TERRALAB-CONVERGENCE-IMPLEMENTATION-2-FINAL.zip` проверен: SHA256 `f24420e0ca1cb3d1b27c4b34a6a93b760f5fa843bac589a49c9ad3f91f460397`, 52926288 байт, 414 внешних членов, 14 вложенных ZIP (CRC ok), 63 группы дубликатов; 2 UNVERIFIED outer-mismatch ZIP помечены UNKNOWN и изолированы. Оригинал не изменялся.
- В техническое зеркало `research/terralab-convergence-implementation-2/` вошло 389 санитизированных файлов (1678652 байт): 12 экспериментов/ревью (REPORT/CONTRACTS/TESTS/LIMITATIONS/OWNER-DECISIONS/CODE), 13 SOURCE-CHANGES, 3 cumulative patch, логи, verify JSON, ARCHIVE-INVENTORY.json; приватные INPUT/CAMPAIGN/PROGRESS и дублирующие ZIP/bundle не публикуются.
- Новая структурированная проекция: **180 фактов** (branches=3, candidates=16, claims=14, contracts=16, decisions=25, defects=36, frontier=14, measurements=31, tasks=12, tests=13), 58 рёбер, **7 конфликтов** (обе версии сохранены). SQLite/FTS5 обновлена инкрементально: активных источников 14670, documents 14670, symbols 14195, tasks 44, contracts 1473, defects 146, measurements 32; stale=0, schema 2, integrity FK ok.
- Статусы: 9 кандидатов 01/02/04 — `STANDALONE_TESTED` с `PARTIAL` и `integration_present=false`; 3 ревью 03 — `PARTIAL`; промежуточные 01/02/03 `artifact_state=SUPERSEDED`; 16 candidate facts `RESEARCH_PROTOTYPE`; 10 rejected; 2 quarantine `UNKNOWN`. **0** `ENGINE_INTEGRATED`, **0** `UE_RUNTIME_VERIFIED`, **0** `GPU_VERIFIED`.
- Технические итоги по агентам: A (persistence) — bounded compaction/worker/platform backend, P0 duplicate-only/retry исправлены в 04A, 1M worker только 28161 admitted (не полный 1M); B (physics) — commit ledger, two-phase reserve/finalize, Conflict/TSan/fail-closed fixed in 04B, durable adapter seam без wiring, legacy one-shot не durable; C (runtime) — bounded frontier, stale ResumeBits 32/5000→0/5000, DeferredEdges/CountLost/age исправлены/частично, rewalk +698/5000 повторов, SliceRouter retry заблокирован, production defaults OFF. UE/GPU/Chaos/Windows runtime/soak NOT_RUN; pinned base 0c4a83f4 не равен текущему 877a84ad.
- SPF: read-only импорт пары thermal contracts (`thermal_enthalpy`, `thermal_bridge`) + evidence `SPF-THERMAL-BRIDGE-PARITY` + gate 23/23 PASS (isolated SPF corpus, не UE runtime).
- Проверки: **46/46 unit-тестов** (32 KB1 + 7 IMP2 + 7 audit), **19/19 E2E сценариев** на полной и переносимой БД, 3- и 5-агентные workflows, bootstrap/3-agent simulation, strict validation, portable БД 45088768 байт (сборка 10.7434 с, peak RSS 52793344 Б), инкрементальное обновление KB1→KB2 6.5793 с.
- Артефакты: `INGESTION-REPORT.md`, `KNOWLEDGE-DELTA.json`, `SYSTEM-DEPENDENCIES.json`, `CONTRACT-DELTA.json`, `RESEARCH-COVERAGE.json`, `RESEARCH-FRONTIER.json`, `IMPLEMENTATION-CANDIDATES.json`, `CODEX-HANDOFF.md`, `REJECTED-APPROACHES.md`, `LIMITATIONS.md`, `TEST-REPORT.md`, `PERFORMANCE-REPORT.md`, обновлённые `KNOWLEDGE-CONFLICTS.md`, `MISSING-SOURCES.md`, `THREE-HAIKU-WORKFLOW.md`, `AGENT-QUICKSTART.txt/.md`. Только локальный коммит в `research/terralab-knowledge-base-2`; remote/cloud-lab не обновлялись.
<!-- KB2:END -->
<!-- KB2:END -->
<!-- KB2:END -->

<!-- KB2-AUDIT:BEGIN -->
<!-- KB2-AUDIT:BEGIN -->
## KB2 FINAL AUDIT — итог

- Независимый аудит: оригинал архива SHA256/CRC подтверждён (52 926 288 Б, 414 членов, 14 вложенных ZIP, 14/14 CRC, 63 групп дублей); 12/12 канонических envelopes == STATE.tsv и outer folder == zip payload; 13/13 SOURCE-CHANGES хешей; 3/3 патча apply --check rc=0; 3/3 bundle verify/fetch/ancestry/source blobs PASS. UNVERIFIED 01A/02A остаются QUARANTINED/UNKNOWN (01A — более ранний envelope, 02A — только REPORT/SHA256SUMS delta); 03B LIMITATIONS.md отсутствует.
- Знание: 180 структурированных facts, 58 edges, 7 conflicts (7 открыто, 0 разрешено; architectural=4, version-related=2, baseline-related=1; обе стороны сохранены). 39 записей OWNER-DECISIONS (31 OPEN, 2 OPEN_CONFIRMATION, 4 BLOCKED, 1 FIXED_CANDIDATE_OWNER_CONFIRM, 1 POLICY_PROPOSED) — ничего не применено в production. RESEARCH-FRONTIER обновлён (14 пунктов с evidence/prereq/acceptance/confidence/environment + карта 3 Linux-направлений без назначения тем владельцем); RESEARCH-COVERAGE/CANDIDATES/CODEX-HANDOFF обновлены с учётом baseline 0c4a83f4 vs 877a84ad (A: 6 новых путей; B: текст без mirror-конфликта, но defaults/untagged/UE; C: TerraWakeCascade.h изменён 30+/4-, SliceRouter менялся → rebase/retry).
- 1M worker: 1 000 000 Enqueue-попыток → queued/durable 28 161, refused 971 839 (97.18%), queue cap 8192, rss delta 7260 KiB. Классификация: EXPECTED_BOUNDED_BACKPRESSURE, не дефект durability, но НЕ полный 1M durable; будущие критерии (retry-loop, QueueFullCount/Bytes, total memory, 10M/soak) в IMPLEMENTATION-CANDIDATES.json.
- Portable: full 14 670 active sources (8200 local + 6470 mirror) vs portable 1167 mirror; все 180 IMP2 facts, 7 conflicts, SPF parity, mirror inventory в portable; пробелы и способы получения — PORTABLE-COVERAGE.json. Full 412 МБ БД не в Git; portable 45 088 768 Б.
- Безопасность: 0 secrets; 3514 personal regex-совпадений классифицированы по фактическим значениям: 3112 исторических Windows owner paths (existing baseline evidence, 0 новых), 207 hex/SHA false positive, 188 decimal fraction false positive, 7 public open-source license/contact в existing baseline. Новые/изменённые файлы: 103 numeric/hex false positive, 0 новых Windows путей/email/секретов. История не переписывалась; владелец уведомлён.
- Проверки: 46/46 unit (32 KB1 + 7 IMP2 + 7 audit), 19/19 E2E на full и portable, three_agents/five_agents, bootstrap offline smoke/context, симуляция трёх Haiku (`examples/three_haiku_cycle.py`: 3 контекста/3 пакета/24 item/3 конфликта/3 duplicate/repeat/source unchanged/strict PASS; real_haiku_runs=0). Production/physics diff = 0 (`project/Source/` не изменялся).
- Артефакты: OWNER-DECISIONS-RU.md/.json, PORTABLE-COVERAGE.json, RESEARCH-TASK.json, RESEARCH-RESULT.json, schemas/research-*.schema.json, research_io.py, bootstrap_kb2.py, BOOTSTRAP.md, examples/three_haiku_cycle.py, tests/test_kb2_audit.py, AUDIT-REPORT.md, SECURITY-AUDIT.json, AUDIT-BASELINE.json; обновлены все KB2-отчёты/карты. Публикация/архив: см. корневой PUBLICATION-REPORT.md и финальный коммит; cloud-lab обновляется только fast-forward.
- NOT_RUN: UE/UHT/Win64, Chaos, GPU/D3D12/RTX3060, NTFS/runtime, packaged/manual/soak, 10M, полный 1M durable, SPF current runtime bridge; реальные запуски Haiku не выполнялись.
<!-- KB2-AUDIT:END -->
<!-- KB2-AUDIT:END -->
