# Реестр отсутствующих источников (MISSING-SOURCES)

База знаний строится только из доступных локальных/зеркальных артефактов. Наличие имени, ссылки, плана или гипотезы не засчитывается как наличие источника. Этот файл — честный реестр пробелов на текущей ревизии.

## Не идентифицированы как отдельные доступные пакеты

- **RD4** — отдельный пакет с таким именем не найден в индексе и локальном дереве; ссылки/упоминания не считаются пакетом. (В инвентаре `manifests/RESEARCH-INVENTORY.csv` — 53 позиции `rd:*`, среди них RD4 отсутствует.)
- **CONVERGENCE-IMPLEMENTATION-1** и **CONVERGENCE-IMPLEMENTATION-2** — отдельные пакеты с точными именами не идентифицированы; сходные имена (например, Grand Convergence / Central Integration / Alpha05 / Convergence research) не подменяют их.
- **CODEX-TERRALAB-R2-PHYSICS-RUNE-AUDIT-1 / R3-PHYSICS-ACTIVATION-1 / SMS-TERRALAB-SUPPORT-LOSS-1 / CENTRAL-WORLD-FIRST-1/2** — в индексе есть только производные материалы и санитизированный дайджест `knowledge/CODEX-BRIEFS-2026-12-DIGEST.md`; сырые промпты/сессии Codex не публикуются и не являются частью переносимой поставки. Технические факты из брифов отмечены `proof=owner`/`owner-brief`/`historical-audit` и `scope`; они не доказывают реализацию.
- **Внешние приватные репозитории и удалённые ветки** за пределами локально доступных ссылок не выгружались. Git-реестр покрывает локально достижимую историю и доступные ссылки; удалённые ветки, не попавшие в локальные ссылки, неизвестны.
- **Точная связь packaged exe R2/R3 с SHA источников** не установлена: если прямых хешей/логов нет, provenance остаётся `UNKNOWN` (см. `DEF-R2-PROVENANCE-UNKNOWN`).

## Исключено намеренно

- Содержимое бинарных UE-ассетов, исполняемые файлы, сторонние плагины, производные сборки/кеши, пользовательские сохранения, токены, пароли, персональные данные и необработанные пользовательские логи. Схемы и операции сохранений берутся из кода и документов.
- Сырые локальные журналы и сырые Codex-сессии не входят в переносимую поставку; доступны только очищенные технические записи/хеши/дайджесты. В полной базе локальные источники (`local/*`) помечены `origin=local` и не попадают в portable snapshot.
- На этапе подготовки локального набора исключены крупные/бинарные элементы и ограничения индексатора (лимит документа 4 МиБ; исключения перечислены в метаданных полной базы). Архивы исследованы в подготовленном локальном наборе; автоимпорт ответов не распаковывает вложенные архивы.

## Не доказано / NOT_RUN / ограничения доказательств

- **79/79 выбранных UE Automation** на 877a84ad не подтверждают остальные тесты; старые 198/198 и 106/107 относятся к другим ревизиям/выборкам. Нет нового длительного прогона, выпуска клиента на 877a84ad, полной оценки графических настроек, раздельных времён записи мира и независимой привязки бинарника к SHA.
- **R2/R3 packaged real input, D3D12 hardware metrics, cold-process reload, ручной playtest** в этой сессии KB не запускались: ноутбук/UE/GPU не обязательны для KB; соответствующие статусы — `NOT_RUN`/`NOT_MEASURED`, а не PASS.
- **SMS RD1–RD3**: RD1/RD2 `BLOCKED_REVIEW`, RD3 и remediation `REVIEW_PENDING`, RD3 final K divergence 58%; нет принятого закона разрушения; WMS не имеет структурного persistence provider; AT2/PD solver не импортировать в production.
- **WMS**: подтверждён только scoped TT5 Copper контракт (один однородный медный объект); общий lifecycle, crash recovery, загрузка из меню и произвольные материалы не доказаны. Нормальный R2 имел `ST.Wms.CopperRuntime=0`.
- **SPH**: production stepping OFF; source-only 77/77 не является runtime PASS; визуальная вода/озеро/профиль жидкости не доказывают SPH; CPU reference не равен GPU runtime. `PROPERTY_SOURCE_SPLIT` и water shape contract остаются открытыми до явной приёмки.
- **Runes**: 44 руны и 44 статических `dispatch:` существуют в коде; 1936 Preview не являются 1936 физическими кастами; R2 packaged runtime-эксперименты, причинность тепловой области (35 изменений вне области) и cold/warm VFX требуют отдельного подтверждения.
- **Tests coverage**: не все тесты имеют машиночитаемые допуски, отрицательные примеры и воспроизводимые стенды; пустое поле означает неизвестное значение. Внешние материалы без подтверждённого запуска production-кода остаются исследованиями, отчётами или моделями.
- **Свежесть**: базовый индекс привязан к `877a84ad...`; локальные исследовательские снимки имеют разные даты и SHA. Исторические PASS/FAIL не повышают статус новых ревизий автоматически.

