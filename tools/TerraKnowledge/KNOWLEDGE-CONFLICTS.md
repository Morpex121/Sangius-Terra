# Противоречия и границы доказательств

Противоречия сохраняются вместе с provenance и объяснением; историческая запись не перезаписывает текущую и не повышает её статус. Автоматический детектор `conflicts` сравнивает тип и нормализованное содержимое одного стабильного ID (в исходном снимке — 0 импортированных конфликтов); смысловые расхождения ниже сопоставлены вручную.

| Вопрос | Разделение версий / источников | Решение и границы |
|---|---|---|
| Старая сводка K5 называет 73 509 запросов потерянными | Восстановленный генератор и UE различают повтор и пропуск адресата | Использовать множество целей; `risk:K5` — историческая запись; доставка при отмене разрушения требует проверки |
| По старой сводке SPHOBS не проверен | На 877a84ad пройдена изоляция успеха, сбоя и пропуска | Статус OBSERVER сохранён; полномочий на запись нет |
| 198/198, ранние 106/107 и нынешние 79/79 | Выборки и ревизии различаются | Для 877a84ad — только 79 выбранных и две реальные трассы; старые числа не переносятся |
| Отставание воды уменьшилось при TerraDebtBudget | В фазе воды вырос p99, повторов недостаточно | Сохранить опциональность; сравнимые условия до решения; один прогон не доказывает причинность |
| 44 описания рун и 44 точки диспетчеризации | Исторические игровые проверки и текущий статический маршрут различаются | Для конкретной руны проверять `contract:rune:NAME` и `dispatch:NAME`; статический dispatch не равен runtime-эффекту |
| R2 packed: Liquid при 293 K показывает solid=1 и E=0 | R2 — историческое наблюдение; R3 требует явного lifecycle | Не маскировать UI и не считать uninitialized валидной материей; исправление и регрессия — критерий R3 C, а не автоматический PASS |
| R2 775/775 запусков без ресурсов оформления/принятого каста | Наличие VFX/материала не доказывает физику; D3D12 packaged не проверен | R3 D требует законного восстановления soft references/cook; физика не подменяется визуалом; Gas в профиле не означает газовую динамику |
| R2: `ST.Wms.CopperRuntime=0`, F5/F6 — журнал, не сохранение мира | WMS scoped TT5 Copper подтверждён отдельно; универсальное сохранение нет | Production WMS OFF; cold-process reload проверять отдельно; WMS не имеет структурного persistence provider; не выдавать scoped PASS за общий lifecycle |
| R2 thermal: 108/108 внутри и 0/180 снаружи сначала, позднее 35 изменений вне области | Причинность не доказана; screenshot/порядок тиков могут быть confounding | Логировать Cast→…→target, контроли без горючего/каста, с/без screenshot, одинаковый tick schedule; 495.37/500/505.37 см и граница требуют проверки |
| R2 показывает 375.06 K Gas (1 1 Q) против 358.65 K Liquid (1 Q 1 Q), после заморозки 342.24 K; Fehu/Raidho 342.24 vs 335.67 | Разные порядок/фаза/время/резонанс; исправления B/C могут законно менять числа | Сохранять старые числа, объяснять новые, отделять резонанс/группировку/порядок/начальную фазу/время; не подгонять эффекты под R2 |
| R2: 1936 Preview и наличие 44 рун | Preview/парсер/диспетчер не равны физическому касту | Разделять Preview/debug/real input; 5 одиночных + 25 пар ×3 + 12 троек через реальный контроллер; 1936 Preview не заявлять как 1936 физических кастов |
| SPH: source-only 77/77 и озеро/профиль жидкости | Packaged R2 SPH stepping OFF; визуальная вода не равна solver | Source-only PASS ≠ runtime; озеро/профиль не доказательство SPH; CPU reference ≠ GPU runtime |
| SMS RD1–RD3: отчёты и PASS-подобные формулировки | RD1/RD2 `BLOCKED_REVIEW`; RD3/remediation `REVIEW_PENDING`; RD3 final K расходился на 58%; fracture objectivity FAIL; 2D crack crossing BLOCKED | Не наследовать PASS; не импортировать AT2/PD solver; стенд test-only feature flag OFF; потеря опоры ≠ fracture acceptance |
| WMS CommitCut «распределяет историю Cast/Contact/Cooling» | Scoped TT5 Copper, 29 поколений, 2×10 циклов — не полный баланс разрушения | История источников тепла ≠ механическая энергия разреза и ≠ полная энергия; dust/выбросы и MechWork учитывать отдельно; не приписывать исчезнувшей пыли сохранённую массу |
| WorldFirstMotion: RESULT=12, 35 ошибок; R=10/100 → 1700.028137; встречный дэш оставляет 1200 см/с | Исторический провал; причина может быть в harness lifecycle или production | Не считать финальным вердиктом; диагностировать потребление pending launch, HasValidData/ShouldSkipUpdate/HandlePendingLaunch; не обходить protected-доступ; +1200/+600/0.3 s — экспериментальные параметры, не канон |
| Стамина/парирование/кулдауны/лимиты движения в рекомендациях RD-3 | Решение владельца 19.12.2026 (WORLD-FIRST-1/2) | Не внедрять без отдельного решения; бесконечные воздушные прыжки, резонансный V-дэш и статический double-Shift дэш; без скрытого speed cap |
| ARS/SAR/WGS/WMS/SPH в отчётах выглядят «подключёнными» | Границы полномочий: SAR observe-only, ARS не истина, WGS test-only, WMS experimental OFF, SPH stepping OFF | Статус интеграции, наличие кода, проверка и активация — отдельные измерения; не выводить одно из другого |
| R2 provenance `UNKNOWN` vs ожидание «SHA из HEAD» | Связь exe↔source SHA не доказана прямыми хешами/логами | R2 provenance остаётся UNKNOWN; R3 A требует встроить/связать build provenance и проверять без Editor |
| WMS moving lifecycle `VERIFIED_SCOPED` vs общее сохранение | Один медный TT5 в контролируемой автоматизации; cold restore/повреждённые сохранения отдельно | Отдельные вердикты: scoped copper, cold-process reload, corrupted save, universal world; не объединять в общий PASS |

