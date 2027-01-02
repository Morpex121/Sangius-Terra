"""KB2 final audit helpers: owner decisions, frontier/coverage/candidate enrichment,
portable coverage and human-readable audit/report artifacts. Does not modify the canonical DB."""
import argparse, hashlib, json, os, sqlite3, sys
from collections import Counter
from pathlib import Path
from kb import HOME, ROOT, connect, sha

MIRROR = 'research/terralab-convergence-implementation-2'
PINNED = '0c4a83f4f4d2c227c5c6eacb695287c810329f9a'
PRODUCTION = '877a84ad77f8194a78be740f8e2af65b0dfa2d9d'
KB1_PUBLISHED = '49f2cf217118db3808c2a4668f2cf3bf25ce6277'
KB2_CONTENT = '2f604247426c204f105f796bc37213e1e3916d25'


def load(p):
    p = Path(p)
    return json.loads(p.read_text(encoding='utf-8')) if p.exists() else None


def write(p, obj):
    Path(p).write_text(json.dumps(obj, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')


def ref(rel, needle=None):
    p = ROOT / rel
    if not p.exists():
        return dict(path=rel, sha256=None, line=None)
    data = p.read_bytes()
    line = None
    if needle:
        for i, l in enumerate(data.decode('utf-8', errors='replace').splitlines(), 1):
            if needle in l:
                line = i; break
    return dict(path=rel, sha256=sha(data), line=line)


def decisions_data():
    D = []
    def add(id, aliases, status, title, essence, sources, options, deps, consequences, reversibility, deferability, recommendation):
        sr = []
        for s in sources:
            if isinstance(s, tuple): sr.append(ref(s[0], s[1]))
            else: sr.append(ref(s))
        D.append(dict(id=id, aliases=aliases, status=status, title=title, essence=essence,
                      primary_sources=sr, options=options, dependencies=deps, consequences=consequences,
                      reversibility=reversibility, deferability=deferability,
                      recommendation_if_evidence=recommendation, owner_decision_required=True,
                      applied_in_production=False, provenance_policy='Primary source, line and SHA256 are recorded; meaning is not invented when a source is absent.'))
    own = MIRROR + '/OWNER-DECISIONS.md'
    add('D-2', ['R-05'], 'OPEN', 'Каноническая модель проводимости и политика миграции',
        'Выбрать LegacyDoubleMultiplier (EC*(1-Ox)) или CanonLinearFromBaseline (EC*(1-0.1*Ox)) и политику миграции существующих сохранений; текущий default остаётся Legacy.',
        [(own, 'D-2'), (MIRROR + '/EXPERIMENTS/IMP2-04B/OWNER-DECISIONS.md', 'D-2')],
        [dict(option='Оставить Legacy default и отложить переключение', pros='Нулевой риск изменения существующих сохранений; текущие 0/36 diffs и legacy тесты проходят.', cons='Каноническая модель не выбрана; миграция остаётся opt-in/анализом.'),
         dict(option='CanonLinearFromBaseline с явной миграцией по сохранённому baseline EC', pros='Устраняет разрыв/скачок при наличии baseline; есть CanonRoundTripStable и fail-closed анализ.', cons='Нужно хранить/получать original baseline (открытый new-04); меняется поведение существующих сохранений; требуется owner-approved save corpus.'),
         dict(option='Другая явная политика (например, отдельная версия контракта)', pros='Можно разделить legacy/canonical по версии.', cons='Нет доказательств/реализации в IMP2; потребует нового дизайна и тестов.')],
        ['new-04 (baseline EC source)', 'save format / migration fixtures', 'R-05 measurements (stored 55.1, legacy 27.55, canon 52.345)', 'REQ-8 UE/Windows gates'],
        'Влияет на физику материалов, сохранения и сравнение с legacy; при неверной миграции возможен скачок проводимости.', 'Средняя: код переключается опцией/макросом, но сохранения с новой моделью обратно неоднозначны.', 'Да: default Legacy и миграция не активированы; можно отложить до сбора save corpus.',
        'Evidence поддерживает сохранение default Legacy до решения new-04 и проверки на реальных сохранениях; Canon-путь оставить opt-in с fail-closed миграцией. Решение — владельца.')
    add('D-6', [], 'OPEN', 'Политика NaN/скрытого состояния',
        'Определить поведение для IsHidden/NaN pre-existing state; legacy magical/electrical ведут себя по-разному, canon fail-closed только в candidate.',
        [(own, 'D-6'), (MIRROR + '/EXPERIMENTS/IMP2-04B/OWNER-DECISIONS.md', 'D-6')],
        [dict(option='Сохранить текущее legacy поведение и не менять контракт', pros='Совместимость сохранений и тестов; D-6 не блокирует текущий default.', cons='Разное поведение magical/electrical NaN остаётся; комментарий/поведение требуют явной документации.'),
         dict(option='Ввести единый fail-closed контракт для не-finite/IsHidden', pros='Предсказуемость и защита от NaN-загрязнения.', cons='Меняет legacy-семантику и может сломать сохранения/тесты; нужны данные о реальных случаях.')],
        ['D-2/conductivity policy', 'save/legacy compatibility corpus', 'RV-10 comment fix (already candidate)'],
        'Меняет обработку краевых состояний материалов и телеметрии; не влияет на D-2 автоматически.', 'Средняя: поведение можно gate-нуть по модели/версии, но legacy save semantics чувствительны.', 'Да: текущий default не меняется; можно ждать аудита реальных сохранений.',
        'До появления корпуса реальных NaN/IsHidden случаев безопасно оставить legacy default и зафиксировать различие; единый fail-closed требует owner decision.')
    add('R-07', [], 'OPEN', 'Куда девается тепло отказанной реакции',
        'При отказе пары состояние не меняется, AppliedA=AppliedB=0, отказанное тепло не release/carry/debt; выбрать drop/carry/debt.',
        [(own, 'R-07'), (MIRROR + '/EXPERIMENTS/IMP2-04B/OWNER-DECISIONS.md', 'R-07')],
        [dict(option='Оставить drop (refusal does not release/carry)', pros='Соответствует текущему 04B и fail-closed физике; нет скрытого изменения энергии.', cons='Поведение отказа может быть неочевидно для геймплея/энергобаланса; нужна явная документация.'),
         dict(option='Carry/debt с последующим применением', pros='Сохраняет запрос пользователя/энергию.', cons='Меняет ledger/поля и требует новых инвариантов, схемы, cross-owner интеграции; реализации нет.')],
        ['physical invariant ledger', 'B MaterialHeatDebitContract', 'C admission/step policy REQ-4', 'save/telemetry format'],
        'Влияет на энергетический баланс и поведение refusal; несовместимо с текущими тестами без миграции.', 'Низкая для carry/debt (новые поля/семантика), высокая для сохранения drop.', 'Да: drop уже текущее поведение и кандидат не активирован; можно отложить.',
        'Evidence не показывает потерю инварианта при drop; рекомендация — сохранить drop до появления требований на carry/debt и отдельного ledger-дизайна.')
    add('R-09', [], 'OPEN', 'Отдельный контракт магической проводимости',
        'Оставить отдельный коэффициент 0.5*Ox (MagicalConductivityContract) или унифицировать с электрической проводимостью.',
        [(own, 'R-09'), (MIRROR + '/EXPERIMENTS/IMP2-04B/OWNER-DECISIONS.md', 'R-09')],
        [dict(option='Оставить отдельный контракт', pros='Не смешивает магическую и электрическую семантику; 18/18 и legacy тесты; есть отдельный namespace.', cons='Две модели проводимости нужно документировать/согласовывать.'),
         dict(option='Унифицировать', pros='Единая формула/меньше сущностей.', cons='Меняет игровую физику/баланс; нет доказательств желаемого поведения; сломает legacy oracle.')],
        ['D-2 conductivity model', 'rune/field gameplay semantics', 'save compatibility'],
        'Меняет магическую физику/баланс; не следует менять без дизайнерского решения.', 'Низкая: унификация меняет сохранения/баланс; оставить отдельно обратимо.', 'Да: отдельный контракт уже отделён и не активирован.',
        'Evidence (независимость 0.5*base vs electrical at Ox=0.5) поддерживает оставить R-09 отдельным до явного дизайнерского решения.')
    add('new-01', ['ownership split'], 'OPEN_CONFIRMATION', 'Владение физическим commit ledger и durability journal',
        'Подтвердить границу: B владеет physical validate/commit atomicity, A — durability/receipt; FAtomicLedger производный и не второй authority.',
        [(MIRROR + '/EXPERIMENTS/IMP2-01B/OWNER-DECISIONS.md', 'new-01'), (MIRROR + '/EXPERIMENTS/IMP2-04B/OWNER-DECISIONS.md', 'REQ-1')],
        [dict(option='Подтвердить разделение B ledger / A journal', pros='Нет второго authority; seam IDurableReceiptAdapter явно разделяет зоны.', cons='Требует wiring MEANING/REQ-1 и согласования API.'),
         dict(option='Объединить в одном компоненте', pros='Меньше seam-ов.', cons='Нарушает владение A/B и создаёт второй authority; нет реализации.')],
        ['REQ-1 durable adapter', 'WMS/FWsEventLog integration', 'cross-owner A/B/C'],
        'Определяет архитектуру durability и границы ответственности.', 'Средняя: контракт можно зафиксировать, не меняя legacy default сразу.', 'Да, но блокирует durable end-to-end интеграцию.',
        'В IMP2 контракт уже предложен и код B следует ему; рекомендация — подтвердить разделение и реализовать REQ-1, не активируя production до Windows/UE проверки.')
    add('new-02', ['RV-03', 'REQ-2'], 'OPEN', 'Внедрение FTxnKey в реальные untagged call-sites',
        'Включить ключи запросов в RuneFieldSI.h:17, MaterialContactReactions.cpp:327, RunePhysicsWorldSubsystem.cpp:615; текущие untagged вызовы не имеют duplicate/revision guard.',
        [(MIRROR + '/EXPERIMENTS/IMP2-03A/OWNER-DECISIONS.md', 'RV-03'), (MIRROR + '/EXPERIMENTS/IMP2-04B/REQUIRED-FIXES.md', 'REQ-2')],
        [dict(option='Внедрить FTxnKey во все три call-site с тестами', pros='Закрывает дубли/повторные эффекты на реальных вызовах; согласуется с B API.', cons='Cross-owner изменения вне зоны B; нужны UE/Windows сборка и регрессии производительности.'),
         dict(option='Оставить untagged, но явно задокументировать ограничение', pros='Минимальный риск изменений сейчас.', cons='Дубли/повторные эффекты остаются возможны; нельзя заявлять durable idempotency для этих вызовов.')],
        ['B two-phase API', 'A durable journal', 'P1-2/Conflict behavior', 'UE/Windows tests REQ-8'],
        'Влияет на корректность физических транзакций и производительность hot-path.', 'Средняя: call-site изменения можно откатить, но формат ключей/поведение сохранить сложно.', 'Да: текущие untagged default не меняются; блокирует durable claims.',
        'Evidence (03A P1-2) показывает отсутствие guard; рекомендация — внедрить ключи после подтверждения API B и проверить UE/Windows; до этого явно запрещать durable claims для untagged.')
    add('new-03', [], 'OPEN', 'Политика насыщения ledger',
        'Ledger сейчас fail-closed при заполнении таблицы; решить, нужны ли compaction/eviction/увеличение cap.',
        [(MIRROR + '/EXPERIMENTS/IMP2-01B/OWNER-DECISIONS.md', 'new-03'), (MIRROR + '/EXPERIMENTS/IMP2-04B/OWNER-DECISIONS.md', 'new-03')],
        [dict(option='Оставить fail-closed', pros='Нет скрытой потери/перезаписи; тесты saturation проходят (256 committed/refused).', cons='Длительная симуляция >cap может получать отказы; нужен caller policy.'),
         dict(option='Добавить eviction/compaction', pros='Больше устойчивость к длинным сессиям.', cons='Риск потерять receipt/нарушить exactly-once; нет реализации/доказательств эквивалентности.')],
        ['FAtomicLedger capacity 256', 'A journal (authoritative)', 'new-02 FTxnKey', 'backpressure policy 02A#4'],
        'Влияет на обработку длинных сессий и доверие к dedup.', 'Низкая: eviction семантически опасен; fail-closed легко сохранить.', 'Да: fail-closed безопасен по умолчанию.',
        'До нагрузочных доказательств эквивалентности рекомендация — сохранить fail-closed и явно обрабатывать отказ вызывающим; новый механизм требует отдельного дизайна.')
    add('new-04', [], 'OPEN', 'Источник baseline EC для миграции legacy→canon',
        'Где хранится/откуда берётся исходный EC для миграции; без известного baseline миграция отказывает (no hidden jump).',
        [(MIRROR + '/EXPERIMENTS/IMP2-02B/OWNER-DECISIONS.md', 'new-04'), (MIRROR + '/EXPERIMENTS/IMP2-04B/OWNER-DECISIONS.md', 'new-04')],
        [dict(option='Хранить baseline EC в save-записи/версии', pros='Позволяет точную воспроизводимую миграцию.', cons='Требует изменения save schema и миграции существующих файлов.'),
         dict(option='Не мигрировать без явного baseline (fail-closed)', pros='Не создаёт скрытого скачка; текущий код уже так делает.', cons='Старые сохранения без baseline не мигрируют автоматически.')],
        ['D-2', 'save format/versioning', 'MaterialConductivityContract', 'migration fixtures'],
        'Блокирует D-2 каноническую миграцию; влияет на старые сохранения.', 'Средняя: выбор формата сохранения трудно откатить после релиза.', 'Да: default Legacy не требует миграции.',
        'Рекомендация — не выполнять миграцию без baseline; хранить baseline в новой версии save только после решения D-2 и тестов реальных сохранений.')
    add('RV-01', ['P0-1'], 'OPEN_CONFIRMATION', 'Подтверждение формы two-phase API B',
        'B исправил receipt-before-effect через ReserveAtomic/ReservePairAtomic→Pending→FinalizeApplied/AbortReserved; владельцу подтвердить API shape.',
        [(MIRROR + '/EXPERIMENTS/IMP2-04B/OWNER-DECISIONS.md', 'RV-01'), (MIRROR + '/EXPERIMENTS/IMP2-04B/REQUIRED-FIXES.md', 'P0-1')],
        [dict(option='Принять two-phase API', pros='Устраняет P0-1 для tagged path; 19/19 тестов, crash-сценарии покрыты; legacy one-shot остаётся явным.', cons='Увеличивает API surface и требует caller discipline Finalize/Abort; UE/Windows ещё не проверены.'),
         dict(option='Искать альтернативу (effect-before-receipt)', pros='Меньше шагов.', cons='Риск двойного эффекта/реконсиляции; IMP2 evidence показывает, что текущий seam решает ordering.')],
        ['REQ-1 durable adapter', 'new-02 FTxnKey call-sites', 'legacy one-shot compatibility', 'REQ-8'],
        'Определяет API физических транзакций и durable ordering.', 'Средняя: новое API additive, старый путь сохранён, но caller-код меняется.', 'Да: default Legacy и untagged путь не затронуты; tagged integration может ждать.',
        'Evidence 04B (Pending replay, abort, third replay, 19/19) поддерживает принять API shape после интеграционных тестов и проверки стоимости мьютекса.')
    add('RV-02', ['P0-2', 'REQ-1'], 'BLOCKED', 'Cross-restart durable adapter B→A',
        'Провязать IDurableReceiptAdapter к durable journal A с точным receipt/reconciliation on load; без адаптера CheckDurableBeforeCommit fail-closed.',
        [(MIRROR + '/EXPERIMENTS/IMP2-04B/REQUIRED-FIXES.md', 'REQ-1'), (MIRROR + '/EXPERIMENTS/IMP2-03A/OWNER-DECISIONS.md', 'RV-02')],
        [dict(option='Реализовать адаптер к A journal', pros='Закрывает cross-restart idempotency и P0-2; не создаёт второй journal.', cons='Cross-owner интеграция; нужны Windows/UE тесты save/restart/crash.'),
         dict(option='Явно ограничить ledger in-process only', pros='Простая честная граница.', cons='Нельзя заявлять cross-restart idempotency; P0-2 остаётся ограничением.')],
        ['A FWsEventLog/journal', 'B CheckDurableBeforeCommit seam', 'WMS save/restart semantics', 'REQ-5 stale body reconciliation'],
        'Ключевой блокер durable физических транзакций.', 'Средняя: адаптер additive; после включения миграция receipts требует тестов.', 'Да: fail-closed уже безопасен; можно отложить, но production claim блокируется.',
        'Evidence: без адаптера система отказывает fail-closed. Рекомендация — реализовать адаптер до любого cross-restart claim и проверить crash/replay на Windows/UE.')
    add('RV-04', [], 'FIXED_CANDIDATE_OWNER_CONFIRM', 'Стоимость и приемлемость recursive mutex B',
        'B добавил recursive mutex (TSan 0 warnings); владельцу подтвердить стоимость блокировки на game thread.',
        [(MIRROR + '/EXPERIMENTS/IMP2-04B/OWNER-DECISIONS.md', 'RV-04')],
        [dict(option='Принять mutex', pros='TSan 0 warnings; простая корректность.', cons='Возможная стоимость на hot-path / single-thread контракт не выбран.'),
         dict(option='Single-thread contract или atomic', pros='Меньше lock contention.', cons='Требует другого дизайна и доказательств thread-safety.')],
        ['REQ-8 performance/UE tests', 'new-02 call-sites', '04B ledger API'],
        'Влияет на производительность физических контактов.', 'Высокая: замена примитива локальна, но контракт меняется.', 'Да: код уже в кандидате и не активирован.',
        'Evidence TSan clean поддерживает текущий mutex; рекомендация — измерить на UE hot-path до включения; решение владельца.')
    add('REQ-3', ['P2-2', 'RV-08'], 'OPEN', 'Канонические счётчики телеметрии отказов',
        'Выбрать RefusedEvents vs RefusedPairEvents и per-side поля; сейчас двойные счётчики и RefusedRequestJ дублирует RefusedRequestAJ.',
        [(MIRROR + '/EXPERIMENTS/IMP2-04B/REQUIRED-FIXES.md', 'REQ-3'), (MIRROR + '/EXPERIMENTS/IMP2-03A/OWNER-DECISIONS.md', 'RV-08')],
        [dict(option='Один канонический RefusedEvents + per-side breakdown', pros='Устраняет двойной учёт; проще телеметрия.', cons='Меняет имена полей/дашборды; нужны тесты.'),
         dict(option='Оставить оба, но явно определить семантику и не суммировать', pros='Совместимость имён.', cons='Риск ошибок интерпретации и дублирования.')],
        ['telemetry schema', '04B contract', 'UE profiling', 'P0/P1 refusal tests'],
        'Влияет на наблюдаемость и диагностику, не на физику.', 'Высокая: поля телеметрии легко переименовать/агрегировать.', 'Да: не блокирует функциональность.',
        'Evidence: двойной счётчик — telemetry-only P2. Рекомендация — один канонический счётчик с per-side полями; можно отложить до интеграции.')
    add('REQ-4', ['P1-1', 'RV-05'], 'OPEN', 'Политика step-invariance / накопления отказа',
        'Равный суммарный запрос может дать разный исход при разбиении: -1000 J Refused, 100×-10 J commits 10 раз, U=0. Решить: принять ограничение или ввести accumulation/debt.',
        [(MIRROR + '/EXPERIMENTS/IMP2-04B/REQUIRED-FIXES.md', 'REQ-4'), (MIRROR + '/EXPERIMENTS/IMP2-03A/OWNER-DECISIONS.md', 'RV-05')],
        [dict(option='Принять как документированное ограничение', pros='Не меняет физику/API; тесты честно переименованы; low risk.', cons='Поведение зависит от размера шага; может быть неожиданно для геймплея.'),
         dict(option='Ввести accumulation/debt для split requests', pros='Больше consistency между шагами.', cons='Меняет физическую семантику/ledger и справедливость C; нет реализации/доказательств.')],
        ['C admission/step scheduler', 'B CanExchange/CommitPairAtomic', 'R-07 refusal ownership', 'REQ-8'],
        'Влияет на физические исходы и fairness; нельзя менять скрыто.', 'Средняя: policy можно gate-нуть, но прошлые результаты/сохранения зависят.', 'Да: текущее поведение документировано и не активировано как invariant.',
        'Evidence показывает отсутствие инварианта; рекомендация — не называть его инвариантом и решить вместе с C fairness/accumulation после моделирования.')
    add('REQ-5', ['RV-06', 'P2-5'], 'OPEN', 'Реконсиляция stale body после Duplicate/restore',
        'После Duplicate/восстановления сохранения тело может быть stale при ledger=applied; нужна durable reconciliation (A).',
        [(MIRROR + '/EXPERIMENTS/IMP2-04B/REQUIRED-FIXES.md', 'REQ-5'), (MIRROR + '/EXPERIMENTS/IMP2-04B/OWNER-DECISIONS.md', 'RV-06')],
        [dict(option='Реконсиляция через durable journal/replay', pros='Сохраняет exactly-once при restore; согласуется с A authority.', cons='Требует A/B интеграции и тестов save/crash.'),
         dict(option='Явно документировать ограничение', pros='Просто и честно.', cons='Восстановленные тела могут расходиться с ledger.')],
        ['REQ-1 durable adapter', 'WMS save/restore', 'REQ-5 replay test', 'REQ-8'],
        'Влияет на корректность после restore.', 'Средняя: reconciliation логика additive, но требует тестов.', 'Да: не блокирует standalone; блокирует production restore claim.',
        'Evidence P2-5 partial; рекомендация — реализовать реконсиляцию через журнал после REQ-1 и проверить crash/restore.')
    add('REQ-6', ['one-shot'], 'OPEN', 'Судьба legacy one-shot API (durability claim)',
        'CommitPairAtomic/CommitAtomic one-shot API коммитит receipt сразу и остаётся non-durable; решить: документировать/удалить дублирующий путь при включении cap.',
        [(MIRROR + '/EXPERIMENTS/IMP2-04B/REQUIRED-FIXES.md', 'REQ-6')],
        [dict(option='Документировать как untagged/non-durable и запретить durable claims', pros='Совместимость существующих вызовов; честная граница.', cons='Старые вызовы остаются без защиты.'),
         dict(option='Удалить/заменить на two-phase во всех вызовах', pros='Единый durable путь.', cons='Ломает legacy callers и тесты; нужно мигрировать все call-sites.')],
        ['new-02 call-sites', 'REQ-1 adapter', 'C admission/cap', 'save compatibility'],
        'Определяет, можно ли включать cap/bound без двойного пути.', 'Средняя: удаление API ломает совместимость; документирование обратимо.', 'Да: legacy default сейчас не требует изменений.',
        'Evidence: one-shot воспроизводит P0-1 при replay. Рекомендация — сохранить с явным non-durable статусом до миграции call-sites; удаление только после тестов.')
    add('REQ-7', [], 'OPEN', 'Старый C6 тест scope-aliasing',
        'driver_imp201b C6_bounded_ledger_fails_closed ожидает 266 различных scope (15/16) и конфликтует с fail-closed scope semantics 04B; решить: обновить или хранить оба.',
        [(MIRROR + '/EXPERIMENTS/IMP2-04B/REQUIRED-FIXES.md', 'REQ-7')],
        [dict(option='Обновить C6 на один scope', pros='Тест соответствует fail-closed семантике; 16/16.', cons='Теряется исторический сигнал старого поведения.'),
         dict(option='Хранить оба теста явно (legacy alias vs fail-closed)', pros='История и новое поведение разделены; прозрачно.', cons='Нужно поддерживать два имени/ожидания.')],
        ['04B scope fail-closed', 'legacy tests', 'evidence archive', 'REQ-8'],
        'Влияет на CI-сигнал, не на production.', 'Высокая: тест-файл легко вернуть/переименовать.', 'Да: не блокирует standalone.',
        'Evidence: одно-scope эквивалент PASS; рекомендация — хранить оба с явными именами или обновить C6 с записью в отчёте; решение владельца/owner B.')
    add('REQ-8', [], 'BLOCKED', 'UE/UHT/Chaos/GPU/Windows проверка call-sites',
        'Реальные UE/UHT/Win64 сборка, Chaos, GPU/D3D12/RTX3060, NTFS/runtime, packaged/manual/soak не выполнялись; без них нельзя подтверждать engine/runtime интеграцию.',
        [(MIRROR + '/EXPERIMENTS/IMP2-04B/REQUIRED-FIXES.md', 'REQ-8'), (MIRROR + '/LIMITATIONS.md', 'UE/GPU')],
        [dict(option='Выполнить полный Win64/UE/GPU/Chaos/soak gate перед merge', pros='Единственный путь к ENGINE_INTEGRATED/UE_RUNTIME_VERIFIED/GPU_VERIFIED.', cons='Требует Windows/UE/GPU и времени; много блокеров.'),
         dict(option='Ограничиться standalone и оставить статусы PARTIAL/NOT_RUN', pros='Честно и доступно в Linux sandbox.', cons='Нельзя включать в игру/заявлять production готовность.')],
        ['Windows/UE GPU environment', 'all A/B/C candidates', 'WMS save/restart tests', 'source baseline reconciliation'],
        'Блокирует любую production активацию; статусы должны остаться NOT_RUN до evidence.', 'Высокая: можно выполнять поэтапно и откатывать неподтверждённые изменения.', 'Да, но production заблокирован.',
        'Evidence отсутствует; рекомендация — не повышать статусы и выполнить gates в порядке CODEX-HANDOFF до включения.')
    add('F4', ['03C-F4'], 'OPEN', 'Streaming rebuild или политика RebuildMaxRecords',
        'RebuildFromRecords остаётся O(N): 200k → +48896 KiB; добавлен opt-in RebuildMaxRecords fail-closed до аллокации. Решить: streaming rebuild или принять cap-политику.',
        [(MIRROR + '/REQUIRED-FIXES.md', 'F4'), (MIRROR + '/EXPERIMENTS/IMP2-04A/OWNER-DECISIONS.md', 'F4')],
        [dict(option='Streaming rebuild (внешний merge с бюджетом CompactBufferBytes)', pros='Ограниченная память для больших журналов; устраняет O(N) пик.', cons='Сложнее код/диск/время; нет реализации/тестов; нужно доказать эквивалентность.'),
         dict(option='Принять RebuildMaxRecords как явную политику (0 = без лимита)', pros='Fail-closed до аллокации; уже реализовано и проверено cap100/N=200.', cons='При cap отказ восстановления; при 0 остаётся O(N) риск памяти/1M.')],
        ['F11 1M/scale measurement', 'CompactBufferBytes policy', 'disk/RAM budget', 'Windows/UE tests'],
        'Влияет на восстановление после потери индекса и memory safety.', 'Средняя: cap опционален; streaming потребует нового кода/тестов.', 'Да: default 0 сохраняет старое поведение; production policy не утверждена.',
        'Evidence: 200k +48896 KiB, cap fail-closed работает. Рекомендация — временно задокументировать cap и собрать VmHWM/cgroup на реалистичном объёме до выбора streaming.')
    add('F6', [], 'OPEN', 'Логический учёт bytes vs RSS-лимит',
        'Очередь ограничена по логическим bytes (Key+Digest+EventId+sizeof), но это не RSS-лимит; решить, достаточно ли документации или нужен enforcement RSS.',
        [(MIRROR + '/REQUIRED-FIXES.md', 'F6'), (MIRROR + '/EXPERIMENTS/IMP2-02A/CONTRACTS.md', 'MaxQueueBytes')],
        [dict(option='Оставить логический учёт и явно документировать', pros='Детерминированный и дешёвый лимит; тесты queue_bounded_bytes проходят.', cons='Реальный RSS/allocator overhead может превышать оценку.'),
         dict(option='Ввести измеряемый RSS/allocator лимит', pros='Более точная защита памяти.', cons='Платформозависимо, сложно и дорого на hot-path; нет реализации.')],
        ['02A worker config', 'F11 memory measurements', 'Windows/UE allocator', 'target 1.81 GiB'],
        'Влияет на реальное потребление памяти и backpressure.', 'Высокая: документация/проверка легко обратимы.', 'Да: текущий лимит уже работает; можно отложить детализацию.',
        'Evidence: RSS delta 7260 KiB при 28161 durable, но payload-limited. Рекомендация — измерить peak RSS под полной очередью на целевом объёме; пока честно называть логическим лимитом.')
    add('F7', [], 'OPEN', 'Уникальные temp-имена и очистка stale temp',
        'Сейчас temp-файл содержит только pid; stale temp после crash не очищается в Open().',
        [(MIRROR + '/REQUIRED-FIXES.md', 'F7'), (MIRROR + '/EXPERIMENTS/IMP2-03C/REPORT.md', 'Path + ".tmp." + pid')],
        [dict(option='Использовать pid+seq и чистить stale temp в Open()', pros='Устраняет коллизии/мусор после crash; low risk.', cons='Нужно аккуратно не удалить активный temp другого процесса/lock.'),
         dict(option='Оставить как есть', pros='Ничего не менять.', cons='Риск коллизии/накопления temp; production hygiene issue.')],
        ['platform locking 02A#3', 'crash recovery tests', 'Windows file semantics'],
        'Влияет на crash-recovery и диск; не меняет семантику durable записей.', 'Высокая: локальная правка с тестами.', 'Да: не блокирует standalone, но нужно до production.',
        'Evidence F7 OPEN; рекомендация — реализовать pid+seq/cleanup с тестами stale/активный temp до production.')
    add('F8', [], 'OPEN', 'Статус committed/compaction degraded при auto-compact fail',
        'Flush возвращает false после уже committed батча, если auto-compact не удался; батч возвращается в RetryQueue как retryable, что может привести к повторной обработке.',
        [(MIRROR + '/REQUIRED-FIXES.md', 'F8'), (MIRROR + '/EXPERIMENTS/IMP2-03C/REPORT.md', 'auto-compact')],
        [dict(option='Ввести отдельный статус «committed, compaction degraded» и не возвращать в retry', pros='Не смешивает committed с ошибкой I/O; предотвращает лишние повторы.', cons='Меняет API/состояния и тесты; нужны новые статусы.'),
         dict(option='Оставить как есть', pros='Совместимость.', cons='Риск повторной обработки/ложного retryable; F8 OPEN.')],
        ['04A worker state machine', 'F1 duplicate-only semantics', 'F4/F9', 'Windows/UE tests'],
        'Влияет на повторную обработку после сбоя компактификации.', 'Средняя: enum/статус additive, но callers должны обработать.', 'Да: auto-compact сейчас default false; открыто для решения.',
        'Evidence 03C P1 auto-compact; рекомендация — явный статус degraded до включения auto-compact.')
    add('F9', [], 'OPEN', 'Полная синхронизация Stats и TSan',
        'Stats() отдаёт копию под mutex, но часть worker-счётчиков пишется вне mutex; TSan для этого пути не перезапускался.',
        [(MIRROR + '/REQUIRED-FIXES.md', 'F9'), (MIRROR + '/EXPERIMENTS/IMP2-04A/REPORT.md', 'F9')],
        [dict(option='Синхронизировать все счётчики (atomic/mutex snapshot) и прогнать TSan', pros='Устраняет data race/рассинхрон телеметрии.', cons='Может добавить overhead; надо выбрать atomic vs snapshot.'),
         dict(option='Оставить copy-under-mutex с известным ограничением', pros='Нет изменений.', cons='Data race остаётся; нельзя заявлять thread-safe stats.')],
        ['worker threads', 'TSan environment', 'UE profiling', 'REQ-8'],
        'Влияет на телеметрию/потокобезопасность, не на durable логику напрямую.', 'Высокая: локальные изменения счётчиков.', 'Да: телеметрия некритична для базовой функциональности.',
        'Evidence F9 PARTIAL; рекомендация — завершить синхронизацию и TSan до production telemetry.')
    add('F10', [], 'OPEN', 'Windows MSVC/UE build, NTFS и lock policy',
        'POSIX backend покрыт standalone, Windows — только syntax shim; CreateHardLinkW требует NTFS, MoveFileExW/LockFileEx и directory durability не проверены; лимит/политика lock открыта.',
        [(MIRROR + '/REQUIRED-FIXES.md', 'F10'), (MIRROR + '/EXPERIMENTS/IMP2-02A/OWNER-DECISIONS.md', 'Windows-путь')],
        [dict(option='Требовать NTFS и hardlink no-overwrite', pros='Строгая атомарная публикация без перезаписи; соответствует POSIX link.', cons='Не работает на FAT/ReFS; нужно документировать/проверять том.'),
         dict(option='Альтернативный no-overwrite путь MoveFileExW без REPLACE + проверка', pros='Шире поддержка файловых систем.', cons='Гонки/атомарность нужно доказывать; нет реализации/тестов.'),
         dict(option='Advisory lock vs жёсткий эксклюзивный lock в Open()', pros='Advisory проще/менее ломает.', cons='Второй процесс может повредить индекс; hard lock безопаснее, но требует политики.')],
        ['F10/03C-F10', '02A#2 Windows publish', '02A#3 locks', 'Windows/UE environment', 'F6/F7'],
        'Полностью блокирует Windows production/UE интеграцию до реальной сборки/тестов.', 'Средняя: путь публикации/локи можно менять, но формат/поведение надо тестировать.', 'Да, но Windows/UE кандидаты остаются NOT_RUN.',
        'Evidence: только POSIX runtime + shim; рекомендация — начать с Win64 MSVC/UHT compile, затем NTFS hardlink/lock/replace тесты, потом выбрать политику по результатам.')
    add('F11', [], 'OPEN', 'Дизайн 1M/10M эксперимента worker',
        '04A 1M прогон: 1 000 000 попыток Enqueue → queued/durable 28 161, refused 971 839 (97.18%), queue cap 8192, enqueue 563.65 ms, drain 314.74 ms, rss +7260 KiB; это 1M submission attempts, не 1M durable.',
        [(MIRROR + '/EXPERIMENTS/IMP2-04A/REPORT.md', 'F11'), (MIRROR + '/RAW-LOGS/IMP2-04A/LOGS/test_02a_1m_on_04a.log', 'MEASURE N=1000000'), (MIRROR + '/EXPERIMENTS/IMP2-04A/CODE/test_imp2_02a.cpp', 'Wc.MaxQueueRecords = 8192')],
        [dict(option='Провести retry-loop эксперимент: повторять QueueFull тем же key до N accepted/durable', pros='Проверяет реальную пропускную способность/backpressure и caller contract F5; отделяет очередь от durability.', cons='Дольше/дороже; нужны критерии времени/памяти и логирование QueueFullCount/QueueFullBytes.'),
         dict(option='Оставить как предельный throughput/backpressure тест', pros='Уже есть; показывает bounded queue и отказ.', cons='Не доказывает 1M durable; 28161 admitted нельзя выдавать за 1M.')],
        ['F5 caller-retry contract', 'F6 bytes/RSS accounting', 'queue cap 8192/Batch512', 'F4 rebuild O(N)', '1M/10M scale environment'],
        'Выводы о производительности/памяти нельзя делать из refused=97% без интерпретации; future experiment нужен для production-scale gate.',
        'Высокая: тест-харнесс можно менять без изменения production API.', 'Да: текущие результаты сохранены как честный частичный эксперимент.',
        'Классификация: отказы ожидаемы для bounded queue/backpressure (не дефект durability); эксперимент недостаточен для 1M durable. Рекомендация — новый тест с retry-loop и раздельным учётом QueueFullCount/Bytes, durable=N, VmHWM/cgroup, временем и soak/10M.')
    add('02A#1', ['01A#1', 'orphan'], 'OPEN', 'Политика orphan-сегментов',
        'Open() fail-closed при orphan-сегментах без манифеста; auto-adopt не включён. Варианты: требовать RebuildFromRecords, авто-rebuild при журнале или удалять orphan.',
        [(MIRROR + '/EXPERIMENTS/IMP2-02A/OWNER-DECISIONS.md', 'Orphan policy'), (MIRROR + '/EXPERIMENTS/IMP2-01A/OWNER-DECISIONS.md', 'Orphan/rebuild')],
        [dict(option='Явный RebuildFromRecords(journal) (текущий)', pros='Fail-closed, нет скрытого восстановления; journal authority.', cons='Требует ручного/операторского действия.'),
         dict(option='Авто-rebuild при наличии журнала', pros='Удобнее после crash.', cons='Сложнее доказать эквивалентность/отсутствие second authority.'),
         dict(option='Удалять orphan', pros='Нет мусора.', cons='Потеря не подтверждённых записей; риск для durability.')],
        ['A journal/FWsEventLog', 'WMS recovery flow', 'Windows/UE tests'],
        'Влияет на восстановление после crash и сохранность данных.', 'Средняя: политику можно изменить, но уже принятые orphan-файлы требуют миграции.', 'Да: fail-closed безопасен по умолчанию.',
        'Evidence: fail-closed тесты проходят; рекомендация — оставить explicit rebuild/operator flow до доказательств авто-восстановления.')
    add('02A#4', [], 'OPEN', 'Backpressure-политика потребителя',
        'При QueueFullCount/Bytes выбирать: блокировать hot-path, возвращать отказ (сейчас), или расширять очередь; влияет на C admission/debt.',
        [(MIRROR + '/EXPERIMENTS/IMP2-02A/OWNER-DECISIONS.md', 'Backpressure-политика')],
        [dict(option='Неблокирующий отказ + caller retry (сейчас)', pros='Нет frame hitch/блокировки; F5 тест 2000/2000 с retry; 1M показывает bounded queue.', cons='Нужна дисциплина вызова; untagged callers могут терять/не повторять.'),
         dict(option='Блокировать hot-path', pros='Не теряет запросы.', cons='Риск frame hitch/дедлока; противоречит цели сохранения отзывчивости.'),
         dict(option='Расширять очередь', pros='Меньше отказов.', cons='Растёт память/RSS; нет bound; противоречит bounded design.')],
        ['C admission/debt', 'F6 bytes accounting', 'F11 retry experiment', 'game-thread latency target'],
        'Влияет на latency/память и потерю событий; ключевая интеграционная политика.', 'Средняя: политика вызова меняет поведение, но API отказ уже есть.', 'Да: текущий отказ не активирует production; можно решать после замеров.',
        'Evidence: 1M показал 97% отказов при bounded queue, F5 retry работает. Рекомендация — сохранить неблокирующий отказ + обязательный caller-retry и явно определить call-sites; не расширять очередь без memory-бюджета.')
    add('02A#5', ['01A#5', 'wiring'], 'BLOCKED', 'Wiring FPersistWorker/RebuildFromRecords в WMS/FWsEventLog',
        'Worker/RebuildFromRecords не включены в production FWsEventLog/WMS; нужен Windows build и решение точки вызова.',
        [(MIRROR + '/EXPERIMENTS/IMP2-02A/OWNER-DECISIONS.md', 'Wiring'), (MIRROR + '/EXPERIMENTS/IMP2-04A/REQUIRED-FIXES.md', 'F5')],
        [dict(option='Поэтапно встроить worker/rebuild в WMS save path после Windows/UE gate', pros='Единственный путь к реальной durability; тесты save/restart/crash можно писать.', cons='Требует Windows/UE, интеграции A/B/C, миграции/совместимости.'),
         dict(option='Оставить standalone кандидатом', pros='Нет риска production.', cons='Не решает реальную WMS durability; статус остаётся RESEARCH_PROTOTYPE/PARTIAL.')],
        ['REQ-8 Windows/UE build', 'WMS save/restart/crash', 'REQ-1 durable adapter', 'current mirror 877a84ad WMS reconciliation'],
        'Блокирует интеграцию durability; не менять production без owner/Codex.', 'Средняя: можно внедрять за флагом/wiring, откат сложнее после изменения save path.', 'Да: standalone не влияет на игру.',
        'Evidence: WMS wiring отсутствует (04A limitations). Рекомендация — не включать до Win64/UE тестов и отдельного плана WMS integration.')
    add('02A#6', ['01A#3', '01A#4', '01A#6'], 'OPEN', 'Superseded generations, CompactBufferBytes и формат манифеста v1',
        'Старые сегменты остаются до ack следующего Open(); цель CompactBufferBytes=32 MiB не утверждена; строки superseded добавлены в манифест v1 — нужна ли новая версия/совместимость.',
        [(MIRROR + '/EXPERIMENTS/IMP2-01A/OWNER-DECISIONS.md', 'superseded'), (MIRROR + '/EXPERIMENTS/IMP2-02A/OWNER-DECISIONS.md', 'superseded')],
        [dict(option='Оставить текущее поведение v1 и подтвердить политику', pros='Совместимость с существующим форматом; crash-safe old/new generations.', cons='Нужны внешние GC/инструменты, учитывающие superseded; дисковая цена.'),
         dict(option='Новая версия манифеста/формата', pros='Явная семантика/возможность изменить GC.', cons='Требует миграции/совместимости; нет реализации.')],
        ['disk amplification 01A#2', 'F4/F7/F8', 'WMS recovery', 'Windows/UE tests'],
        'Влияет на совместимость индекса и дисковое пространство.', 'Средняя: формат манифеста менять рискованно; поведение GC можно настраивать.', 'Да: текущий v1 работает, production default не активирован.',
        'Evidence: superseded-поколения покрыты тестами; рекомендация — сохранить v1 с явными compatibility/GC тестами, 32 MiB оставить configurable до замеров.')
    add('01A#2', [], 'OPEN', 'Дисковая амплификация компактификации и fan-in',
        'На 1M: 15 passes и 454 MiB диска; нужно решить: принять цену или ввести каскадный merge/fan-in 16–32/отложенную компактификацию.',
        [(MIRROR + '/EXPERIMENTS/IMP2-01A/OWNER-DECISIONS.md', 'амплификация')],
        [dict(option='Принять текущую цену', pros='Код проверен, O(N/64) RAM; проще.', cons='454 MiB на 1M и 15 проходов могут быть дороги на целевом диске/IO.'),
         dict(option='Каскадный merge/fan-in 16–32 или отложенная компактификация', pros='Меньше проходов/диска.', cons='Меняет RAM/диск/латентность; нужны новые benchmark/тесты эквивалентности.')],
        ['CompactBufferBytes 32 MiB', 'F4 rebuild O(N)', 'F7 temp', 'F11 scale'],
        'Влияет на производительность/диск, не на логическую корректность.', 'Средняя: параметры можно настроить, но алгоритм меняет тесты/бенчмарки.', 'Да: текущее поведение работает и не активировано в production.',
        'Evidence: 1M 15 passes/454 MiB, RSS bounded. Рекомендация — выбрать fan-in/порог по дисковому/временному бюджету после benchmark на целевом объёме.')
    add('02C#1', ['01C#1', '04C#2', 'bound-enable'], 'OPEN', 'Включение ResidentBound/ServiceBudgetCap и величина N',
        'SetResidentBound(N)/SetServiceBudgetCap по умолчанию OFF; для включения нужен retry-путь у потребителя (SliceRouter.cpp:113 игнорирует возврат Request) и выбранное N.',
        [(MIRROR + '/EXPERIMENTS/IMP2-02C/OWNER-DECISIONS.md', 'SetResidentBound'), (MIRROR + '/EXPERIMENTS/IMP2-04C/REQUIRED-FIXES.md', 'SliceRouter')],
        [dict(option='Оставить default OFF', pros='Нет риска потери wake-запросов; все текущие тесты/поведение сохранены.', cons='Bound memory не достигнут в production.'),
         dict(option='Включить после SliceRouter retry и регрессий', pros='Ограничение resident frontier; 0/5000 lost после 04C fix.', cons='Rewalk +698/5000 repeats; нужен retry-путь и решение N; риск fairness/CPU.')],
        ['P2-2 SliceRouter retry', '04C P0-1 rewalk vs cursor', 'P1-4 enqueue cap', 'REQ-8 UE tests'],
        'Влияет на память, CPU, fairness и потерю wake events.', 'Средняя: флаг OFF/ON, но после включения меняется поведение/производительность.', 'Да: default OFF безопасен; решение можно отложить.',
        'Evidence: default OFF, 04C fix 0/5000 lost but repeat overhead; рекомендация — не включать до SliceRouter retry и целевого fairness/UE теста.')
    add('P2-2', [], 'BLOCKED', 'SliceRouter retry путь для bounded frontier',
        'SliceRouter.cpp:113 игнорирует Request; при включённом bound запрос может потеряться. Нужен retry-цикл до включения bound (cross-owner C).',
        [(MIRROR + '/EXPERIMENTS/IMP2-04C/REQUIRED-FIXES.md', 'SliceRouter'), (MIRROR + '/EXPERIMENTS/IMP2-03B/OWNER-DECISIONS.md', 'rev-P2-2')],
        [dict(option='Добавить retry-путь в SliceRouter', pros='Устраняет P0-риск при включении bound; сохраняет wake requests.', cons='Cross-owner изменение; нужны UE/Windows тесты и интеграция.'),
         dict(option='Оставить bound OFF', pros='Безопасно сейчас.', cons='Функциональность bound не доступна production.')],
        ['current mirror TerraWakeCascade.h/SliceRouter.cpp changes', '04C candidate', 'REQ-8 UE tests'],
        'Блокер production bound/frontier интеграции.', 'Средняя: retry-код локальный, но меняет управление wake.', 'Да: default OFF.',
        'Evidence: 03B/04C BLOCKED; рекомендация — добавить retry + тест на отказ до любого bound enable.')
    add('P1-4', [], 'OPEN', 'Cap на enqueues и fairness/starvation',
        'SetServiceBudgetCap ограничивает services, не enqueues; на bound64 max_accepted_per_drain=64, на 200k=127; cap enqueues не введён, меняет fairness/budget.',
        [(MIRROR + '/EXPERIMENTS/IMP2-03B/OWNER-DECISIONS.md', 'rev-P1-4'), (MIRROR + '/EXPERIMENTS/IMP2-04C/REQUIRED-FIXES.md', 'P1-4')],
        [dict(option='Ввести cap enqueues на Drain', pros='Реальный O(1) по работе и предсказуемая стоимость drain.', cons='Может изменить fairness/starvation; нужен отдельный тест и пересмотр debt.'),
         dict(option='Документировать реальную границу O(Budget×Bound)', pros='Не меняет текущую fairness.', cons='CPU на Drain растёт с Bound; нужна валидация на целевом масштабе.')],
        ['C bound enable', '04C rewalk', 'fairness/starvation test', 'REQ-4 debt'],
        'Влияет на fairness и CPU-стоимость bounded режима.', 'Средняя: cap можно добавить позже, меняет результаты timing.', 'Да: default OFF и текущая граница документируема.',
        'Evidence: 64/127 accepted; рекомендация — сначала fairness/starvation тест и явная граница, затем решать cap enqueues.')
    add('04C#1', ['P0-1-shape', 'rewalk-vs-cursor'], 'OPEN', 'Stale ResumeBits fix: rewalk или per-edge bit cursor',
        '04C исправил stale bits на copy/rewalk: 0/5000 lost, но +698/5000 repeat enqueues; альтернатива per-edge bit cursor не реализована.',
        [(MIRROR + '/EXPERIMENTS/IMP2-04C/OWNER-DECISIONS.md', 'P0-1'), (MIRROR + '/EXPERIMENTS/IMP2-04C/LIMITATIONS.md', 'rewalk')],
        [dict(option='Принять rewalk', pros='Простая правка; 0/5000 lost, 0/5000 CountLost false positives; уже в 04C.', cons='Повторные enqueue/services (698/5000), цена CPU; формулировка served-once изменена.'),
         dict(option='Реализовать per-edge bit cursor', pros='Потенциально 0 повторных обходов/строгий учёт per-edge.', cons='Сложнее, новый код без тестов/бенчмарков; риск новых ошибок.')],
        ['P1-4 enqueue cap/fairness', 'P2-2 SliceRouter retry', 'bound enable', 'memory/CPU budget'],
        'Влияет на CPU/fairness и корректность wake bits при включённом bound.', 'Средняя: реализацию можно заменить, но состояние/формат курсора надо мигрировать/тестировать.', 'Да: bound default OFF, текущий rewalk не активен в production.',
        'Evidence: rewalk устраняет потерю, но создаёт накладные расходы; рекомендация — выбрать по требованиям fairness/CPU после тестов; пока bound держать OFF.')
    add('02C#3', [], 'OPEN', 'Remote-continuity интеграция в движок',
        'В IMP2 C реальный движковый call-site для политики remote-continuity не найден; нужно ли интегрировать C12 в движок (A/B/owner).',
        [(MIRROR + '/EXPERIMENTS/IMP2-02C/OWNER-DECISIONS.md', 'Remote-continuity')],
        [dict(option='Оставить MODEL_ONLY', pros='Нет риска изменений движка; модель изучена.', cons='Remote progression не влияет на runtime.',),
         dict(option='Найти call-site и интегрировать после UE/Windows тестов', pros='Проверка политики на реальном мире.', cons='Требует анализа движка, Windows/UE, новых тестов.')],
        ['WGS remote simulation', 'ARS/governor', 'REQ-8 UE environment'],
        'Влияет на remote simulation/runtime, не на standalone parity.', 'Средняя: интеграция меняет runtime, откат через флаг возможен.', 'Да: отдельное исследование/интеграция.',
        'Evidence: call-site не найден; рекомендация — провести поиск/анализ в UE (Windows) или оставить MODEL_ONLY до появления требования.')
    add('02C#4', [], 'OPEN', 'ARS/governor MODEL_ONLY правила',
        'C не владеет ARS/governor; подтвердить, что MODEL_ONLY правила (ARS sort/defer, governor ladder/VfxCapScale) соответствуют намерению.',
        [(MIRROR + '/EXPERIMENTS/IMP2-02C/OWNER-DECISIONS.md', 'ARS/governor')],
        [dict(option='Подтвердить модели как эталон для будущей интеграции', pros='Сохраняет владение A/B/owner; нет скрытых изменений.', cons='Требует сверки с реальным ARS/governor кодом.'),
         dict(option='Пересмотреть/интегрировать', pros='Приближает к production.', cons='Вне зоны C и без UE evidence; риск конфликта.')],
        ['ARS owner', 'governor/SimLoad', 'vis/VFX cap', 'REQ-8'],
        'Определяет будущую интеграцию remote/ARS/visual, не текущую физику.', 'Высокая: модели легко изменить, runtime интеграция сложнее.', 'Да: пока MODEL_ONLY.',
        'Evidence: только MODEL_ONLY; рекомендация — подтвердить соответствие намерению владельца и не заявлять runtime.')
    add('02C#2', ['01C#3'], 'OPEN', 'Лимит размера графа V/Edges',
        'Сейчас O(V) fixed arrays Resize, отдельного лимита на V/Edges нет; нужен ли лимит и какой.',
        [(MIRROR + '/EXPERIMENTS/IMP2-02C/OWNER-DECISIONS.md', 'размер графа'), (MIRROR + '/EXPERIMENTS/IMP2-01C/OWNER-DECISIONS.md', 'размер графа')],
        [dict(option='Оставить без жёсткого лимита с O(V) массивами', pros='Гибкость; тесты 200k/5000 проходят.', cons='Память растёт O(V), нет fail-closed cap на аномальный граф.'),
         dict(option='Ввести лимит/проверку V/Edges', pros='Защита памяти/fail-closed.', cons='Нужно выбрать N и обработать отказ; может ограничить легитимные миры.')],
        ['FMemoryReport payload bytes', 'bound/frontier', 'memory budget 1.81 GiB'],
        'Влияет на память/устойчивость к большим графам.', 'Высокая: проверку/лимит легко добавить/настроить.', 'Да: текущие миры работают; production bound OFF.',
        'Evidence: payload bound не total; рекомендация — измерить реальные V/Edges и memory на целевом мире, затем выбрать cap.')
    add('02C#5', ['01C#4', 'journal-overflow'], 'OPEN', 'Durable overflow контракт с A',
        'Второй journal/durable overflow не создавался; нужен ли контракт между C bounded admission и A durable journal (refused → caller retry → journal).',
        [(MIRROR + '/EXPERIMENTS/IMP2-02C/OWNER-DECISIONS.md', 'Durable overflow'), (MIRROR + '/EXPERIMENTS/IMP2-04C/OWNER-DECISIONS.md', 'Durable overflow')],
        [dict(option='Определить контракт refused→caller retry→journal', pros='Согласует backpressure с durability; закрывает путь потерь.', cons='Cross-owner работа и тесты; нужен дизайн очереди/дедлайна.'),
         dict(option='Не создавать, оставить раздельные контуры', pros='Просто.', cons='Возможна потеря/неопределённость между admission и journal; нельзя заявлять end-to-end durability.')],
        ['A journal', 'C admission', 'F5 caller retry', '02A#4 backpressure'],
        'Блокирует end-to-end durability под нагрузкой.', 'Средняя: дизайн нового контракта, но без ломки формата.', 'Да: standalone кандидаты не активированы.',
        'Evidence: 1M showed queue refusal, F5 retry works separately; рекомендация — формализовать контракт до интеграции с WMS/journal.')
    add('02C#6', ['01C#5'], 'OPEN', 'Порог насыщения/телеметрии счётчиков',
        'MaxResidents/DeferredEdges и счётчики C: evidence насыщения отсутствует; решить, оставить как есть или задать порог/алерт.',
        [(MIRROR + '/EXPERIMENTS/IMP2-02C/OWNER-DECISIONS.md', 'Saturation'), (MIRROR + '/EXPERIMENTS/IMP2-01C/OWNER-DECISIONS.md', 'MaxResidents')],
        [dict(option='Оставить телеметрию без порога', pros='Нет ложных алертов; данные собираются.', cons='Проблемы насыщения можно не заметить в runtime.'),
         dict(option='Задать порог/алерт после замеров', pros='Раннее обнаружение деградации.', cons='Нужны evidence/настройка порога и интеграция мониторинга.')],
        ['telemetry schema', 'P1-4 bounds', 'F9 Stats sync', 'UE profiling'],
        'Влияет на наблюдаемость, не на логику.', 'Высокая: порог/алерт настраивается.', 'Да: не блокирует.',
        'Evidence отсутствует; рекомендация — собрать распределение MaxResidents/DeferredEdges на целевом мире, затем выбрать порог.')
    add('statuses', ['publication-policy'], 'POLICY_PROPOSED', 'Повышение статусов кандидатов в KB',
        'Зафиксировать, что автономные standalone PASS не повышают статусы до ENGINE_INTEGRATED/UE_RUNTIME_VERIFIED/GPU_VERIFIED; повышение возможно только после реальных UE/Windows/GPU/Chaos проверок и owner acceptance.',
        [(MIRROR + '/LIMITATIONS.md', 'UE/GPU'), (MIRROR + '/OWNER-SUMMARY-RU.md', 'UE/GPU/Chaos NOT_RUN')],
        [dict(option='Принять строгое разделение (текущее поведение KB2)', pros='Нет ложных заявлений; статусы честные; совместимо с KB1.', cons='Кандидаты остаются PARTIAL/STANDALONE_TESTED до ручных/UE проверок.'),
         dict(option='Иное правило', pros='Может ускорить интеграцию.', cons='Нет доказательств; риск ложного повышения; требуется отдельная миграция статусов.')],
        ['REQ-8', 'owner acceptance', 'KB2 status mapping'],
        'Влияет на доверие/интеграцию и отображение статусов.', 'Высокая: политика документооборота обратима.', 'Да: текущее разделение уже действует.',
        'Evidence: все IMP2/SPF проверки standalone/isolated. Рекомендация — сохранить строгое разделение до реальных UE/GPU/Windows evidence; это не решение владельца об интеграции.')
    return D


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--full-db', type=Path, default=HOME / 'knowledge.sqlite')
    ap.add_argument('--portable-db', type=Path, required=True)
    ap.add_argument('--out', type=Path, default=HOME)
    o = ap.parse_args()
    out = o.out
    imp = load(ROOT / 'knowledge/imp2-import.json')
    inv = load(ROOT / MIRROR / 'ARCHIVE-INVENTORY.json')
    # owner decisions
    decisions = decisions_data()
    status_counts = Counter(d['status'] for d in decisions)
    dd = dict(schema_version=1, campaign='TERRALAB-KNOWLEDGE-BASE-2', generated_from='IMP2 archive sources',
              status_policy='Все записи требуют решения владельца; applied_in_production=false; рекомендации не являются решениями.',
              counts=dict(total=len(decisions), by_status=dict(status_counts)), decisions=decisions)
    write(out / 'OWNER-DECISIONS.json', dd)
    md = ['# OWNER-DECISIONS-RU — решения владельца по IMP2/KB2', '',
          f'Всего записей: **{len(decisions)}**; статусы: ' + ', '.join(f'{k}={v}' for k, v in sorted(status_counts.items())) + '.',
          'Ни одно решение здесь не принято агентом и не применено в production. Для каждой записи указан первичный источник (путь/строка/SHA256), варианты, последствия и рекомендация только при наличии evidence.', '']
    for d in decisions:
        md.append(f"## {d['id']} — {d['title']} [{d['status']}]")
        if d['aliases']: md.append(f"Aliases: {', '.join(d['aliases'])}")
        md.append(f"- **Суть:** {d['essence']}")
        for s in d['primary_sources']:
            md.append(f"- **Источник:** `{s['path']}`:{s['line']} (sha256 `{s['sha256']}`)")
        md.append('- **Варианты:**')
        for opt in d['options']:
            md.append(f"  - {opt['option']} — pro: {opt['pros']} con: {opt['cons']}")
        md.append(f"- **Зависимости:** {'; '.join(d['dependencies'])}")
        md.append(f"- **Последствия:** {d['consequences']}")
        md.append(f"- **Обратимость:** {d['reversibility']}")
        md.append(f"- **Можно отложить:** {d['deferability']}")
        md.append(f"- **Рекомендация (не решение):** {d['recommendation_if_evidence']}")
        md.append('')
    (out / 'OWNER-DECISIONS-RU.md').write_text('\n'.join(md) + '\n', encoding='utf-8')

    # portable coverage
    def db_stats(path):
        c = connect(path)
        try:
            def one(sql, args=()):
                return c.execute(sql, args).fetchone()[0]
            kinds = {r[0]: r[1] for r in c.execute("SELECT kind,count(*) FROM facts JOIN sources USING(sid) WHERE sources.active=1 GROUP BY kind ORDER BY kind")}
            origins = {r[0]: r[1] for r in c.execute("SELECT origin,count(*) FROM sources WHERE active=1 GROUP BY origin")}
            conflicts = c.execute('SELECT count(*) FROM conflicts').fetchone()[0]
            stale = c.execute("SELECT count(*) FROM evidence WHERE validity LIKE 'stale-%'").fetchone()[0]
            integrity = c.execute('PRAGMA integrity_check').fetchone()[0]
            fk = len(c.execute('PRAGMA foreign_key_check').fetchall())
            imp2 = c.execute("SELECT count(*) FROM facts WHERE kind<>'documents' AND sid IN (SELECT sid FROM sources WHERE path='knowledge/imp2-import.json' AND active=1)").fetchone()[0]
            paths = {r[0] for r in c.execute('SELECT path FROM sources WHERE active=1')}
            return dict(bytes=Path(path).stat().st_size, active_sources=one('SELECT count(*) FROM sources WHERE active=1'), origins=origins,
                        kinds=kinds, conflicts=conflicts, stale=stale, integrity=integrity, foreign_key_violations=fk,
                        import_fact_count=imp2, has_imp2_import='knowledge/imp2-import.json' in paths,
                        has_mirror_inventory=(MIRROR + '/ARCHIVE-INVENTORY.json') in paths,
                        has_spf_parity='project/External/SPF/Evidence/thermal-bridge-parity.json' in paths,
                        schema=c.execute('PRAGMA user_version').fetchone()[0], fts=one("SELECT value FROM meta WHERE key='search'"))
        finally:
            c.close()
    full = db_stats(o.full_db); port = db_stats(o.portable_db)
    gaps = []
    for k in sorted(set(full['kinds']) | set(port['kinds'])):
        if full['kinds'].get(k, 0) != port['kinds'].get(k, 0):
            gaps.append(dict(kind=k, full=full['kinds'].get(k, 0), portable=port['kinds'].get(k, 0), missing=full['kinds'].get(k, 0) - port['kinds'].get(k, 0)))
    pc = dict(schema_version=1, baseline=PRODUCTION,
              full=full, portable=port, knowledge_parity=dict(
                  imp2_facts_full=full['import_fact_count'], imp2_facts_portable=port['import_fact_count'],
                  imp2_all_present=full['import_fact_count'] == port['import_fact_count'] == 180,
                  conflicts_full=full['conflicts'], conflicts_portable=port['conflicts'], conflicts_preserved=full['conflicts'] == port['conflicts'] == 7,
                  stale_zero=full['stale'] == port['stale'] == 0,
                  mirror_inventory_in_portable=port['has_mirror_inventory'], spf_parity_in_portable=port['has_spf_parity']),
              count_gaps=gaps,
              explicit_gaps=[
                  dict(gap='local-origin sources', count=full['origins'].get('local', 0), portable=0,
                       explanation='Local research/raw logs and KB1 extra tree are not in Git/mirror and intentionally excluded by portable.py allowlist.',
                       how_to_obtain='Only on the owner machine from the original local extra tree: build_index.py --root <pinned mirror> --extra <local_extra> --db full.sqlite; otherwise use portable DB summaries and query.py over portable facts.'),
                  dict(gap='mirror documents outside portable allowlist', count=full['origins'].get('mirror', 0) - port['origins'].get('mirror', 0), portable=0,
                       explanation='Full mirror includes project/External/SPF, research folders and full project source not all needed for typical Haiku contexts.',
                       how_to_obtain='Clone pinned GitHub cloud-lab commit and run python build_index.py --root <clone> --db mirror.sqlite (or portable.py for the curated allowlist).'),
                  dict(gap='KB1 local contracts/decisions/tests/tasks', count=full['kinds'].get('contracts', 0) - port['kinds'].get('contracts', 0),
                       explanation='Portable retains the current curated Knowledge Base contract/owner/task set and all IMP2/SPF facts; historical local contracts/decisions remain in full DB.',
                       how_to_obtain='Use full DB locally if available; for published context rely on portable curated contracts+IMP2 facts and request a larger context via bootstrap/build_context.'),
                  dict(gap='large full DB not in Git', count=full['bytes'], portable=port['bytes'],
                       explanation='412 MB full DB is intentionally not committed to Git; portable DB 45 MB is the distributable artifact and is rebuilt from pinned mirror + allowlist.'),
              ],
              access_methods=[
                  'Portable archive TERRALAB-KNOWLEDGE-BASE-2-FINAL.zip contains portable knowledge.sqlite and tools; bootstrap_kb2.py verifies SHA256 offline.',
                  'For local full DB: git clone pinned mirror + local extra if available; run build_index.py --root <mirror> --extra <extra> --db full.sqlite; validate.py --strict.',
                  'Never load full DB into an LLM context: use query.py/bootstrap/build_context.py with MICRO/SMALL/STANDARD/EXTENDED/CUSTOM profiles.'],
              measured=dict(full_db_bytes=full['bytes'], portable_db_bytes=port['bytes'],
                            portable_sources=port['active_sources'], full_sources=full['active_sources']))
    write(out / 'PORTABLE-COVERAGE.json', pc)

    # enrich frontier
    fr = load(out / 'RESEARCH-FRONTIER.json') or {}
    enrich = {
        'imp2-frontier:wire-durable-adapter': dict(category='partially_explored', confidence='high',
            evidence=['04B IDurableReceiptAdapter seam tests 19/19', '03A P0-2 cross-restart repro'],
            prerequisites=['A journal FWsEventLog API', 'B adapter seam', 'Windows/UE save/restart tests'],
            dependencies=['REQ-1', 'RV-02', 'new-01', 'REQ-5'],
            acceptance_criteria=['Crash after reserve/write/restart replays once', 'No second authority', 'WMS save/restart/crash tests pass'],
            required_environment='Windows/UE + Linux standalone tests'),
        'imp2-frontier:untagged-ftxnkey': dict(category='unexplored', confidence='medium',
            evidence=['03A P1-2 untagged path has no guard', 'RuneFieldSI.h:17, MaterialContactReactions.cpp:327, RunePhysicsWorldSubsystem.cpp:615'],
            prerequisites=['approved two-phase/commit API', 'call-site ownership', 'UE build'],
            dependencies=['new-02', 'RV-01', 'REQ-8'], acceptance_criteria=['All three call-sites pass stable FTxnKey', 'duplicate replay does not double-apply', 'legacy tests pass'],
            required_environment='Windows/UE/Chaos tests'),
        'imp2-frontier:streaming-rebuild': dict(category='partially_explored', confidence='medium',
            evidence=['04A F4: RebuildMaxRecords opt-in fail-closed', '200k +48896 KiB without cap'],
            prerequisites=['memory budget', 'disk merge benchmark', 'fault-injection equivalence tests'],
            dependencies=['F4', 'F11', 'CompactBufferBytes'], acceptance_criteria=['1M rebuild bounded by explicit budget', 'byte-identical/index-equivalent recovery', 'VmHWM/cgroup measured'],
            required_environment='Linux sandbox for rebuild; Windows/UE runtime later'),
        'imp2-frontier:per-edge-cursor': dict(category='partially_explored', confidence='medium',
            evidence=['04C rewalk 0/5000 lost bits, +698/5000 repeat enqueues', '03B stale ResumeBits repro'],
            prerequisites=['per-edge cursor state design', 'differential 5000-case oracle', 'memory measurement'],
            dependencies=['04C#1', 'P1-4', 'P2-2'], acceptance_criteria=['0/5000 lost bits', '0 repeat services or documented bound', 'O(V+E) bounded state'],
            required_environment='Linux sandbox; UE scheduler tests later'),
        'imp2-frontier:slicerouter-retry': dict(category='blocked', confidence='high',
            evidence=['SliceRouter.cpp:113 ignores Request', '03B/04C BLOCKED'], prerequisites=['cross-owner change', 'bounded API retry contract', 'UE tests'],
            dependencies=['P2-2', 'bound enable'], acceptance_criteria=['No dropped Request under bound', 'retry/backpressure tested', 'current default OFF preserved'],
            required_environment='Windows/UE (current mirror)'),
        'imp2-frontier:enqueue-cap-fairness': dict(category='partially_explored', confidence='low',
            evidence=['03B P1-4: max_accepted 64/127; cap bounds services not enqueues'],
            prerequisites=['fairness/starvation test', 'choice of cap', 'cost model O(Budget×Bound)'],
            dependencies=['P1-4', 'bound enable'], acceptance_criteria=['starvation bound documented/tested', 'CPU per Drain bounded', 'no lost wake bits'],
            required_environment='Linux sandbox'),
        'imp2-frontier:windows-build-runtime': dict(category='unexplored', confidence='high',
            evidence=['POSIX-only runtime + Windows syntax shim', 'CreateHardLinkW NTFS, LockFileEx, MoveFileExW not run'],
            prerequisites=['Win64 MSVC/UHT', 'NTFS volume', 'Windows SDK tests'], dependencies=['F10', '02A#2', '02A#3', 'F7'],
            acceptance_criteria=['Win64 build', 'publish-no-replace and lock fail-closed on real NTFS', 'crash/reopen tests pass'],
            required_environment='Windows/UE'),
        'imp2-frontier:ue-uht-chaos-gpu': dict(category='unexplored', confidence='high',
            evidence=['LIMITATIONS: UE/GPU/Chaos/Windows NOT_RUN'], prerequisites=['Win64/UE project', 'GPU/RTX3060', 'D3D12/Chaos harness'],
            dependencies=['REQ-8', 'all candidates'], acceptance_criteria=['UE automation/integration pass', 'manual/soak acceptance', 'no CPU-only substitute'],
            required_environment='Windows/UE/GPU/Chaos'),
        'imp2-frontier:scale-1m-10m': dict(category='partially_explored', confidence='high',
            evidence=['04A 1M submissions: queued=28161/durable=28161, refused=971839, queue cap8192; 10M not run'],
            prerequisites=['retry-loop driver', 'QueueFullCount/Bytes separated metrics', 'VmHWM/cgroup'],
            dependencies=['F5', 'F6', 'F11', 'F4'], acceptance_criteria=['N=1M accepted/durable with retry or explicit refusal budget', 'peak total memory measured', '10M/soak plan'],
            required_environment='Linux sandbox first; Windows/UE later'),
        'imp2-frontier:owner-physics-policy': dict(category='blocked', confidence='high',
            evidence=['OWNER-DECISIONS.json open entries'], prerequisites=['owner decision', 'save corpus'], dependencies=['D-2', 'D-6', 'R-07', 'R-09', 'REQ-3', 'REQ-4'],
            acceptance_criteria=['explicit owner decision recorded with migration/test plan'], required_environment='no runtime; owner'),
        'imp2-frontier:current-mirror-reconcile': dict(category='blocked', confidence='high',
            evidence=['pinned 0c4a83f4 vs current 877a84ad: TerraWakeCascade.h modified 30+/4-, SliceRouter/SPH/SimLoad changes'],
            prerequisites=['rebase candidate C onto current mirror', 'compare WMS/save paths', 'owner/Codex review'], dependencies=['C', 'A', 'B', 'REQ-8'],
            acceptance_criteria=['patches/patch conflicts resolved consciously', 'current-mirror regression tests pass', 'no production changes without gates'],
            required_environment='Windows/UE + Linux analysis'),
        'imp2-frontier:spf-thermal-bridge': dict(category='partially_explored', confidence='medium',
            evidence=['SPF-THERMAL-BRIDGE-PARITY 23/23 PASS (isolated)', 'selected contracts projection; UE bridge not run'],
            prerequisites=['current SPF repo check', 'UE isolated bridge test', 'owner approval'], dependencies=['HEAT', 'UCT', 'SPF'],
            acceptance_criteria=['parity in isolated core + explicit UE runtime evidence separately'], required_environment='Linux core tests + Windows/UE for bridge'),
        'imp2-frontier:linux-only-research': dict(category='unexplored', confidence='high',
            evidence=['standalone candidates reproduce on Linux; no owner-assigned topics yet'], prerequisites=['portable KB2 + context profiles'],
            dependencies=['none for owner-selected Linux probes'], acceptance_criteria=['owner-defined task acceptance; evidence package'], required_environment='Linux sandbox (3 independent agents)'),
        'imp2-frontier:windows-only-gates': dict(category='blocked', confidence='high',
            evidence=['all UE/Windows/GPU gates NOT_RUN'], prerequisites=['Windows/UE/GPU environment', 'Codex phase'], dependencies=['REQ-8', 'F10', 'P2-2'],
            acceptance_criteria=['itemized Win64/UHT/Chaos/GPU/NTFS/soak logs'], required_environment='Windows/UE/GPU/Chaos'),
    }
    for it in fr.get('items', []):
        if it['id'] in enrich:
            it.update(enrich[it['id']])
            it.setdefault('required_environment', 'Windows/UE/GPU' if (it.get('requires_windows') or it.get('requires_ue') or it.get('requires_gpu')) else 'Linux sandbox')
    fr['schema_version'] = 2
    fr['owner_assigns_topics'] = True
    fr['new_large_research_started'] = False
    fr['parallel_map_for_three_haiku'] = [
        dict(slot='Linux-only candidate track 1', examples=['F4 rebuild design/benchmark', 'per-edge cursor differential test', '02C#6 telemetry distribution'], requires=['Linux sandbox', 'portable KB2'], note='Owner chooses actual topic; no topic assigned here.'),
        dict(slot='Linux-only candidate track 2', examples=['F5/F11 retry-loop experiment', 'P1-4 fairness/starvation test', '02C#5 admission/journal contract probe'], requires=['Linux sandbox', 'portable KB2'], note='Independent from track 1 files if owner separates; coordinate shared contracts.'),
        dict(slot='Linux/analysis candidate track 3', examples=['owner-decision evidence matrix', 'SPF thermal parity audit', 'baseline conflict/rebase analysis'], requires=['Linux sandbox', 'portable KB2'], note='No Windows/UE/GPU simulation claimed.'),
        dict(blocked_windows_ue_gpu=['Win64 MSVC/UHT', 'NTFS lock/publish', 'WMS save/restart/crash', 'UE/Chaos/D3D12/RTX3060', 'SliceRouter retry in UE'], note='Requires Windows/UE/GPU; cannot be run in Linux Haiku sandbox.'),
    ]
    fr['categories'] = dict(confirmed=['SPF-THERMAL-BRIDGE-PARITY 23/23 isolated'], partially_explored=sum(1 for x in fr['items'] if x.get('category') == 'partially_explored'),
                            unexplored=sum(1 for x in fr['items'] if x.get('category') == 'unexplored'), blocked=sum(1 for x in fr['items'] if x.get('category') == 'blocked'),
                            rejected=[f for f in imp['facts'] if f['kind'] == 'decisions' and f['data'].get('state') == 'rejected' and f['id'].startswith('imp2-rejected:')])
    write(out / 'RESEARCH-FRONTIER.json', fr)

    # enrich coverage
    cov = load(out / 'RESEARCH-COVERAGE.json') or {}
    cov['schema_version'] = 2
    cov['audit'] = dict(
        archive_sha256=imp['archive']['sha256'], archive_bytes=imp['archive']['bytes'],
        external_members=len(inv['inventory']['entries']), nested_zips=len(inv['inventory']['nested_archives']),
        nested_crc_ok=sum(1 for n in inv['inventory']['nested_archives'] if n.get('crc_ok')),
        duplicate_groups=inv['inventory']['duplicate_hash_groups'],
        canonical_zip_vs_state='12/12 outer nested envelopes match STATE.tsv SHA256 and folder payloads match zip members (0 differences)',
        source_changed_files_hash_check='13/13 SOURCE-CHANGES files match CHANGESET-MANIFEST.csv source_copy_sha256',
        patch_apply_check='3/3 cumulative patches `git apply --check` rc=0 on pinned 0c4a83f4 base',
        bundle_verify='3/3 git bundle verify + fetch + pinned ancestor rc=0; source blobs match SOURCE-CHANGES (6/6 A, 6/6 B, 1/1 C)',
        missing_primary='03B LIMITATIONS.md absent in source archive (scope in REPORT.md)',
        quarantine=[
            dict(file='EXPERIMENTS/UNVERIFIED/IMP2-01A-SHA-MISMATCH.zip', sha256='e0ea9ab970769be7bea2821bd4954228a68398fd820e8e423b3d0e147a4b4c82', bytes=78299,
                 classification='older/intermediate envelope, not mere repack', evidence='15 members same; 5 differ: BASELINE.json points to earlier commit b781bfa instead of 74515e3; REPORT/CHECKPOINT earlier; commit.patch differs; SHA256SUMS differs; only lock vs bundle+RECOVERED-NOTE. CRC valid internally; outer SHA mismatch; stays QUARANTINED/UNKNOWN.'),
            dict(file='EXPERIMENTS/UNVERIFIED/IMP2-02A-SHA-MISMATCH.zip', sha256='391cc348cef5d20e01770d74b5321fa0e3fbdf899f36e518d45a64aa6202024c', bytes=16612195,
                 classification='repack/documentation metric delta, not source corruption', evidence='25 members same; only REPORT.md one metrics row (enqueue avg/RSS) and SHA256SUMS differ; RECOVERED-NOTE added in canonical; outside hash mismatch; stays QUARANTINED/UNKNOWN.'),
        ])
    cov['categories'] = dict(
        confirmed=['12 canonical envelopes exact SHA256/CRC; 13 source paths exact hashes; 3 patches apply --check; 3 bundles verify/fetch/ancestry; 180 structured facts; 7 conflicts preserved'],
        partially_explored=['01/02/03 intermediate candidate evidence; 03 reviews findings; SPF thermal selected pair/parity gate'],
        unexplored=['UE/Windows/GPU/Chaos/soak/10M/full 1M durable', 'runtime integration call-sites and WMS', 'owner policy decisions'],
        rejected=[f['id'] for f in imp['facts'] if f['kind'] == 'decisions' and f['data'].get('state') == 'rejected'],
        gaps=['03B LIMITATIONS.md absent', 'UNVERIFIED outer-mismatch zips quarantined', 'local-origin KB1 sources not in Git/portable', 'full SPF corpus not imported'])
    write(out / 'RESEARCH-COVERAGE.json', cov)

    # enrich candidates
    cand = load(out / 'IMPLEMENTATION-CANDIDATES.json') or {}
    base = load(out / 'AUDIT-BASELINE.json')
    cand['schema_version'] = 2
    cand['baseline_comparison'] = dict(
        pinned_source_baseline=PINNED, production_mirror_commit=PRODUCTION, mirror_commit='10a56e59b20289b600895a5f52b068c5c80cd3c8',
        kb1_published=KB1_PUBLISHED, kb2_content_commit=KB2_CONTENT,
        pinned_to_mirror_diff=base['diff_counts'] if base else None,
        changed_source_files=base['diff_source'] if base else None,
        candidate_path_comparison={
            a: [dict(path=x['path'], exists_pinned=x['exists_pinned'], exists_current=x['exists_current'],
                     candidate_equals_current=x['candidate_equals_current'], status=x['status_pinned_to_current'] or 'NEW_PATH',
                     numstat=x['numstat'] or None) for x in rows] for a, rows in (base['candidates'].items() if base else [])
        },
        production_physics_untouched=True,
        status_rule='IMP2 remains pinned-0c4a83f4 research evidence in current 877a84ad mirror; no automatic promotion.')
    cand['transfer_conflict_map'] = [
        dict(agent='A', risk='medium', paths_exist_current=False,
             conflict='All 6 world-sim native files are new relative to pinned and current mirror; no textual overlap, but integration touches WMS/FWsEventLog and Windows backend.',
             required_adaptation='Create WorldSimNative files, reconcile WMS save path with 877a84ad changes, implement Windows backend/real NTFS locks, wire durable receipt and WMS save/restart/crash tests.',
             tests=['Win64 MSVC/UHT', 'NTFS hardlink/replace/lock tests', 'save/restart/crash replay', '1M retry-loop scale']),
        dict(agent='B', risk='medium', paths_exist_current=True,
             conflict='MaterialProfile.* and MaterialReactions.* exist pinned/current with same content (no mirror conflict); MaterialHeatDebitContract.h/MaterialConductivityContract.h are new. Risk is behavioral/default and UE call-site/untagged wiring, not patch overlap.',
             required_adaptation='Apply candidate contracts carefully as optional/default-OFF; migrate real call sites with FTxnKey; preserve legacy defaults/save schema; confirm API shape/mutex cost; add UE/UHT/Chaos tests.',
             tests=['tagged two-phase replay/crash/restart', 'legacy 5/5 + canon 19/19', 'TSan', 'UE automation/manual']),
        dict(agent='C', risk='high', paths_exist_current=True,
             conflict='TerraWakeCascade.h changed between pinned and 877a84ad (30+/4-); SliceRouter.cpp:113 is in changed mirror source area; candidate patch is based on pinned and will require rebase/conflict resolution. Current mirror has K5/ARS/SimLoad/SPH wake changes.',
             required_adaptation='Rebase TerraWakeCascade.h onto current 877a84ad, add SliceRouter retry loop before bound enable, resolve rewalk vs per-edge cursor and fairness/cap decisions; keep ResidentBound/BacklogCap default OFF.',
             tests=['5000-case differential lost bits', 'rewalk repeat/fairness', 'SliceRouter retry refusal', 'SPH wake/ARS/SimLoad integration; UE/GPU later']),
    ]
    cand['platform_differences'] = {
        'A': ['POSIX: fsync/openat/rename/link/flock; Windows: FlushFileBuffers/MoveFileExW/CreateHardLinkW/LockFileEx; SyncDirectory no-op on Windows documented; CreateHardLinkW requires NTFS; OVERLAPPED Read/Write.', 'Only POSIX runtime + Windows syntax shim run; native Windows runtime/NTFS/MSVC NOT_RUN.'],
        'B': ['Standalone C++ headers compiled with g++ 14.2.0; UE macro/types/UHT/Chaos not exercised; real call sites currently untagged; FMath/reflection integration must be checked in UE.'],
        'C': ['Standalone header compiled with g++ 14.2.0; real UE SliceRouter.cpp integration and changed TerraWakeCascade.h from 877a84ad need rebase; Windows/UE runtime NOT_RUN.']}
    cand['integration_order'] = [
        '1. Pin/reconcile exact baseline: compare current 877a84ad mirror with 0c4a83f4; do not overwrite current K5/ARS/SimLoad/SPH/SliceRouter changes.',
        '2. Establish Win64 MSVC/UHT build and Windows backend gates for A (NTFS/locks/publish).',
        '3. Wire A worker/index/rebuild into WMS/FWsEventLog save/restart/crash with durable receipt adapter (B seam) and tests.',
        '4. Integrate B tagged two-phase API and migrate real FTxnKey call-sites; keep legacy defaults/save schema unchanged pending owner decisions.',
        '5. Rebase C TerraWakeCascade.h onto 877a84ad, add SliceRouter retry, resolve rewalk/cursor + fairness decisions; keep bound default OFF until tests.',
        '6. Run full scale/memory (retry-loop 1M/10M/soak), UE/Chaos/GPU/D3D12/RTX3060, packaged/manual gates; only then consider status changes.']
    cand['not_run'] = ['UE/UHT/Win64 build', 'Windows runtime/NTFS', 'Chaos', 'GPU/D3D12/RTX3060', 'packaged/manual/soak', '10M', 'full 1M durable', 'SPF current runtime bridge']
    cand['one_million_worker_analysis'] = dict(
        evidence='RAW-LOGS/IMP2-04A/LOGS/test_02a_1m_on_04a.log lines 33-38; 04A REPORT F11; test_imp2_02a.cpp lines 199-238',
        numbers=dict(submissions=1000000, queued=28161, refused=971839, durable=28161, batches=56, queue_max=8192, queue_cap=8192,
                     enqueue_ms=563.65, drain_ms=314.74, enqueue_avg_us=4.941, rss_delta_kib=7260, refused_pct=97.1839),
        classification='EXPECTED_BOUNDED_BACKPRESSURE_NOT_FULL_DURABLE',
        explanation='Driver submits 1M unique keys in a tight loop with MaxQueueRecords=8192, BatchRecords=512, 50us sleep every 512; it counts QueueFull as refused and never retries refused keys. queued==durable==28161 proves admitted items are durable; 971839 refusals are accounted by bounded queue/backpressure, not an unexplained loss or durability defect.',
        is_defect=False,
        is_full_1m_durable=False,
        evidence_sufficiency='insufficient_for_1m_durable; sufficient for bounded queue/refusal accounting and queue_max<=cap',
        future_experiment_criteria=[
            'Retry QueueFullCount/QueueFullBytes with same stable key until N accepted/durable (or explicit bounded refusal budget).',
            'Separate QueueFullCount vs QueueFullBytes and retries count; report time-to-durable and drain latency.',
            'Measure total process memory (VmHWM/cgroup or Windows working set) plus logical bytes; include allocator/deque/graph overhead.',
            'Run N=1M accepted/durable, then 10M/soak on target hardware; report both admitted/refused and durable counts.',
            'Do not claim 1M durable from submission attempts; status remains PARTIAL until criteria pass.'])
    write(out / 'IMPLEMENTATION-CANDIDATES.json', cand)

    # conflict classification into KNOWLEDGE-DELTA + conflicts md
    cls = {
        'imp2-conflict:baseline-applicability': ('baseline-related', 'Pinned 0c4a83f4 evidence is not current 877a84ad runtime evidence.'),
        'imp2-conflict:conductivity-legacy-vs-canon': ('architectural', 'Model/migration policy D-2 remains open; default Legacy unchanged.'),
        'imp2-conflict:unverified-outer-sha': ('version-related', 'UNVERIFIED zips differ in packaging/docs; quarantine remains until exact envelope proof.'),
        'imp2-conflict:step-invariance': ('architectural', 'Measured step-size dependence conflicts with claimed invariant; policy REQ-4 open.'),
        'imp2-conflict:old-c6-test': ('version-related', 'Old C6 test encodes pre-04B scope-aliasing semantics; keep both/update by REQ-7.'),
        'imp2-conflict:rewalk-vs-cursor': ('architectural', 'Rewalk vs per-edge cursor trade-off; owner decision 04C#1 open.'),
        'imp2-conflict:one-shot-vs-two-phase': ('architectural', 'Legacy one-shot remains non-durable; reserve/finalize path is opt-in tagged API.'),
    }
    kd_path = out / 'KNOWLEDGE-DELTA.json'
    if kd_path.exists():
        kd = load(kd_path); kd['conflict_classification'] = [dict(id=k, classification=v[0], explanation=v[1], status='open', sides_preserved=True) for k, v in cls.items()]; kd['conflicts_open'] = 7; kd['conflicts_resolved'] = 0
        kd['audit'] = dict(quarantine_files=2, canonical_packages=12, patches_apply_check=3, bundles_verified=3, source_files_verified=13,
                           one_million_analysis='expected bounded backpressure; not full 1M durable', status_promotions=0,
                           personal_data_review='all 3499+ matches classified: historical Windows owner paths (existing baseline evidence), public open-source license/contact emails, phone-regex false positives in numeric/hash data; no secrets; no new personal path in KB2 after fix',
                           production_physics_changed=False)
        write(kd_path, kd)
    # conflicts md KB2 block update
    cpath = out / 'KNOWLEDGE-CONFLICTS.md'
    if cpath.exists():
        text = cpath.read_text(encoding='utf-8')
        begin = '<!-- KB2:BEGIN -->'; end = '<!-- KB2:END -->'
        claims = {f['id']: f for f in imp['facts'] if f['kind'] == 'claims'}
        block = ['<!-- KB2:BEGIN -->', '## KB2 · конфликты IMP2 (классификация аудита)', '',
                 'Всего 7 конфликтов, 0 разрешено автоматически, 7 открыто; обе стороны сохранены в `knowledge/imp2-import.json` и таблице `conflicts`. Классификация: architectural / version-related / baseline-related / evidence-insufficient.', '',
                 '| ID | Класс | Предмет | Версия A | Версия B | Объяснение/решение |', '|---|---|---|---|---|---|']
        for cf in imp['conflicts']:
            kind, expl = cls[cf['id']]
            la = claims.get(cf['left'], {}).get('data', {}).get('statement', cf['left'])
            lb = claims.get(cf['right'], {}).get('data', {}).get('statement', cf['right'])
            block.append(f"| `{cf['id']}` | {kind} | {cf['subject']} | {la} | {lb} | {expl} |")
        block += ['', 'Дополнительно: UNVERIFIED 01A — более ранний envelope (другой commit/отчёт/патч), 02A — отличие только REPORT.md/SHA256SUMS; оба CRC-valid внутри, но outer SHA mismatch и остаются QUARANTINED/UNKNOWN. 03B LIMITATIONS.md отсутствует.', '<!-- KB2:END -->']
        if begin in text and end in text:
            a = text.index(begin); b = text.index(end, a) + len(end); text = text[:a] + '\n'.join(block) + text[b:]
        else:
            text = text.rstrip() + '\n\n' + '\n'.join(block) + '\n'
        cpath.write_text(text.rstrip() + '\n', encoding='utf-8')

    # CODEX-HANDOFF.md rewritten with audit cross-baseline details
    codex = f"""# CODEX-HANDOFF — локальная интеграция IMP2 (KB2, финальный аудит)

Baseline: KB1 published `{KB1_PUBLISHED}`; KB2 content `{KB2_CONTENT}`; production mirror `{PRODUCTION}`; IMP2 pinned source `{PINNED}`; mirror commit of production `10a56e59b20289b600895a5f52b068c5c80cd3c8`.
**Production/physics не изменялись.** Патчи IMP2 относятся к pinned `0c4a83f4`, текущее зеркало — `877a84ad`: не применять вслепую, сначала сверить/перебазировать.

## Проверенный базис (аудит KB2)

- 12/12 канонических envelopes: SHA256 == STATE.tsv, CRC OK; outer extracted folder files совпадают с payload zip (0 отличий).
- 13/13 SOURCE-CHANGES файлов совпадают с CHANGESET-MANIFEST.csv; 3/3 cumulative patch `git apply --check` rc=0 на `0c4a83f4`; 3/3 bundle verify/fetch rc=0, pinned ancestor rc=0, blob hashes совпадают.
- UNVERIFIED 01A/02A остаются в карантине: 01A — более ранний envelope (коммит `b781bfa`, иной REPORT/CHECKPOINT/patch), 02A — отличие только REPORT.md/SHA256SUMS (документационный/перепаковочный вариант); внешний SHA не совпал, доказательств для снятия карантина нет.
- 03B `LIMITATIONS.md` отсутствует в исходном архиве.
- 180 структурированных фактов, 58 рёбер, 7 конфликтов (0 разрешено, все открыты и классифицированы); старые знания KB1 сохранены.

## Карта переноса и конфликтов (см. IMPLEMENTATION-CANDIDATES.json → transfer_conflict_map)

| Агент | Пути | Статус относительно pinned/current | Риск и необходимые адаптации |
|---|---|---|---|
| A | `WorldSimNative/WorldSimDedupIndex.*`, `WorldSimDedupPlatform.*`, `WorldSimPersistWorker.*` (6) | отсутствуют в pinned и current (новые файлы) | средний: integration touches WMS/FWsEventLog; Windows backend/NTFS/locks не проверены; добавить worker/rebuild/receipt adapter wiring |
| B | `Materials/MaterialHeatDebitContract.h`, `MaterialConductivityContract.h` (new), `MaterialProfile.*`, `Physics/MaterialReactions.*` | MaterialProfile/Reactions есть и идентичны pinned/current; contracts новые | средний: конфликта текста нет, но defaults/save/untagged call-sites и UE/Chaos не проверены; сохранить Legacy default, мигрировать FTxnKey |
| C | `World/TerraWakeCascade.h` | **изменён между pinned и current (30+/4-)**; `SliceRouter.cpp` также менялся в mirror | **высокий**: перебазировать патч на `877a84ad`, добавить SliceRouter retry до bound, сохранить default OFF; перепроверить K5/ARS/SimLoad/SPH wakes |

## Порядок интеграции

1. Сверить фактические репозитории/ревизии; отдельная ветка; применить cumulative patch только после `git apply --check` и сверки source blobs с bundle/commit.
2. Win64 MSVC/UHT build и Windows backend: `CreateHardLinkW` (NTFS), `MoveFileExW`, `LockFileEx`, `SyncDirectory` no-op; real NTFS crash/reopen tests. Linux syntax shim — не доказательство.
3. WMS/FWsEventLog save/restart/crash: durable receipt до publication, reconciliation orphan/старый манифест, `IDurableReceiptAdapter` B→A, `REQ-5` stale body reconciliation, никакого второго authority.
4. Worker/flush/backpressure: Pending/Committed/Durable/Retryable/Failed, WaitDurable/RetryNow/caller-retry; исправить/решить F4/F6/F7/F8/F9/F10/F11; 1M worker — только retry-loop тест может доказать 1M durable.
5. B: подтвердить two-phase API shape (`Reserve*`/`FinalizeApplied`/`AbortReserved`), мигрировать `FTxnKey` в `RuneFieldSI.h:17`, `MaterialContactReactions.cpp:327`, `RunePhysicsWorldSubsystem.cpp:615`; legacy one-shot оставить non-durable и явно документировать; owner decisions D-2/D-6/R-07/R-09/REQ-3/4/7.
6. C: rebase на current `TerraWakeCascade.h`; SliceRouter retry; выбрать rewalk vs per-edge cursor, cap enqueues/fairness; bound остаётся OFF до целевых тестов.
7. Scale/memory: 1M retry-loop accepted/durable + отдельные QueueFullCount/Bytes; VmHWM/cgroup + allocator/deque/graph; 10M/soak; remote/ARS/governor только после анализа call-sites.
8. UE/UHT/Chaos/GPU/D3D12/RTX3060/packaged/manual/soak и WMS save path — отдельные gates; до них статусы остаются `STANDALONE_TESTED/PARTIAL`, никаких `ENGINE_INTEGRATED/UE_RUNTIME_VERIFIED/GPU_VERIFIED`.

## 1M worker: вывод аудита

Лог `RAW-LOGS/IMP2-04A/LOGS/test_02a_1m_on_04a.log` (строки 33–38): `N=1000000 queued=28161 refused=971839 durable=28161 batches=56 queue_max=8192 cap=8192`, `rss_delta_kib=7260`. Драйвер (`test_imp2_02a.cpp:199-238`) делает 1M попыток Enqueue в tight loop с очередью cap 8192 и не повторяет отказы. Это **ожидаемое bounded backpressure**, не дефект durability; admitted items durable, refusal учтён. Это **не** доказательство 1M durable. Будущий тест должен повторять QueueFull с тем же key до N accepted/durable, раздельно считать QueueFullCount/QueueFullBytes, мерить total memory и 10M/soak.

## Артефакты и ограничения

Машиночитаемые: `IMPLEMENTATION-CANDIDATES.json`, `RESEARCH-FRONTIER.json`, `RESEARCH-COVERAGE.json`, `PORTABLE-COVERAGE.json`, `OWNER-DECISIONS.json`, `KNOWLEDGE-CONFLICTS.md`, `LIMITATIONS.md`, `REJECTED-APPROACHES.md`, `RESEARCH-TASK.json`, `RESEARCH-RESULT.json`, `schemas/research-*.schema.json`, `bootstrap_kb2.py`, `research_io.py`.
Не проверялось и не заявляется: UE/UHT/Win64, Chaos, GPU/D3D12/RTX3060, NTFS/runtime, packaged/manual/soak, 10M, полный 1M durable, SPF current runtime bridge.
"""
    (out / 'CODEX-HANDOFF.md').write_text(codex, encoding='utf-8')

    # AUDIT-REPORT.md
    sec = load(out / 'SECURITY-AUDIT.json')
    audit = f"""# AUDIT-REPORT — TERRALAB-KNOWLEDGE-BASE-2

## 1. Независимая проверка импорта и карантина

- Оригинал архива не изменялся: SHA256 `{imp['archive']['sha256']}`, {imp['archive']['bytes']} Б; 414 внешних членов, 14 вложенных ZIP (14/14 CRC OK), 63 группы дубликатов.
- Канонические 12 envelopes: SHA256 каждого `EXPERIMENTS/IMP2-*/TL-IMP2-*.zip` == `STATE.tsv` artifact_sha256; содержимое outer folder == payload zip (0 отличий); `SOURCE-CHANGES` 13/13 совпадает с `CHANGESET-MANIFEST.csv`; 3/3 патча `git apply --check` rc=0 на base `0c4a83f4`; 3/3 bundle `git bundle verify` + fetch rc=0, base ancestor rc=0, blob hashes совпали; `03B LIMITATIONS.md` отсутствует в архиве.
- `UNVERIFIED` (карантин сохранён, статус UNKNOWN): `IMP2-01A-SHA-MISMATCH.zip` (`e0ea9ab9…`, 78 299 Б) — более ранний envelope: 15 members совпадают, 5 отличаются (BASELINE указывает `b781bfa` вместо `74515e3`, старые REPORT/CHECKPOINT/commit.patch/SHA256SUMS, lock вместо bundle+RECOVERED-NOTE); `IMP2-02A-SHA-MISMATCH.zip` (`391cc348…`, 16 612 195 Б) — 25 members совпадают, отличаются только REPORT.md (одна строка метрик) и SHA256SUMS, в каноне добавлен RECOVERED-NOTE. Внутренний CRC valid, но outer SHA не совпал; карантин не снят, канон = exact-State envelopes.
- Зеркало `research/terralab-convergence-implementation-2/`: 389 санитизированных файлов (387 архива + 2 SPF), 1 678 652 Б; 41 файл с заменой sandbox/Windows путей; исключения: CAMPAIGN/INPUT/PROGRESS/original manifests, 14 zip, 3 bundle, 2 UNVERIFIED — объяснены в `ARCHIVE-INVENTORY.json` и покрыты SHA256 исходников. Секретов/новых личных путей в зеркале нет.

## 2. Факты, конфликты и статусы

- `knowledge/imp2-import.json`: 180 фактов, 58 рёбер, 7 конфликтов; SQLite: 180 новых активных фактов импорта (плюс KB1), конфликтов 7, stale=0, schema 2, FTS5, integrity/FK OK. Старые знания KB1 сохранены.
- Конфликты: 7 открытых, 0 разрешено автоматически; классификация — architectural (4: conductivity, step-invariance, rewalk-vs-cursor, one-shot-vs-two-phase), version-related (2: unverified outer SHA, old C6 test), baseline-related (1: 0c4a83f4 vs 877a84ad). Обе стороны сохранены; см. `KNOWLEDGE-CONFLICTS.md`.
- Статусы: `ENGINE_INTEGRATED=0`, `UE_RUNTIME_VERIFIED=0`, `GPU_VERIFIED=0`; IMP2 01/02/04 = `STANDALONE_TESTED/PARTIAL`, 03 = `PARTIAL`, промежуточные SUPERSEDED, rejected 10, UNKNOWN/quarantine 2. SPF parity 23/23 — isolated corpus, не UE runtime.

## 3. Baseline и кандидаты

- Pinned `{PINNED}` vs production mirror `{PRODUCTION}` (mirror commit `10a56e59…`): diff 30 modified + 5 added; source-level 13 изменённых файлов (SliceRouter.cpp, WaterSph*, SimLoadGovernor*, TerraSystemLinks, TerraVisualResidency, TerraWakeCascade.h и др.).
- A: 6 путей отсутствуют в pinned/current (новые файлы), риск интеграции в WMS/FWsEventLog и Windows backend; B: MaterialProfile/Reactions идентичны pinned/current, contracts новые — низкий текстовый конфликт, но высокий интеграционный/default/UE риск; C: `TerraWakeCascade.h` изменён 30+/4- между pinned и current, `SliceRouter.cpp` также менялся — высокий риск, требуется rebase. Подробно: `IMPLEMENTATION-CANDIDATES.json`, `CODEX-HANDOFF.md`.

## 4. 1M worker аудит

`RAW-LOGS/IMP2-04A/LOGS/test_02a_1m_on_04a.log` строки 33–38: `N=1000000 queued=28161 refused=971839 durable=28161 batches=56 queue_max=8192 cap=8192 rss_delta_kib=7260 enqueue_ms=563.65 drain_ms=314.74`. Драйвер (`test_imp2_02a.cpp:199-238`) делает tight-loop 1M попыток Enqueue с `MaxQueueRecords=8192` и не повторяет отказы. Вывод: **ожидаемое bounded backpressure**, не дефект durability; admitted=durable; **не полный 1M durable** и недостаточно для такого заявления. Критерии будущего эксперимента — в `IMPLEMENTATION-CANDIDATES.json.one_million_worker_analysis.future_experiment_criteria`.

## 5. Безопасность

- `scan_secrets.py`: 0 secret candidates. Personal-data совпадения проверены по фактическим значениям, не только masked: WIN_USER_PATH — исторические локальные пути Windows в существующих evidence/manifests (owner decision expected; KB2 после исправления `imp2_report.py` не добавляет новых); PHONE_RU — ложные срабатывания regex на длинных hex/SHA и дробных числовых данных; EMAIL — публичные open-source license/contact адреса в существующих third-party файлах (3 адреса в baseline evidence). Реальных приватных телефонов/новых email/секретов не обнаружено; новые коммиты не расширяют приватные пути/секреты. Исторические локальные пути уже присутствуют в истории репозитория; переписывание истории не выполнялось, владелец уведомлён в отчёте. Полная классификация — в `SECURITY-AUDIT.json`.
- Проверка diff с baseline `49f2cf21`: изменены только `research/`, `tools/`, `knowledge/`, manifests/root reports; `project/Source/` — 0 изменений (production/physics не тронуты).

## 6. Проверки и ограничения

- 39/39 unit-тестов (плюс новые audit-регрессии — см. TEST-REPORT.md), 19/19 E2E на полной и portable, three_agents/five_agents, verify_snapshot, strict validation — результаты в TEST-REPORT.md и финальном отчёте.
- NOT_RUN: UE/UHT/Win64, Chaos, GPU/D3D12/RTX3060, NTFS/runtime, packaged/manual/soak, 10M, полный 1M durable, SPF current runtime bridge. 03B LIMITATIONS.md отсутствует в источнике.
"""
    (out / 'AUDIT-REPORT.md').write_text(audit, encoding='utf-8')
    print(json.dumps(dict(out=str(out), decisions=len(decisions), decisions_status=dict(status_counts), frontier=len(fr.get('items', [])), portable_gaps=len(gaps)), ensure_ascii=False))


if __name__ == '__main__':
    main()