## Как проверить

- Полнотекстовый/структурный запрос: `python query.py --kind branches --json` / `python query.py --system WMS --defects`.
- Строгая проверка: `python validate.py --strict`.
- Список исследовательских пакетов: `manifests/RESEARCH-INVENTORY.csv`.
- Противоречия: `KNOWLEDGE-CONFLICTS.md`; отчёт о покрытии: `COVERAGE-REPORT.md`.

<!-- KB2:BEGIN -->
<!-- KB2:BEGIN -->
## KB2 · IMP2 (недостающие/исключённые первичные источники)

- **UNVERIFIED outer-mismatch ZIP**: `EXPERIMENTS/UNVERIFIED/IMP2-01A-SHA-MISMATCH.zip`, `IMP2-02A-SHA-MISMATCH.zip` — не канон, сохранены только в исходном архиве и в ARCHIVE-INVENTORY с SHA256; канонические exact recovered envelopes проверены.
- **03B LIMITATIONS.md**: отсутствует в исходном архиве; ограничения только в `EXPERIMENTS/IMP2-03B/REPORT.md`.
- **Оригинальные приватные/служебные материалы**: `CAMPAIGN.md`, `INPUT/`, `PROGRESS.json`, исходные `MANIFEST.json`/`SHA256SUMS`, 14 вложенных ZIP, 3 `.bundle` не входят в санитизированное зеркало (доступны только во внешнем архиве с SHA256 `f24420e0ca1cb3d1b27c4b34a6a93b760f5fa843bac589a49c9ad3f91f460397`).
- **UE/GPU/Windows runtime/Chaos evidence**: MSVC/UE/UHT, Windows NTFS/locks, D3D12/RTX3060, packaged/manual/soak — NOT_RUN, первичных логов нет.
- **Scale evidence**: полный 1M durable worker (только 28161 admitted/28161 durable из 1M submissions, 971839 refused), C 1M, 10M — отсутствуют/не выполнялись.
- **Owner decisions**: D-2, D-6, R-07, R-09, F4, P1-4, P2-2, REQ-3/4/7 и др. — решения владельца отсутствуют, записаны как OPEN/BLOCKED.
- **SPF**: импортирована только выбранная пара `thermal_enthalpy`/`thermal_bridge` + `SPF-THERMAL-BRIDGE-PARITY` + gate; полный corpus 82 evidence/текущий local SPF runtime/исторические 2169cdc/21fe586 не заявляются как проверенные.
- **Current baseline reconciliation**: кандидаты IMP2 относятся к pinned 0c4a83f4; сверка с текущим 877a84ad (WMS save path, K5/ARS/SimLoad/SPH wakes, локальный 82 ms save/79/79) не выполнена и не выдаётся за доказательство.
- Ранее перечисленные в KB1 пробелы (RD4, CONVERGENCE-IMPLEMENTATION-1/2, raw Codex sessions, packaged R2/R3, SPH runtime stepping OFF и др.) сохраняются.
<!-- KB2:END -->
<!-- KB2:END -->
<!-- KB2:END -->

<!-- KB2-AUDIT:BEGIN -->
<!-- KB2-AUDIT:BEGIN -->
## KB2 · дополнение аудита

- UNVERIFIED outer-mismatch ZIP (01A/02A) сохранены только в исходном архиве/инвентаре; канон — exact-State envelopes; снятия карантина без доказательств нет.
- 03B LIMITATIONS.md отсутствует в исходном архиве; ограничения только в REPORT.md.
- Полная 412-МБ БД и local-origin источники (8200) не входят в Git/portable; portable содержит 1167 mirror-источников, все 180 IMP2 facts/7 conflicts/SPF parity; см. PORTABLE-COVERAGE.json.
- Реальные UE/UHT/Win64, Chaos, GPU/D3D12/RTX3060, NTFS/runtime, packaged/manual/soak, 10M, полный 1M durable, SPF current runtime bridge и реальные запуски Haiku отсутствуют (NOT_RUN); 39 owner decisions остаются OPEN/BLOCKED.
<!-- KB2-AUDIT:END -->
<!-- KB2-AUDIT:END -->