## Как читать

- Каждая запись в БД имеет `path`, `rev`, `section`/строки, `proof`, `trust` и вычисленную `validity`; фильтруйте `query.py --evidence` и `--include-stale`.
- `OWNER-*` — решения владельца; `CONTRACT-*`/`RULE-*` — контракты/предложения; `DEF-*`/`risk:*` — дефекты и исторические находки; `RD*`/`local/*` — исследовательские материалы, не production.
- `PASS_SCOPED`/`PASS_RUNTIME`/`PASS_EDITOR`/`PASS_SOURCE_ONLY`/`PASS_REFERENCE_ONLY` не взаимозаменяемы; `NOT_RUN`/`BLOCKED`/`UNKNOWN` сохраняются явно.
- Семантическая несовместимость двух разных ID автоматическим детектором не ловится — только сравнение provenance и ручной разбор.

<!-- KB2:BEGIN -->
## KB2 · конфликты IMP2 (классификация аудита)

Всего 7 конфликтов, 0 разрешено автоматически, 7 открыто; обе стороны сохранены в `knowledge/imp2-import.json` и таблице `conflicts`. Классификация: architectural / version-related / baseline-related / evidence-insufficient.

| ID | Класс | Предмет | Версия A | Версия B | Объяснение/решение |
|---|---|---|---|---|---|
| `imp2-conflict:baseline-applicability` | baseline-related | Pinned 0c4a83f4 IMP2 evidence vs current 877a84ad runtime claims | IMP2 evidence is valid only for pinned 0c4a83f4; current 877a84ad local reports are USER_REPORTED and not a re-run of IMP2. | IMP2 evidence is valid only for pinned 0c4a83f4; current 877a84ad local reports are USER_REPORTED and not a re-run of IMP2. | Pinned 0c4a83f4 evidence is not current 877a84ad runtime evidence. |
| `imp2-conflict:conductivity-legacy-vs-canon` | architectural | LegacyDoubleMultiplier vs CanonLinearFromBaseline conductivity | Both formulas exist; canonical choice/migration is owner decision D-2; default remains Legacy. | Both formulas exist; canonical choice/migration is owner decision D-2; default remains Legacy. | Model/migration policy D-2 remains open; default Legacy unchanged. |
| `imp2-conflict:unverified-outer-sha` | version-related | Unverified outer envelope SHA mismatch vs recovered canonical envelope | Archive contains UNVERIFIED zip mismatches for 01A/02A plus recovered exact sender hashes in STATE.tsv; only verified exact envelopes are canonical. | Archive contains UNVERIFIED zip mismatches for 01A/02A plus recovered exact sender hashes in STATE.tsv; only verified exact envelopes are canonical. | UNVERIFIED zips differ in packaging/docs; quarantine remains until exact envelope proof. |
| `imp2-conflict:step-invariance` | architectural | Claim that equal total request implies equal physical commit outcome vs measured step-size dependence | One-shot -1000 J refused, 100x -10 J commits 10 times; step-size invariance is not an invariant; policy open. | One-shot -1000 J refused, 100x -10 J commits 10 times; step-size invariance is not an invariant; policy open. | Measured step-size dependence conflicts with claimed invariant; policy REQ-4 open. |
| `imp2-conflict:old-c6-test` | version-related | Old C6 test encodes 266-scope aliasing (15/16 canon) vs new fail-closed semantics (16/16 with one-scope equivalent) | Old test retained as historical evidence; equivalent one-scope passes under new fail-closed contract. | Old test retained as historical evidence; equivalent one-scope passes under new fail-closed contract. | Old C6 test encodes pre-04B scope-aliasing semantics; keep both/update by REQ-7. |
| `imp2-conflict:rewalk-vs-cursor` | architectural | Rewalk P0 fix (0/5000 lost bits, +698/5000 repeats) vs unimplemented per-edge bit cursor | Both trade-offs documented; production bound stays OFF pending owner decision. | Both trade-offs documented; production bound stays OFF pending owner decision. | Rewalk vs per-edge cursor trade-off; owner decision 04C#1 open. |
| `imp2-conflict:one-shot-vs-two-phase` | architectural | Legacy one-shot receipt commits before effect vs new reserve->finalize two-phase API | Old one-shot path still reproduces P0-1 on replay; new API is opt-in and durable adapter wiring blocked on A. | Old one-shot path still reproduces P0-1 on replay; new API is opt-in and durable adapter wiring blocked on A. | Legacy one-shot remains non-durable; reserve/finalize path is opt-in tagged API. |

