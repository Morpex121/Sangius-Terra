# OWNER-DECISIONS-RU — решения владельца по IMP2/KB2

Всего записей: **39**; статусы: BLOCKED=4, FIXED_CANDIDATE_OWNER_CONFIRM=1, OPEN=31, OPEN_CONFIRMATION=2, POLICY_PROPOSED=1.
Ни одно решение здесь не принято агентом и не применено в production. Для каждой записи указан первичный источник (путь/строка/SHA256), варианты, последствия и рекомендация только при наличии evidence.

## D-2 — Каноническая модель проводимости и политика миграции [OPEN]
Aliases: R-05
- **Суть:** Выбрать LegacyDoubleMultiplier (EC*(1-Ox)) или CanonLinearFromBaseline (EC*(1-0.1*Ox)) и политику миграции существующих сохранений; текущий default остаётся Legacy.
- **Источник:** `research/terralab-convergence-implementation-2/OWNER-DECISIONS.md`:29 (sha256 `f2ac99d37ea81463e1acdfba31d5c456b2b02e89c727b1bc38d0356f79dc4d7d`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04B/OWNER-DECISIONS.md`:5 (sha256 `483cee2f1dfde231569caeeb5e27a33a7b903582ee1f59b1ecf8a5268fdc9bdd`)
- **Варианты:**
  - Оставить Legacy default и отложить переключение — pro: Нулевой риск изменения существующих сохранений; текущие 0/36 diffs и legacy тесты проходят. con: Каноническая модель не выбрана; миграция остаётся opt-in/анализом.
  - CanonLinearFromBaseline с явной миграцией по сохранённому baseline EC — pro: Устраняет разрыв/скачок при наличии baseline; есть CanonRoundTripStable и fail-closed анализ. con: Нужно хранить/получать original baseline (открытый new-04); меняется поведение существующих сохранений; требуется owner-approved save corpus.
  - Другая явная политика (например, отдельная версия контракта) — pro: Можно разделить legacy/canonical по версии. con: Нет доказательств/реализации в IMP2; потребует нового дизайна и тестов.
- **Зависимости:** new-04 (baseline EC source); save format / migration fixtures; R-05 measurements (stored 55.1, legacy 27.55, canon 52.345); REQ-8 UE/Windows gates
- **Последствия:** Влияет на физику материалов, сохранения и сравнение с legacy; при неверной миграции возможен скачок проводимости.
- **Обратимость:** Средняя: код переключается опцией/макросом, но сохранения с новой моделью обратно неоднозначны.
- **Можно отложить:** Да: default Legacy и миграция не активированы; можно отложить до сбора save corpus.
- **Рекомендация (не решение):** Evidence поддерживает сохранение default Legacy до решения new-04 и проверки на реальных сохранениях; Canon-путь оставить opt-in с fail-closed миграцией. Решение — владельца.

## D-6 — Политика NaN/скрытого состояния [OPEN]
- **Суть:** Определить поведение для IsHidden/NaN pre-existing state; legacy magical/electrical ведут себя по-разному, canon fail-closed только в candidate.
- **Источник:** `research/terralab-convergence-implementation-2/OWNER-DECISIONS.md`:30 (sha256 `f2ac99d37ea81463e1acdfba31d5c456b2b02e89c727b1bc38d0356f79dc4d7d`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04B/OWNER-DECISIONS.md`:6 (sha256 `483cee2f1dfde231569caeeb5e27a33a7b903582ee1f59b1ecf8a5268fdc9bdd`)
- **Варианты:**
  - Сохранить текущее legacy поведение и не менять контракт — pro: Совместимость сохранений и тестов; D-6 не блокирует текущий default. con: Разное поведение magical/electrical NaN остаётся; комментарий/поведение требуют явной документации.
  - Ввести единый fail-closed контракт для не-finite/IsHidden — pro: Предсказуемость и защита от NaN-загрязнения. con: Меняет legacy-семантику и может сломать сохранения/тесты; нужны данные о реальных случаях.
- **Зависимости:** D-2/conductivity policy; save/legacy compatibility corpus; RV-10 comment fix (already candidate)
- **Последствия:** Меняет обработку краевых состояний материалов и телеметрии; не влияет на D-2 автоматически.
- **Обратимость:** Средняя: поведение можно gate-нуть по модели/версии, но legacy save semantics чувствительны.
- **Можно отложить:** Да: текущий default не меняется; можно ждать аудита реальных сохранений.
- **Рекомендация (не решение):** До появления корпуса реальных NaN/IsHidden случаев безопасно оставить legacy default и зафиксировать различие; единый fail-closed требует owner decision.

## R-07 — Куда девается тепло отказанной реакции [OPEN]
- **Суть:** При отказе пары состояние не меняется, AppliedA=AppliedB=0, отказанное тепло не release/carry/debt; выбрать drop/carry/debt.
- **Источник:** `research/terralab-convergence-implementation-2/OWNER-DECISIONS.md`:31 (sha256 `f2ac99d37ea81463e1acdfba31d5c456b2b02e89c727b1bc38d0356f79dc4d7d`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04B/OWNER-DECISIONS.md`:7 (sha256 `483cee2f1dfde231569caeeb5e27a33a7b903582ee1f59b1ecf8a5268fdc9bdd`)
- **Варианты:**
  - Оставить drop (refusal does not release/carry) — pro: Соответствует текущему 04B и fail-closed физике; нет скрытого изменения энергии. con: Поведение отказа может быть неочевидно для геймплея/энергобаланса; нужна явная документация.
  - Carry/debt с последующим применением — pro: Сохраняет запрос пользователя/энергию. con: Меняет ledger/поля и требует новых инвариантов, схемы, cross-owner интеграции; реализации нет.
- **Зависимости:** physical invariant ledger; B MaterialHeatDebitContract; C admission/step policy REQ-4; save/telemetry format
- **Последствия:** Влияет на энергетический баланс и поведение refusal; несовместимо с текущими тестами без миграции.
- **Обратимость:** Низкая для carry/debt (новые поля/семантика), высокая для сохранения drop.
- **Можно отложить:** Да: drop уже текущее поведение и кандидат не активирован; можно отложить.
- **Рекомендация (не решение):** Evidence не показывает потерю инварианта при drop; рекомендация — сохранить drop до появления требований на carry/debt и отдельного ledger-дизайна.

## R-09 — Отдельный контракт магической проводимости [OPEN]
- **Суть:** Оставить отдельный коэффициент 0.5*Ox (MagicalConductivityContract) или унифицировать с электрической проводимостью.
- **Источник:** `research/terralab-convergence-implementation-2/OWNER-DECISIONS.md`:32 (sha256 `f2ac99d37ea81463e1acdfba31d5c456b2b02e89c727b1bc38d0356f79dc4d7d`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04B/OWNER-DECISIONS.md`:8 (sha256 `483cee2f1dfde231569caeeb5e27a33a7b903582ee1f59b1ecf8a5268fdc9bdd`)
- **Варианты:**
  - Оставить отдельный контракт — pro: Не смешивает магическую и электрическую семантику; 18/18 и legacy тесты; есть отдельный namespace. con: Две модели проводимости нужно документировать/согласовывать.
  - Унифицировать — pro: Единая формула/меньше сущностей. con: Меняет игровую физику/баланс; нет доказательств желаемого поведения; сломает legacy oracle.
- **Зависимости:** D-2 conductivity model; rune/field gameplay semantics; save compatibility
- **Последствия:** Меняет магическую физику/баланс; не следует менять без дизайнерского решения.
- **Обратимость:** Низкая: унификация меняет сохранения/баланс; оставить отдельно обратимо.
- **Можно отложить:** Да: отдельный контракт уже отделён и не активирован.
- **Рекомендация (не решение):** Evidence (независимость 0.5*base vs electrical at Ox=0.5) поддерживает оставить R-09 отдельным до явного дизайнерского решения.

## new-01 — Владение физическим commit ledger и durability journal [OPEN_CONFIRMATION]
Aliases: ownership split
- **Суть:** Подтвердить границу: B владеет physical validate/commit atomicity, A — durability/receipt; FAtomicLedger производный и не второй authority.
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-01B/OWNER-DECISIONS.md`:9 (sha256 `98b9fe57f6a45d20e1289eece1192b4b4a04fe377da6074b573205a43907ecce`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04B/OWNER-DECISIONS.md`:None (sha256 `483cee2f1dfde231569caeeb5e27a33a7b903582ee1f59b1ecf8a5268fdc9bdd`)
- **Варианты:**
  - Подтвердить разделение B ledger / A journal — pro: Нет второго authority; seam IDurableReceiptAdapter явно разделяет зоны. con: Требует wiring MEANING/REQ-1 и согласования API.
  - Объединить в одном компоненте — pro: Меньше seam-ов. con: Нарушает владение A/B и создаёт второй authority; нет реализации.
- **Зависимости:** REQ-1 durable adapter; WMS/FWsEventLog integration; cross-owner A/B/C
- **Последствия:** Определяет архитектуру durability и границы ответственности.
- **Обратимость:** Средняя: контракт можно зафиксировать, не меняя legacy default сразу.
- **Можно отложить:** Да, но блокирует durable end-to-end интеграцию.
- **Рекомендация (не решение):** В IMP2 контракт уже предложен и код B следует ему; рекомендация — подтвердить разделение и реализовать REQ-1, не активируя production до Windows/UE проверки.

## new-02 — Внедрение FTxnKey в реальные untagged call-sites [OPEN]
Aliases: RV-03, REQ-2
- **Суть:** Включить ключи запросов в RuneFieldSI.h:17, MaterialContactReactions.cpp:327, RunePhysicsWorldSubsystem.cpp:615; текущие untagged вызовы не имеют duplicate/revision guard.
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-03A/OWNER-DECISIONS.md`:8 (sha256 `a71879697d4bd18115fb3d73834722200d36a10afdc525a1483ef579fed08129`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04B/REQUIRED-FIXES.md`:26 (sha256 `f73e628d250b7406a07890004acd88e1bb86393c12bef1a9236e378963ea8e39`)
- **Варианты:**
  - Внедрить FTxnKey во все три call-site с тестами — pro: Закрывает дубли/повторные эффекты на реальных вызовах; согласуется с B API. con: Cross-owner изменения вне зоны B; нужны UE/Windows сборка и регрессии производительности.
  - Оставить untagged, но явно задокументировать ограничение — pro: Минимальный риск изменений сейчас. con: Дубли/повторные эффекты остаются возможны; нельзя заявлять durable idempotency для этих вызовов.
- **Зависимости:** B two-phase API; A durable journal; P1-2/Conflict behavior; UE/Windows tests REQ-8
- **Последствия:** Влияет на корректность физических транзакций и производительность hot-path.
- **Обратимость:** Средняя: call-site изменения можно откатить, но формат ключей/поведение сохранить сложно.
- **Можно отложить:** Да: текущие untagged default не меняются; блокирует durable claims.
- **Рекомендация (не решение):** Evidence (03A P1-2) показывает отсутствие guard; рекомендация — внедрить ключи после подтверждения API B и проверить UE/Windows; до этого явно запрещать durable claims для untagged.

## new-03 — Политика насыщения ledger [OPEN]
- **Суть:** Ledger сейчас fail-closed при заполнении таблицы; решить, нужны ли compaction/eviction/увеличение cap.
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-01B/OWNER-DECISIONS.md`:11 (sha256 `98b9fe57f6a45d20e1289eece1192b4b4a04fe377da6074b573205a43907ecce`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04B/OWNER-DECISIONS.md`:19 (sha256 `483cee2f1dfde231569caeeb5e27a33a7b903582ee1f59b1ecf8a5268fdc9bdd`)
- **Варианты:**
  - Оставить fail-closed — pro: Нет скрытой потери/перезаписи; тесты saturation проходят (256 committed/refused). con: Длительная симуляция >cap может получать отказы; нужен caller policy.
  - Добавить eviction/compaction — pro: Больше устойчивость к длинным сессиям. con: Риск потерять receipt/нарушить exactly-once; нет реализации/доказательств эквивалентности.
- **Зависимости:** FAtomicLedger capacity 256; A journal (authoritative); new-02 FTxnKey; backpressure policy 02A#4
- **Последствия:** Влияет на обработку длинных сессий и доверие к dedup.
- **Обратимость:** Низкая: eviction семантически опасен; fail-closed легко сохранить.
- **Можно отложить:** Да: fail-closed безопасен по умолчанию.
- **Рекомендация (не решение):** До нагрузочных доказательств эквивалентности рекомендация — сохранить fail-closed и явно обрабатывать отказ вызывающим; новый механизм требует отдельного дизайна.

## new-04 — Источник baseline EC для миграции legacy→canon [OPEN]
- **Суть:** Где хранится/откуда берётся исходный EC для миграции; без известного baseline миграция отказывает (no hidden jump).
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-02B/OWNER-DECISIONS.md`:12 (sha256 `46924fb059361a0921b51bec65020bceb384f7e45a7e5b59683a47db20098826`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04B/OWNER-DECISIONS.md`:19 (sha256 `483cee2f1dfde231569caeeb5e27a33a7b903582ee1f59b1ecf8a5268fdc9bdd`)
- **Варианты:**
  - Хранить baseline EC в save-записи/версии — pro: Позволяет точную воспроизводимую миграцию. con: Требует изменения save schema и миграции существующих файлов.
  - Не мигрировать без явного baseline (fail-closed) — pro: Не создаёт скрытого скачка; текущий код уже так делает. con: Старые сохранения без baseline не мигрируют автоматически.
- **Зависимости:** D-2; save format/versioning; MaterialConductivityContract; migration fixtures
- **Последствия:** Блокирует D-2 каноническую миграцию; влияет на старые сохранения.
- **Обратимость:** Средняя: выбор формата сохранения трудно откатить после релиза.
- **Можно отложить:** Да: default Legacy не требует миграции.
- **Рекомендация (не решение):** Рекомендация — не выполнять миграцию без baseline; хранить baseline в новой версии save только после решения D-2 и тестов реальных сохранений.

## RV-01 — Подтверждение формы two-phase API B [OPEN_CONFIRMATION]
Aliases: P0-1
- **Суть:** B исправил receipt-before-effect через ReserveAtomic/ReservePairAtomic→Pending→FinalizeApplied/AbortReserved; владельцу подтвердить API shape.
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04B/OWNER-DECISIONS.md`:9 (sha256 `483cee2f1dfde231569caeeb5e27a33a7b903582ee1f59b1ecf8a5268fdc9bdd`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04B/REQUIRED-FIXES.md`:4 (sha256 `f73e628d250b7406a07890004acd88e1bb86393c12bef1a9236e378963ea8e39`)
- **Варианты:**
  - Принять two-phase API — pro: Устраняет P0-1 для tagged path; 19/19 тестов, crash-сценарии покрыты; legacy one-shot остаётся явным. con: Увеличивает API surface и требует caller discipline Finalize/Abort; UE/Windows ещё не проверены.
  - Искать альтернативу (effect-before-receipt) — pro: Меньше шагов. con: Риск двойного эффекта/реконсиляции; IMP2 evidence показывает, что текущий seam решает ordering.
- **Зависимости:** REQ-1 durable adapter; new-02 FTxnKey call-sites; legacy one-shot compatibility; REQ-8
- **Последствия:** Определяет API физических транзакций и durable ordering.
- **Обратимость:** Средняя: новое API additive, старый путь сохранён, но caller-код меняется.
- **Можно отложить:** Да: default Legacy и untagged путь не затронуты; tagged integration может ждать.
- **Рекомендация (не решение):** Evidence 04B (Pending replay, abort, third replay, 19/19) поддерживает принять API shape после интеграционных тестов и проверки стоимости мьютекса.

## RV-02 — Cross-restart durable adapter B→A [BLOCKED]
Aliases: P0-2, REQ-1
- **Суть:** Провязать IDurableReceiptAdapter к durable journal A с точным receipt/reconciliation on load; без адаптера CheckDurableBeforeCommit fail-closed.
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04B/REQUIRED-FIXES.md`:25 (sha256 `f73e628d250b7406a07890004acd88e1bb86393c12bef1a9236e378963ea8e39`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-03A/OWNER-DECISIONS.md`:7 (sha256 `a71879697d4bd18115fb3d73834722200d36a10afdc525a1483ef579fed08129`)
- **Варианты:**
  - Реализовать адаптер к A journal — pro: Закрывает cross-restart idempotency и P0-2; не создаёт второй journal. con: Cross-owner интеграция; нужны Windows/UE тесты save/restart/crash.
  - Явно ограничить ledger in-process only — pro: Простая честная граница. con: Нельзя заявлять cross-restart idempotency; P0-2 остаётся ограничением.
- **Зависимости:** A FWsEventLog/journal; B CheckDurableBeforeCommit seam; WMS save/restart semantics; REQ-5 stale body reconciliation
- **Последствия:** Ключевой блокер durable физических транзакций.
- **Обратимость:** Средняя: адаптер additive; после включения миграция receipts требует тестов.
- **Можно отложить:** Да: fail-closed уже безопасен; можно отложить, но production claim блокируется.
- **Рекомендация (не решение):** Evidence: без адаптера система отказывает fail-closed. Рекомендация — реализовать адаптер до любого cross-restart claim и проверить crash/replay на Windows/UE.

## RV-04 — Стоимость и приемлемость recursive mutex B [FIXED_CANDIDATE_OWNER_CONFIRM]
- **Суть:** B добавил recursive mutex (TSan 0 warnings); владельцу подтвердить стоимость блокировки на game thread.
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04B/OWNER-DECISIONS.md`:12 (sha256 `483cee2f1dfde231569caeeb5e27a33a7b903582ee1f59b1ecf8a5268fdc9bdd`)
- **Варианты:**
  - Принять mutex — pro: TSan 0 warnings; простая корректность. con: Возможная стоимость на hot-path / single-thread контракт не выбран.
  - Single-thread contract или atomic — pro: Меньше lock contention. con: Требует другого дизайна и доказательств thread-safety.
- **Зависимости:** REQ-8 performance/UE tests; new-02 call-sites; 04B ledger API
- **Последствия:** Влияет на производительность физических контактов.
- **Обратимость:** Высокая: замена примитива локальна, но контракт меняется.
- **Можно отложить:** Да: код уже в кандидате и не активирован.
- **Рекомендация (не решение):** Evidence TSan clean поддерживает текущий mutex; рекомендация — измерить на UE hot-path до включения; решение владельца.

## REQ-3 — Канонические счётчики телеметрии отказов [OPEN]
Aliases: P2-2, RV-08
- **Суть:** Выбрать RefusedEvents vs RefusedPairEvents и per-side поля; сейчас двойные счётчики и RefusedRequestJ дублирует RefusedRequestAJ.
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04B/REQUIRED-FIXES.md`:27 (sha256 `f73e628d250b7406a07890004acd88e1bb86393c12bef1a9236e378963ea8e39`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-03A/OWNER-DECISIONS.md`:13 (sha256 `a71879697d4bd18115fb3d73834722200d36a10afdc525a1483ef579fed08129`)
- **Варианты:**
  - Один канонический RefusedEvents + per-side breakdown — pro: Устраняет двойной учёт; проще телеметрия. con: Меняет имена полей/дашборды; нужны тесты.
  - Оставить оба, но явно определить семантику и не суммировать — pro: Совместимость имён. con: Риск ошибок интерпретации и дублирования.
- **Зависимости:** telemetry schema; 04B contract; UE profiling; P0/P1 refusal tests
- **Последствия:** Влияет на наблюдаемость и диагностику, не на физику.
- **Обратимость:** Высокая: поля телеметрии легко переименовать/агрегировать.
- **Можно отложить:** Да: не блокирует функциональность.
- **Рекомендация (не решение):** Evidence: двойной счётчик — telemetry-only P2. Рекомендация — один канонический счётчик с per-side полями; можно отложить до интеграции.

## REQ-4 — Политика step-invariance / накопления отказа [OPEN]
Aliases: P1-1, RV-05
- **Суть:** Равный суммарный запрос может дать разный исход при разбиении: -1000 J Refused, 100×-10 J commits 10 раз, U=0. Решить: принять ограничение или ввести accumulation/debt.
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04B/REQUIRED-FIXES.md`:28 (sha256 `f73e628d250b7406a07890004acd88e1bb86393c12bef1a9236e378963ea8e39`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-03A/OWNER-DECISIONS.md`:10 (sha256 `a71879697d4bd18115fb3d73834722200d36a10afdc525a1483ef579fed08129`)
- **Варианты:**
  - Принять как документированное ограничение — pro: Не меняет физику/API; тесты честно переименованы; low risk. con: Поведение зависит от размера шага; может быть неожиданно для геймплея.
  - Ввести accumulation/debt для split requests — pro: Больше consistency между шагами. con: Меняет физическую семантику/ledger и справедливость C; нет реализации/доказательств.
- **Зависимости:** C admission/step scheduler; B CanExchange/CommitPairAtomic; R-07 refusal ownership; REQ-8
- **Последствия:** Влияет на физические исходы и fairness; нельзя менять скрыто.
- **Обратимость:** Средняя: policy можно gate-нуть, но прошлые результаты/сохранения зависят.
- **Можно отложить:** Да: текущее поведение документировано и не активировано как invariant.
- **Рекомендация (не решение):** Evidence показывает отсутствие инварианта; рекомендация — не называть его инвариантом и решить вместе с C fairness/accumulation после моделирования.

## REQ-5 — Реконсиляция stale body после Duplicate/restore [OPEN]
Aliases: RV-06, P2-5
- **Суть:** После Duplicate/восстановления сохранения тело может быть stale при ledger=applied; нужна durable reconciliation (A).
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04B/REQUIRED-FIXES.md`:29 (sha256 `f73e628d250b7406a07890004acd88e1bb86393c12bef1a9236e378963ea8e39`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04B/OWNER-DECISIONS.md`:14 (sha256 `483cee2f1dfde231569caeeb5e27a33a7b903582ee1f59b1ecf8a5268fdc9bdd`)
- **Варианты:**
  - Реконсиляция через durable journal/replay — pro: Сохраняет exactly-once при restore; согласуется с A authority. con: Требует A/B интеграции и тестов save/crash.
  - Явно документировать ограничение — pro: Просто и честно. con: Восстановленные тела могут расходиться с ledger.
- **Зависимости:** REQ-1 durable adapter; WMS save/restore; REQ-5 replay test; REQ-8
- **Последствия:** Влияет на корректность после restore.
- **Обратимость:** Средняя: reconciliation логика additive, но требует тестов.
- **Можно отложить:** Да: не блокирует standalone; блокирует production restore claim.
- **Рекомендация (не решение):** Evidence P2-5 partial; рекомендация — реализовать реконсиляцию через журнал после REQ-1 и проверить crash/restore.

## REQ-6 — Судьба legacy one-shot API (durability claim) [OPEN]
Aliases: one-shot
- **Суть:** CommitPairAtomic/CommitAtomic one-shot API коммитит receipt сразу и остаётся non-durable; решить: документировать/удалить дублирующий путь при включении cap.
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04B/REQUIRED-FIXES.md`:30 (sha256 `f73e628d250b7406a07890004acd88e1bb86393c12bef1a9236e378963ea8e39`)
- **Варианты:**
  - Документировать как untagged/non-durable и запретить durable claims — pro: Совместимость существующих вызовов; честная граница. con: Старые вызовы остаются без защиты.
  - Удалить/заменить на two-phase во всех вызовах — pro: Единый durable путь. con: Ломает legacy callers и тесты; нужно мигрировать все call-sites.
- **Зависимости:** new-02 call-sites; REQ-1 adapter; C admission/cap; save compatibility
- **Последствия:** Определяет, можно ли включать cap/bound без двойного пути.
- **Обратимость:** Средняя: удаление API ломает совместимость; документирование обратимо.
- **Можно отложить:** Да: legacy default сейчас не требует изменений.
- **Рекомендация (не решение):** Evidence: one-shot воспроизводит P0-1 при replay. Рекомендация — сохранить с явным non-durable статусом до миграции call-sites; удаление только после тестов.

## REQ-7 — Старый C6 тест scope-aliasing [OPEN]
- **Суть:** driver_imp201b C6_bounded_ledger_fails_closed ожидает 266 различных scope (15/16) и конфликтует с fail-closed scope semantics 04B; решить: обновить или хранить оба.
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04B/REQUIRED-FIXES.md`:31 (sha256 `f73e628d250b7406a07890004acd88e1bb86393c12bef1a9236e378963ea8e39`)
- **Варианты:**
  - Обновить C6 на один scope — pro: Тест соответствует fail-closed семантике; 16/16. con: Теряется исторический сигнал старого поведения.
  - Хранить оба теста явно (legacy alias vs fail-closed) — pro: История и новое поведение разделены; прозрачно. con: Нужно поддерживать два имени/ожидания.
- **Зависимости:** 04B scope fail-closed; legacy tests; evidence archive; REQ-8
- **Последствия:** Влияет на CI-сигнал, не на production.
- **Обратимость:** Высокая: тест-файл легко вернуть/переименовать.
- **Можно отложить:** Да: не блокирует standalone.
- **Рекомендация (не решение):** Evidence: одно-scope эквивалент PASS; рекомендация — хранить оба с явными именами или обновить C6 с записью в отчёте; решение владельца/owner B.

## REQ-8 — UE/UHT/Chaos/GPU/Windows проверка call-sites [BLOCKED]
- **Суть:** Реальные UE/UHT/Win64 сборка, Chaos, GPU/D3D12/RTX3060, NTFS/runtime, packaged/manual/soak не выполнялись; без них нельзя подтверждать engine/runtime интеграцию.
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04B/REQUIRED-FIXES.md`:32 (sha256 `f73e628d250b7406a07890004acd88e1bb86393c12bef1a9236e378963ea8e39`)
- **Источник:** `research/terralab-convergence-implementation-2/LIMITATIONS.md`:3 (sha256 `353ffc419145ece49352ffe3c8f7a4ee36e2914f9ed461b1b10e4aadbc82d5f2`)
- **Варианты:**
  - Выполнить полный Win64/UE/GPU/Chaos/soak gate перед merge — pro: Единственный путь к ENGINE_INTEGRATED/UE_RUNTIME_VERIFIED/GPU_VERIFIED. con: Требует Windows/UE/GPU и времени; много блокеров.
  - Ограничиться standalone и оставить статусы PARTIAL/NOT_RUN — pro: Честно и доступно в Linux sandbox. con: Нельзя включать в игру/заявлять production готовность.
- **Зависимости:** Windows/UE GPU environment; all A/B/C candidates; WMS save/restart tests; source baseline reconciliation
- **Последствия:** Блокирует любую production активацию; статусы должны остаться NOT_RUN до evidence.
- **Обратимость:** Высокая: можно выполнять поэтапно и откатывать неподтверждённые изменения.
- **Можно отложить:** Да, но production заблокирован.
- **Рекомендация (не решение):** Evidence отсутствует; рекомендация — не повышать статусы и выполнить gates в порядке CODEX-HANDOFF до включения.

## F4 — Streaming rebuild или политика RebuildMaxRecords [OPEN]
Aliases: 03C-F4
- **Суть:** RebuildFromRecords остаётся O(N): 200k → +48896 KiB; добавлен opt-in RebuildMaxRecords fail-closed до аллокации. Решить: streaming rebuild или принять cap-политику.
- **Источник:** `research/terralab-convergence-implementation-2/REQUIRED-FIXES.md`:9 (sha256 `23b840b559da18f1ac07db2c640204e1d05ce6adf300ca7835a364be3e03da88`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04A/OWNER-DECISIONS.md`:8 (sha256 `cfcaf281eaee389b17d45950725397a56a5e2e75e75686c3b738c2c46b216dcf`)
- **Варианты:**
  - Streaming rebuild (внешний merge с бюджетом CompactBufferBytes) — pro: Ограниченная память для больших журналов; устраняет O(N) пик. con: Сложнее код/диск/время; нет реализации/тестов; нужно доказать эквивалентность.
  - Принять RebuildMaxRecords как явную политику (0 = без лимита) — pro: Fail-closed до аллокации; уже реализовано и проверено cap100/N=200. con: При cap отказ восстановления; при 0 остаётся O(N) риск памяти/1M.
- **Зависимости:** F11 1M/scale measurement; CompactBufferBytes policy; disk/RAM budget; Windows/UE tests
- **Последствия:** Влияет на восстановление после потери индекса и memory safety.
- **Обратимость:** Средняя: cap опционален; streaming потребует нового кода/тестов.
- **Можно отложить:** Да: default 0 сохраняет старое поведение; production policy не утверждена.
- **Рекомендация (не решение):** Evidence: 200k +48896 KiB, cap fail-closed работает. Рекомендация — временно задокументировать cap и собрать VmHWM/cgroup на реалистичном объёме до выбора streaming.

## F6 — Логический учёт bytes vs RSS-лимит [OPEN]
- **Суть:** Очередь ограничена по логическим bytes (Key+Digest+EventId+sizeof), но это не RSS-лимит; решить, достаточно ли документации или нужен enforcement RSS.
- **Источник:** `research/terralab-convergence-implementation-2/REQUIRED-FIXES.md`:14 (sha256 `23b840b559da18f1ac07db2c640204e1d05ce6adf300ca7835a364be3e03da88`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-02A/CONTRACTS.md`:None (sha256 `443be8f7ab1d99b2fa81240a4ec58d5e9f2849f8ebffe4979ee8e23aba6aa122`)
- **Варианты:**
  - Оставить логический учёт и явно документировать — pro: Детерминированный и дешёвый лимит; тесты queue_bounded_bytes проходят. con: Реальный RSS/allocator overhead может превышать оценку.
  - Ввести измеряемый RSS/allocator лимит — pro: Более точная защита памяти. con: Платформозависимо, сложно и дорого на hot-path; нет реализации.
- **Зависимости:** 02A worker config; F11 memory measurements; Windows/UE allocator; target 1.81 GiB
- **Последствия:** Влияет на реальное потребление памяти и backpressure.
- **Обратимость:** Высокая: документация/проверка легко обратимы.
- **Можно отложить:** Да: текущий лимит уже работает; можно отложить детализацию.
- **Рекомендация (не решение):** Evidence: RSS delta 7260 KiB при 28161 durable, но payload-limited. Рекомендация — измерить peak RSS под полной очередью на целевом объёме; пока честно называть логическим лимитом.

## F7 — Уникальные temp-имена и очистка stale temp [OPEN]
- **Суть:** Сейчас temp-файл содержит только pid; stale temp после crash не очищается в Open().
- **Источник:** `research/terralab-convergence-implementation-2/REQUIRED-FIXES.md`:12 (sha256 `23b840b559da18f1ac07db2c640204e1d05ce6adf300ca7835a364be3e03da88`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-03C/REPORT.md`:70 (sha256 `cdcc20129c4a93ba5b98ca44b4b83974520428cad7961ac416a683afe8eeb804`)
- **Варианты:**
  - Использовать pid+seq и чистить stale temp в Open() — pro: Устраняет коллизии/мусор после crash; low risk. con: Нужно аккуратно не удалить активный temp другого процесса/lock.
  - Оставить как есть — pro: Ничего не менять. con: Риск коллизии/накопления temp; production hygiene issue.
- **Зависимости:** platform locking 02A#3; crash recovery tests; Windows file semantics
- **Последствия:** Влияет на crash-recovery и диск; не меняет семантику durable записей.
- **Обратимость:** Высокая: локальная правка с тестами.
- **Можно отложить:** Да: не блокирует standalone, но нужно до production.
- **Рекомендация (не решение):** Evidence F7 OPEN; рекомендация — реализовать pid+seq/cleanup с тестами stale/активный temp до production.

## F8 — Статус committed/compaction degraded при auto-compact fail [OPEN]
- **Суть:** Flush возвращает false после уже committed батча, если auto-compact не удался; батч возвращается в RetryQueue как retryable, что может привести к повторной обработке.
- **Источник:** `research/terralab-convergence-implementation-2/REQUIRED-FIXES.md`:13 (sha256 `23b840b559da18f1ac07db2c640204e1d05ce6adf300ca7835a364be3e03da88`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-03C/REPORT.md`:75 (sha256 `cdcc20129c4a93ba5b98ca44b4b83974520428cad7961ac416a683afe8eeb804`)
- **Варианты:**
  - Ввести отдельный статус «committed, compaction degraded» и не возвращать в retry — pro: Не смешивает committed с ошибкой I/O; предотвращает лишние повторы. con: Меняет API/состояния и тесты; нужны новые статусы.
  - Оставить как есть — pro: Совместимость. con: Риск повторной обработки/ложного retryable; F8 OPEN.
- **Зависимости:** 04A worker state machine; F1 duplicate-only semantics; F4/F9; Windows/UE tests
- **Последствия:** Влияет на повторную обработку после сбоя компактификации.
- **Обратимость:** Средняя: enum/статус additive, но callers должны обработать.
- **Можно отложить:** Да: auto-compact сейчас default false; открыто для решения.
- **Рекомендация (не решение):** Evidence 03C P1 auto-compact; рекомендация — явный статус degraded до включения auto-compact.

## F9 — Полная синхронизация Stats и TSan [OPEN]
- **Суть:** Stats() отдаёт копию под mutex, но часть worker-счётчиков пишется вне mutex; TSan для этого пути не перезапускался.
- **Источник:** `research/terralab-convergence-implementation-2/REQUIRED-FIXES.md`:11 (sha256 `23b840b559da18f1ac07db2c640204e1d05ce6adf300ca7835a364be3e03da88`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04A/REPORT.md`:23 (sha256 `4b89b305d5d910aff5281aa976d02bfc49804dbf61fc382e0b50e191cfe2d658`)
- **Варианты:**
  - Синхронизировать все счётчики (atomic/mutex snapshot) и прогнать TSan — pro: Устраняет data race/рассинхрон телеметрии. con: Может добавить overhead; надо выбрать atomic vs snapshot.
  - Оставить copy-under-mutex с известным ограничением — pro: Нет изменений. con: Data race остаётся; нельзя заявлять thread-safe stats.
- **Зависимости:** worker threads; TSan environment; UE profiling; REQ-8
- **Последствия:** Влияет на телеметрию/потокобезопасность, не на durable логику напрямую.
- **Обратимость:** Высокая: локальные изменения счётчиков.
- **Можно отложить:** Да: телеметрия некритична для базовой функциональности.
- **Рекомендация (не решение):** Evidence F9 PARTIAL; рекомендация — завершить синхронизацию и TSan до production telemetry.

## F10 — Windows MSVC/UE build, NTFS и lock policy [OPEN]
- **Суть:** POSIX backend покрыт standalone, Windows — только syntax shim; CreateHardLinkW требует NTFS, MoveFileExW/LockFileEx и directory durability не проверены; лимит/политика lock открыта.
- **Источник:** `research/terralab-convergence-implementation-2/REQUIRED-FIXES.md`:15 (sha256 `23b840b559da18f1ac07db2c640204e1d05ce6adf300ca7835a364be3e03da88`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-02A/OWNER-DECISIONS.md`:6 (sha256 `a1e036ff4719facac8580d3f694a4b6bf0d1b39df4f994a067dd3ce746b1b80f`)
- **Варианты:**
  - Требовать NTFS и hardlink no-overwrite — pro: Строгая атомарная публикация без перезаписи; соответствует POSIX link. con: Не работает на FAT/ReFS; нужно документировать/проверять том.
  - Альтернативный no-overwrite путь MoveFileExW без REPLACE + проверка — pro: Шире поддержка файловых систем. con: Гонки/атомарность нужно доказывать; нет реализации/тестов.
  - Advisory lock vs жёсткий эксклюзивный lock в Open() — pro: Advisory проще/менее ломает. con: Второй процесс может повредить индекс; hard lock безопаснее, но требует политики.
- **Зависимости:** F10/03C-F10; 02A#2 Windows publish; 02A#3 locks; Windows/UE environment; F6/F7
- **Последствия:** Полностью блокирует Windows production/UE интеграцию до реальной сборки/тестов.
- **Обратимость:** Средняя: путь публикации/локи можно менять, но формат/поведение надо тестировать.
- **Можно отложить:** Да, но Windows/UE кандидаты остаются NOT_RUN.
- **Рекомендация (не решение):** Evidence: только POSIX runtime + shim; рекомендация — начать с Win64 MSVC/UHT compile, затем NTFS hardlink/lock/replace тесты, потом выбрать политику по результатам.

## F11 — Дизайн 1M/10M эксперимента worker [OPEN]
- **Суть:** 04A 1M прогон: 1 000 000 попыток Enqueue → queued/durable 28 161, refused 971 839 (97.18%), queue cap 8192, enqueue 563.65 ms, drain 314.74 ms, rss +7260 KiB; это 1M submission attempts, не 1M durable.
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04A/REPORT.md`:25 (sha256 `4b89b305d5d910aff5281aa976d02bfc49804dbf61fc382e0b50e191cfe2d658`)
- **Источник:** `research/terralab-convergence-implementation-2/RAW-LOGS/IMP2-04A/LOGS/test_02a_1m_on_04a.log`:38 (sha256 `296e6204add15a8d8ca7c05fc1cc699dce932171aca82caee0cdcbf5fcb1bfa7`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04A/CODE/test_imp2_02a.cpp`:204 (sha256 `50fa54f166d5050efeb7c0435fe316fd639907e65a73645a60dc36c1b09a7e1b`)
- **Варианты:**
  - Провести retry-loop эксперимент: повторять QueueFull тем же key до N accepted/durable — pro: Проверяет реальную пропускную способность/backpressure и caller contract F5; отделяет очередь от durability. con: Дольше/дороже; нужны критерии времени/памяти и логирование QueueFullCount/QueueFullBytes.
  - Оставить как предельный throughput/backpressure тест — pro: Уже есть; показывает bounded queue и отказ. con: Не доказывает 1M durable; 28161 admitted нельзя выдавать за 1M.
- **Зависимости:** F5 caller-retry contract; F6 bytes/RSS accounting; queue cap 8192/Batch512; F4 rebuild O(N); 1M/10M scale environment
- **Последствия:** Выводы о производительности/памяти нельзя делать из refused=97% без интерпретации; future experiment нужен для production-scale gate.
- **Обратимость:** Высокая: тест-харнесс можно менять без изменения production API.
- **Можно отложить:** Да: текущие результаты сохранены как честный частичный эксперимент.
- **Рекомендация (не решение):** Классификация: отказы ожидаемы для bounded queue/backpressure (не дефект durability); эксперимент недостаточен для 1M durable. Рекомендация — новый тест с retry-loop и раздельным учётом QueueFullCount/Bytes, durable=N, VmHWM/cgroup, временем и soak/10M.

## 02A#1 — Политика orphan-сегментов [OPEN]
Aliases: 01A#1, orphan
- **Суть:** Open() fail-closed при orphan-сегментах без манифеста; auto-adopt не включён. Варианты: требовать RebuildFromRecords, авто-rebuild при журнале или удалять orphan.
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-02A/OWNER-DECISIONS.md`:3 (sha256 `a1e036ff4719facac8580d3f694a4b6bf0d1b39df4f994a067dd3ce746b1b80f`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-01A/OWNER-DECISIONS.md`:5 (sha256 `1849dfc5cd073d88c626476507eb5dbf8d57278aef6a029fc071250ad69950e2`)
- **Варианты:**
  - Явный RebuildFromRecords(journal) (текущий) — pro: Fail-closed, нет скрытого восстановления; journal authority. con: Требует ручного/операторского действия.
  - Авто-rebuild при наличии журнала — pro: Удобнее после crash. con: Сложнее доказать эквивалентность/отсутствие second authority.
  - Удалять orphan — pro: Нет мусора. con: Потеря не подтверждённых записей; риск для durability.
- **Зависимости:** A journal/FWsEventLog; WMS recovery flow; Windows/UE tests
- **Последствия:** Влияет на восстановление после crash и сохранность данных.
- **Обратимость:** Средняя: политику можно изменить, но уже принятые orphan-файлы требуют миграции.
- **Можно отложить:** Да: fail-closed безопасен по умолчанию.
- **Рекомендация (не решение):** Evidence: fail-closed тесты проходят; рекомендация — оставить explicit rebuild/operator flow до доказательств авто-восстановления.

## 02A#4 — Backpressure-политика потребителя [OPEN]
- **Суть:** При QueueFullCount/Bytes выбирать: блокировать hot-path, возвращать отказ (сейчас), или расширять очередь; влияет на C admission/debt.
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-02A/OWNER-DECISIONS.md`:10 (sha256 `a1e036ff4719facac8580d3f694a4b6bf0d1b39df4f994a067dd3ce746b1b80f`)
- **Варианты:**
  - Неблокирующий отказ + caller retry (сейчас) — pro: Нет frame hitch/блокировки; F5 тест 2000/2000 с retry; 1M показывает bounded queue. con: Нужна дисциплина вызова; untagged callers могут терять/не повторять.
  - Блокировать hot-path — pro: Не теряет запросы. con: Риск frame hitch/дедлока; противоречит цели сохранения отзывчивости.
  - Расширять очередь — pro: Меньше отказов. con: Растёт память/RSS; нет bound; противоречит bounded design.
- **Зависимости:** C admission/debt; F6 bytes accounting; F11 retry experiment; game-thread latency target
- **Последствия:** Влияет на latency/память и потерю событий; ключевая интеграционная политика.
- **Обратимость:** Средняя: политика вызова меняет поведение, но API отказ уже есть.
- **Можно отложить:** Да: текущий отказ не активирует production; можно решать после замеров.
- **Рекомендация (не решение):** Evidence: 1M показал 97% отказов при bounded queue, F5 retry работает. Рекомендация — сохранить неблокирующий отказ + обязательный caller-retry и явно определить call-sites; не расширять очередь без memory-бюджета.

## 02A#5 — Wiring FPersistWorker/RebuildFromRecords в WMS/FWsEventLog [BLOCKED]
Aliases: 01A#5, wiring
- **Суть:** Worker/RebuildFromRecords не включены в production FWsEventLog/WMS; нужен Windows build и решение точки вызова.
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-02A/OWNER-DECISIONS.md`:12 (sha256 `a1e036ff4719facac8580d3f694a4b6bf0d1b39df4f994a067dd3ce746b1b80f`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04A/REQUIRED-FIXES.md`:11 (sha256 `c0ca2ad97439bd742b1d81e91f6f2ce454e5c86eb7c93c0dfdcec84147f07dbb`)
- **Варианты:**
  - Поэтапно встроить worker/rebuild в WMS save path после Windows/UE gate — pro: Единственный путь к реальной durability; тесты save/restart/crash можно писать. con: Требует Windows/UE, интеграции A/B/C, миграции/совместимости.
  - Оставить standalone кандидатом — pro: Нет риска production. con: Не решает реальную WMS durability; статус остаётся RESEARCH_PROTOTYPE/PARTIAL.
- **Зависимости:** REQ-8 Windows/UE build; WMS save/restart/crash; REQ-1 durable adapter; current mirror 877a84ad WMS reconciliation
- **Последствия:** Блокирует интеграцию durability; не менять production без owner/Codex.
- **Обратимость:** Средняя: можно внедрять за флагом/wiring, откат сложнее после изменения save path.
- **Можно отложить:** Да: standalone не влияет на игру.
- **Рекомендация (не решение):** Evidence: WMS wiring отсутствует (04A limitations). Рекомендация — не включать до Win64/UE тестов и отдельного плана WMS integration.

## 02A#6 — Superseded generations, CompactBufferBytes и формат манифеста v1 [OPEN]
Aliases: 01A#3, 01A#4, 01A#6
- **Суть:** Старые сегменты остаются до ack следующего Open(); цель CompactBufferBytes=32 MiB не утверждена; строки superseded добавлены в манифест v1 — нужна ли новая версия/совместимость.
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-01A/OWNER-DECISIONS.md`:10 (sha256 `1849dfc5cd073d88c626476507eb5dbf8d57278aef6a029fc071250ad69950e2`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-02A/OWNER-DECISIONS.md`:14 (sha256 `a1e036ff4719facac8580d3f694a4b6bf0d1b39df4f994a067dd3ce746b1b80f`)
- **Варианты:**
  - Оставить текущее поведение v1 и подтвердить политику — pro: Совместимость с существующим форматом; crash-safe old/new generations. con: Нужны внешние GC/инструменты, учитывающие superseded; дисковая цена.
  - Новая версия манифеста/формата — pro: Явная семантика/возможность изменить GC. con: Требует миграции/совместимости; нет реализации.
- **Зависимости:** disk amplification 01A#2; F4/F7/F8; WMS recovery; Windows/UE tests
- **Последствия:** Влияет на совместимость индекса и дисковое пространство.
- **Обратимость:** Средняя: формат манифеста менять рискованно; поведение GC можно настраивать.
- **Можно отложить:** Да: текущий v1 работает, production default не активирован.
- **Рекомендация (не решение):** Evidence: superseded-поколения покрыты тестами; рекомендация — сохранить v1 с явными compatibility/GC тестами, 32 MiB оставить configurable до замеров.

## 01A#2 — Дисковая амплификация компактификации и fan-in [OPEN]
- **Суть:** На 1M: 15 passes и 454 MiB диска; нужно решить: принять цену или ввести каскадный merge/fan-in 16–32/отложенную компактификацию.
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-01A/OWNER-DECISIONS.md`:8 (sha256 `1849dfc5cd073d88c626476507eb5dbf8d57278aef6a029fc071250ad69950e2`)
- **Варианты:**
  - Принять текущую цену — pro: Код проверен, O(N/64) RAM; проще. con: 454 MiB на 1M и 15 проходов могут быть дороги на целевом диске/IO.
  - Каскадный merge/fan-in 16–32 или отложенная компактификация — pro: Меньше проходов/диска. con: Меняет RAM/диск/латентность; нужны новые benchmark/тесты эквивалентности.
- **Зависимости:** CompactBufferBytes 32 MiB; F4 rebuild O(N); F7 temp; F11 scale
- **Последствия:** Влияет на производительность/диск, не на логическую корректность.
- **Обратимость:** Средняя: параметры можно настроить, но алгоритм меняет тесты/бенчмарки.
- **Можно отложить:** Да: текущее поведение работает и не активировано в production.
- **Рекомендация (не решение):** Evidence: 1M 15 passes/454 MiB, RSS bounded. Рекомендация — выбрать fan-in/порог по дисковому/временному бюджету после benchmark на целевом объёме.

## 02C#1 — Включение ResidentBound/ServiceBudgetCap и величина N [OPEN]
Aliases: 01C#1, 04C#2, bound-enable
- **Суть:** SetResidentBound(N)/SetServiceBudgetCap по умолчанию OFF; для включения нужен retry-путь у потребителя (SliceRouter.cpp:113 игнорирует возврат Request) и выбранное N.
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-02C/OWNER-DECISIONS.md`:3 (sha256 `f97b8c0154b23e517c02eb1550b0af1cf43692630e3c400809f7a9b540f629de`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04C/REQUIRED-FIXES.md`:11 (sha256 `0db101fbe62c89c55c8d2b1c458a7e51eb9ff40437e45628abb848aa51afaf2d`)
- **Варианты:**
  - Оставить default OFF — pro: Нет риска потери wake-запросов; все текущие тесты/поведение сохранены. con: Bound memory не достигнут в production.
  - Включить после SliceRouter retry и регрессий — pro: Ограничение resident frontier; 0/5000 lost после 04C fix. con: Rewalk +698/5000 repeats; нужен retry-путь и решение N; риск fairness/CPU.
- **Зависимости:** P2-2 SliceRouter retry; 04C P0-1 rewalk vs cursor; P1-4 enqueue cap; REQ-8 UE tests
- **Последствия:** Влияет на память, CPU, fairness и потерю wake events.
- **Обратимость:** Средняя: флаг OFF/ON, но после включения меняется поведение/производительность.
- **Можно отложить:** Да: default OFF безопасен; решение можно отложить.
- **Рекомендация (не решение):** Evidence: default OFF, 04C fix 0/5000 lost but repeat overhead; рекомендация — не включать до SliceRouter retry и целевого fairness/UE теста.

## P2-2 — SliceRouter retry путь для bounded frontier [BLOCKED]
- **Суть:** SliceRouter.cpp:113 игнорирует Request; при включённом bound запрос может потеряться. Нужен retry-цикл до включения bound (cross-owner C).
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04C/REQUIRED-FIXES.md`:11 (sha256 `0db101fbe62c89c55c8d2b1c458a7e51eb9ff40437e45628abb848aa51afaf2d`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-03B/OWNER-DECISIONS.md`:11 (sha256 `3ab9d4043192b694acbf85dff038ce75daab8ca6924910134ddec8806c95081f`)
- **Варианты:**
  - Добавить retry-путь в SliceRouter — pro: Устраняет P0-риск при включении bound; сохраняет wake requests. con: Cross-owner изменение; нужны UE/Windows тесты и интеграция.
  - Оставить bound OFF — pro: Безопасно сейчас. con: Функциональность bound не доступна production.
- **Зависимости:** current mirror TerraWakeCascade.h/SliceRouter.cpp changes; 04C candidate; REQ-8 UE tests
- **Последствия:** Блокер production bound/frontier интеграции.
- **Обратимость:** Средняя: retry-код локальный, но меняет управление wake.
- **Можно отложить:** Да: default OFF.
- **Рекомендация (не решение):** Evidence: 03B/04C BLOCKED; рекомендация — добавить retry + тест на отказ до любого bound enable.

## P1-4 — Cap на enqueues и fairness/starvation [OPEN]
- **Суть:** SetServiceBudgetCap ограничивает services, не enqueues; на bound64 max_accepted_per_drain=64, на 200k=127; cap enqueues не введён, меняет fairness/budget.
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-03B/OWNER-DECISIONS.md`:9 (sha256 `3ab9d4043192b694acbf85dff038ce75daab8ca6924910134ddec8806c95081f`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04C/REQUIRED-FIXES.md`:9 (sha256 `0db101fbe62c89c55c8d2b1c458a7e51eb9ff40437e45628abb848aa51afaf2d`)
- **Варианты:**
  - Ввести cap enqueues на Drain — pro: Реальный O(1) по работе и предсказуемая стоимость drain. con: Может изменить fairness/starvation; нужен отдельный тест и пересмотр debt.
  - Документировать реальную границу O(Budget×Bound) — pro: Не меняет текущую fairness. con: CPU на Drain растёт с Bound; нужна валидация на целевом масштабе.
- **Зависимости:** C bound enable; 04C rewalk; fairness/starvation test; REQ-4 debt
- **Последствия:** Влияет на fairness и CPU-стоимость bounded режима.
- **Обратимость:** Средняя: cap можно добавить позже, меняет результаты timing.
- **Можно отложить:** Да: default OFF и текущая граница документируема.
- **Рекомендация (не решение):** Evidence: 64/127 accepted; рекомендация — сначала fairness/starvation тест и явная граница, затем решать cap enqueues.

## 04C#1 — Stale ResumeBits fix: rewalk или per-edge bit cursor [OPEN]
Aliases: P0-1-shape, rewalk-vs-cursor
- **Суть:** 04C исправил stale bits на copy/rewalk: 0/5000 lost, но +698/5000 repeat enqueues; альтернатива per-edge bit cursor не реализована.
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04C/OWNER-DECISIONS.md`:3 (sha256 `03ad0ca986c9704df4e8656a241550986a16049185152c0c91a3b9fd150c22c0`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04C/LIMITATIONS.md`:5 (sha256 `5d03f8405ab464b134a653a5b415ed1d9462df053bae3d06bf7964c8dc3f5b0c`)
- **Варианты:**
  - Принять rewalk — pro: Простая правка; 0/5000 lost, 0/5000 CountLost false positives; уже в 04C. con: Повторные enqueue/services (698/5000), цена CPU; формулировка served-once изменена.
  - Реализовать per-edge bit cursor — pro: Потенциально 0 повторных обходов/строгий учёт per-edge. con: Сложнее, новый код без тестов/бенчмарков; риск новых ошибок.
- **Зависимости:** P1-4 enqueue cap/fairness; P2-2 SliceRouter retry; bound enable; memory/CPU budget
- **Последствия:** Влияет на CPU/fairness и корректность wake bits при включённом bound.
- **Обратимость:** Средняя: реализацию можно заменить, но состояние/формат курсора надо мигрировать/тестировать.
- **Можно отложить:** Да: bound default OFF, текущий rewalk не активен в production.
- **Рекомендация (не решение):** Evidence: rewalk устраняет потерю, но создаёт накладные расходы; рекомендация — выбрать по требованиям fairness/CPU после тестов; пока bound держать OFF.

## 02C#3 — Remote-continuity интеграция в движок [OPEN]
- **Суть:** В IMP2 C реальный движковый call-site для политики remote-continuity не найден; нужно ли интегрировать C12 в движок (A/B/owner).
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-02C/OWNER-DECISIONS.md`:6 (sha256 `f97b8c0154b23e517c02eb1550b0af1cf43692630e3c400809f7a9b540f629de`)
- **Варианты:**
  - Оставить MODEL_ONLY — pro: Нет риска изменений движка; модель изучена. con: Remote progression не влияет на runtime.
  - Найти call-site и интегрировать после UE/Windows тестов — pro: Проверка политики на реальном мире. con: Требует анализа движка, Windows/UE, новых тестов.
- **Зависимости:** WGS remote simulation; ARS/governor; REQ-8 UE environment
- **Последствия:** Влияет на remote simulation/runtime, не на standalone parity.
- **Обратимость:** Средняя: интеграция меняет runtime, откат через флаг возможен.
- **Можно отложить:** Да: отдельное исследование/интеграция.
- **Рекомендация (не решение):** Evidence: call-site не найден; рекомендация — провести поиск/анализ в UE (Windows) или оставить MODEL_ONLY до появления требования.

## 02C#4 — ARS/governor MODEL_ONLY правила [OPEN]
- **Суть:** C не владеет ARS/governor; подтвердить, что MODEL_ONLY правила (ARS sort/defer, governor ladder/VfxCapScale) соответствуют намерению.
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-02C/OWNER-DECISIONS.md`:7 (sha256 `f97b8c0154b23e517c02eb1550b0af1cf43692630e3c400809f7a9b540f629de`)
- **Варианты:**
  - Подтвердить модели как эталон для будущей интеграции — pro: Сохраняет владение A/B/owner; нет скрытых изменений. con: Требует сверки с реальным ARS/governor кодом.
  - Пересмотреть/интегрировать — pro: Приближает к production. con: Вне зоны C и без UE evidence; риск конфликта.
- **Зависимости:** ARS owner; governor/SimLoad; vis/VFX cap; REQ-8
- **Последствия:** Определяет будущую интеграцию remote/ARS/visual, не текущую физику.
- **Обратимость:** Высокая: модели легко изменить, runtime интеграция сложнее.
- **Можно отложить:** Да: пока MODEL_ONLY.
- **Рекомендация (не решение):** Evidence: только MODEL_ONLY; рекомендация — подтвердить соответствие намерению владельца и не заявлять runtime.

## 02C#2 — Лимит размера графа V/Edges [OPEN]
Aliases: 01C#3
- **Суть:** Сейчас O(V) fixed arrays Resize, отдельного лимита на V/Edges нет; нужен ли лимит и какой.
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-02C/OWNER-DECISIONS.md`:5 (sha256 `f97b8c0154b23e517c02eb1550b0af1cf43692630e3c400809f7a9b540f629de`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-01C/OWNER-DECISIONS.md`:6 (sha256 `8be79e21926d45a264434d1548e16b3fc8b774bcf6f63d767bb2457a17557cfa`)
- **Варианты:**
  - Оставить без жёсткого лимита с O(V) массивами — pro: Гибкость; тесты 200k/5000 проходят. con: Память растёт O(V), нет fail-closed cap на аномальный граф.
  - Ввести лимит/проверку V/Edges — pro: Защита памяти/fail-closed. con: Нужно выбрать N и обработать отказ; может ограничить легитимные миры.
- **Зависимости:** FMemoryReport payload bytes; bound/frontier; memory budget 1.81 GiB
- **Последствия:** Влияет на память/устойчивость к большим графам.
- **Обратимость:** Высокая: проверку/лимит легко добавить/настроить.
- **Можно отложить:** Да: текущие миры работают; production bound OFF.
- **Рекомендация (не решение):** Evidence: payload bound не total; рекомендация — измерить реальные V/Edges и memory на целевом мире, затем выбрать cap.

## 02C#5 — Durable overflow контракт с A [OPEN]
Aliases: 01C#4, journal-overflow
- **Суть:** Второй journal/durable overflow не создавался; нужен ли контракт между C bounded admission и A durable journal (refused → caller retry → journal).
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-02C/OWNER-DECISIONS.md`:9 (sha256 `f97b8c0154b23e517c02eb1550b0af1cf43692630e3c400809f7a9b540f629de`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04C/OWNER-DECISIONS.md`:11 (sha256 `03ad0ca986c9704df4e8656a241550986a16049185152c0c91a3b9fd150c22c0`)
- **Варианты:**
  - Определить контракт refused→caller retry→journal — pro: Согласует backpressure с durability; закрывает путь потерь. con: Cross-owner работа и тесты; нужен дизайн очереди/дедлайна.
  - Не создавать, оставить раздельные контуры — pro: Просто. con: Возможна потеря/неопределённость между admission и journal; нельзя заявлять end-to-end durability.
- **Зависимости:** A journal; C admission; F5 caller retry; 02A#4 backpressure
- **Последствия:** Блокирует end-to-end durability под нагрузкой.
- **Обратимость:** Средняя: дизайн нового контракта, но без ломки формата.
- **Можно отложить:** Да: standalone кандидаты не активированы.
- **Рекомендация (не решение):** Evidence: 1M showed queue refusal, F5 retry works separately; рекомендация — формализовать контракт до интеграции с WMS/journal.

## 02C#6 — Порог насыщения/телеметрии счётчиков [OPEN]
Aliases: 01C#5
- **Суть:** MaxResidents/DeferredEdges и счётчики C: evidence насыщения отсутствует; решить, оставить как есть или задать порог/алерт.
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-02C/OWNER-DECISIONS.md`:10 (sha256 `f97b8c0154b23e517c02eb1550b0af1cf43692630e3c400809f7a9b540f629de`)
- **Источник:** `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-01C/OWNER-DECISIONS.md`:8 (sha256 `8be79e21926d45a264434d1548e16b3fc8b774bcf6f63d767bb2457a17557cfa`)
- **Варианты:**
  - Оставить телеметрию без порога — pro: Нет ложных алертов; данные собираются. con: Проблемы насыщения можно не заметить в runtime.
  - Задать порог/алерт после замеров — pro: Раннее обнаружение деградации. con: Нужны evidence/настройка порога и интеграция мониторинга.
- **Зависимости:** telemetry schema; P1-4 bounds; F9 Stats sync; UE profiling
- **Последствия:** Влияет на наблюдаемость, не на логику.
- **Обратимость:** Высокая: порог/алерт настраивается.
- **Можно отложить:** Да: не блокирует.
- **Рекомендация (не решение):** Evidence отсутствует; рекомендация — собрать распределение MaxResidents/DeferredEdges на целевом мире, затем выбрать порог.

## statuses — Повышение статусов кандидатов в KB [POLICY_PROPOSED]
Aliases: publication-policy
- **Суть:** Зафиксировать, что автономные standalone PASS не повышают статусы до ENGINE_INTEGRATED/UE_RUNTIME_VERIFIED/GPU_VERIFIED; повышение возможно только после реальных UE/Windows/GPU/Chaos проверок и owner acceptance.
- **Источник:** `research/terralab-convergence-implementation-2/LIMITATIONS.md`:3 (sha256 `353ffc419145ece49352ffe3c8f7a4ee36e2914f9ed461b1b10e4aadbc82d5f2`)
- **Источник:** `research/terralab-convergence-implementation-2/OWNER-SUMMARY-RU.md`:24 (sha256 `a169c55fea1260fd61498b30ae371911968ee5baf776e0cc1b062269865c0b94`)
- **Варианты:**
  - Принять строгое разделение (текущее поведение KB2) — pro: Нет ложных заявлений; статусы честные; совместимо с KB1. con: Кандидаты остаются PARTIAL/STANDALONE_TESTED до ручных/UE проверок.
  - Иное правило — pro: Может ускорить интеграцию. con: Нет доказательств; риск ложного повышения; требуется отдельная миграция статусов.
- **Зависимости:** REQ-8; owner acceptance; KB2 status mapping
- **Последствия:** Влияет на доверие/интеграцию и отображение статусов.
- **Обратимость:** Высокая: политика документооборота обратима.
- **Можно отложить:** Да: текущее разделение уже действует.
- **Рекомендация (не решение):** Evidence: все IMP2/SPF проверки standalone/isolated. Рекомендация — сохранить строгое разделение до реальных UE/GPU/Windows evidence; это не решение владельца об интеграции.



---

## KB3 / CE1 — решения владельца (дополнение)

- Сохранены все 39 решений KB2 без изменения статусов (CE1 OWNER-DECISIONS-DELTA: changes=[], preserved=39, applied=false).
- Новые вопросы KB3/CE1 (не являются решениями, ничего не применено):
  - **OD-CE1-01**: Physical transaction journal: approve operation IDs, saturation policy and journal/effect reconciliation before B->A durable adapter.
  - **OD-CE1-02**: Universal material palette scope: choose catalog-driven arbitrary placement vs sample/workshop-only progression and authoritative source of truth.
  - **OD-CE1-03**: Owner-run 30-minute stability soak protocol and acceptance thresholds (frame-time, memory, water mass/energy ledgers).
  - **OD-CE1-04**: Acceptable claim wording for CE1 save latency (game-thread capture vs full wall window) and WMS 1M (receipt index vs game saves).
- Полный машиночитаемый файл: `OWNER-DECISIONS-RU.json` (совместимый алиас `OWNER-DECISIONS.json`).
- Итого записей: 43; статусы: BLOCKED=4, FIXED_CANDIDATE_OWNER_CONFIRM=1, OPEN=35, OPEN_CONFIRMATION=2, POLICY_PROPOSED=1.