Дополнительно: UNVERIFIED 01A — более ранний envelope (другой commit/отчёт/патч), 02A — отличие только REPORT.md/SHA256SUMS; оба CRC-valid внутри, но outer SHA mismatch и остаются QUARANTINED/UNKNOWN. 03B LIMITATIONS.md отсутствует.
<!-- KB2:END -->
<!-- KB2:END -->
<!-- KB2:END -->


<!-- KB3-CE1:BEGIN -->
## KB3 / CE1 — конфликты области доказательств (3 новых, все open; всего в БД 10)

| ID | Суть | Левая сторона | Правая сторона | Как читать |
|---|---|---|---|---|
| `ce1-conflict:editor-vs-client-pass-scope` | editor-vs-client-pass-scope | CE1 summary says 227/227 editor and 39 verified cases | client.json contains 37/39 initial passes; Full-Win60 and Full-WinSupport failed then passed on corrected reruns | Both facts true in different scopes: 227 GameEditor automation tests vs 39 runtime attempts with two documented fixture failures and passing reruns. |
| `ce1-conflict:save-latency-scope` | save-latency-scope | Claim: world save latency reduced 82.57 -> 15.02 ms on game thread | 15.0243 ms is async capture only; full save window max 35.357 ms and background worker/serialize/poll 49-206 ms are separate; baseline includes write | Do not present 15.02 ms as total full-save duration or FPS guarantee; compare same scope/flags/version. |
| `ce1-conflict:wms-1m-scope` | wms-1m-scope | Claim: WMS one million records and restore verified | CE1 evidence is a standalone exact-dedup receipt index (1M monotonic keys) with full readback; not 1M full game saves and not durable physical transaction journal | Keep WMS 1M claim scoped to derived receipt index; full game save scale and durable physical journal remain NOT_RUN/BLOCKED. |

- 7 конфликтов KB2 сохранены без удаления и остаются open.
- Отдельно: `ce1-result` использует `reported_status=VERIFIED_IN_ENGINE` (отчёт CE1), тогда как KB3 независимо подтвердил только артефакты/хеши/пересчёт CSV; `audit_status=ARTIFACT_AUDIT_CONFIRMED; independent rerun NOT_RUN` — это не конфликт, а разделение уровней доказательства.
<!-- KB3-CE1:END -->
