# WORLD-SIMULATION-RD-1 — итоговый отчёт (RU)

**Вердикт: `OFFLINE_HANDOFF_REVIEW_RECORDED_OWNER_PENDING`.** Исследование и офлайн-эксперименты
выполнены, handoff-пакет собран; production-интеграция **не выполнялась и не разрешена**,
production acceptance = **false**, owner acceptance **PENDING**. Независимое read-only ревью
замороженного кандидата `1a225ea3bae2335f4f7e0b722c2390ed3c94b049` записано:
**`INDEPENDENT_READ_ONLY_REVIEW_ACCEPT_WITH_NOTES`** (`evidence/independent-review.md`, сессия
`ses_d5843181bffe7SSxFrrVzTEYsK`); неблокирующие замечания закрыты docs-only, это ревью-свидетельство,
не owner acceptance (см. `ACCEPTANCE_MATRIX.json`).

База: `master` @ `edf378e7f6949f5e3a51b5ea863ffaf34461367d` (2026-12-24),
worktree `C:/Users/Hasee/Desktop/projekt/Game-WorldSimulation-RD1`, ветка `terralab/world-simulation-rd-1`.
Чужие изменения в `Game` не тронуты. Все артефакты — только в `Game/docs/WORLD-SIMULATION-RD-1/`.
UE/UBT/GPU/Monolith не запускались; lease не запрашивался. Merge/push не выполнялись.

## Статусы гейтов

| Gate | Статус | Evidence |
|---|---|---|
| A — источники/лицензии/baseline | **PASS** (offline evidence) | `GATE-A.md`, `evidence/gate-a-sources.json`, `LICENSE_MATRIX.md`; коммит `0a6bf946` |
| B — спецификация до реализации | **PASS** (заморожена, change_log пуст) | `SPEC.json`, `GATE-B.md`; коммит `9e10031c` |
| C — независимые офлайн-эксперименты | **PASS** (offline CPU Python; `NOT_RUN` для UE/GPU) | `GATE-C.md`, `tests/` (33 OK), `evidence/raw/*.json`, `scripts/run_all`; коммит `59df0375` |
| D — архитектурное сопоставление | **PARTIAL** (design mapping + PROPOSED адаптеры; production integration НЕ выполнялась) | `GATE-D.md`, `SOURCE_MAP.md` |
| E — handoff | **PASS** (offline handoff; ревью записано, notes закрыты docs-only; owner acceptance PENDING) | `REPORT.md`, `INTEGRATION_HANDOFF.md`, `manifest.json`, `ACCEPTANCE_MATRIX.json`, `OPEN_BLOCKERS.json`, `evidence/independent-review.md` |

Воспроизведение: `python scripts/run_all` (inside `Game/docs/WORLD-SIMULATION-RD-1`) → `tests_exit=0`,
`benchmark_exit=0`, `exit_code=0`; два прогона дали одинаковый digest `reproducibility.json`:
`e09bfd0a61cc95b92ae47831322fcc5abe3869b129f7040335dc90dededfbf41` (wall 118.36 s / 128.73 s,
бюджет ≤180 s выполнен). Среда: Windows 10 19045, Python 3.14.7, i5-10200H 4/8, 31.8 GB RAM.

## Gate A — что проверено по первичным источникам

- **Cataclysm-DDA** (единственный открытый код в референсах): commit
  `39571268b92b8e63777a2b2986ad86e83eb0ff15`; лицензия **CC BY-SA 3.0** (`LICENSE.txt:1`), отдельные
  шрифты OFL/GPLv2+/Apache. Код/данные **не копировались**; использованы только документированные
  принципы (см. `LICENSE_MATRIX.md`).
- Извлечённые проверяемые принципы CDDA: seed сериализуется в master save и передаётся в шум overmap
  (`savegame.cpp:1862`, `overmap.cpp:2048+`, `rng.cpp:200-218`); ленивая загрузка overmap и reality
  bubble с удалением submaps вне bubble и пропуском uniform-quad на диске
  (`overmapbuffer.cpp:101-125,247-252`, `mapbuffer.cpp:68-82,178-231`); `timed_event_manager::process`
  по `when <= calendar::turn` и сериализация очереди (`timed_event.cpp:399-410`, `savegame.cpp:1654-1656`);
  счётчики стабильных ID (`next_npc_id`, `next_item_uid`) и `savegame_version=40` с legacy-миграциями;
  троттлинг NPC по `calendar::once_every`; производство базы с `companion_mission_time_ret` и проверкой
  рецепта/инвентаря/food supply (`faction_camp.cpp:1142,1809,4642-4663`, `requirements.cpp:952+`).
- **Dwarf Fortress** (Bay 12 official): persistent world/history, retire/unretire, «invisible sites
  to store the changes permanently» (dev log 01/20/2010) — DOCUMENTED; внутренности UNKNOWN.
- **Rain World** (official site): dynamic ecosystem, 1600 rooms / 12 regions; devlog TIGSource отдал
  403 при автоматическом доступе — DOCUMENTED/UNKNOWN, без реконструкции кода.
- **Caves of Qud** (official site/roadmap/wiki): generated histories султанов, historic sites, cults,
  procedurally generated villages, world seeds, factions/reputation — DOCUMENTED; внутренности UNKNOWN.
- **Kenshi** (official/Steam): seamless 870 км², «the world will never stop moving», no level-scaling,
  factions/base building — DOCUMENTED; off-screen детали UNKNOWN.

## Gate B — спецификация

`SPEC.json` заморожен **до написания кода** отдельным коммитом `9e10031c`; `change_log` пуст.
Зафиксированы единицы SI, входы/выходы/допущения/альтернативы, инварианты, точные сценарии (seed,
resolutions, dt, пороги, число испытаний), бюджеты и критерии PASS/FAIL; подгонка под результат не
выполнялась.

## Gate C — что доказано офлайн (33 теста, все OK)

1. **Детерминированная генерация мира по seed.** 4 seed → 4 разных `state_hash`; 3 перестановки
   порядка генерации чанков дают identical `state_hash`; высота в общих мировых точках бит-в-бит
   одинакова на 4 разрешениях (256/128/64/32 м). Seed=1337 (выровнен с `world.csv`): 848 чанков,
   8 поселений, 40 событий истории. Мутант с глобальным order-dependent RNG ломает тест.
2. **Событийный журнал и snapshot/replay.** Хэш-цепочка sha256; snapshot после seq 2 + хвост даёт
   ровно тот же `state_hash` (`2a09b5f8…`), что полный replay. Дубликат append → `duplicate_noop`
   без роста seq; повторный apply — no-op; конфликт idempotency key, out-of-order seq, подмена
   payload и event_hash отвергаются. Миграция v1→v2 (`stock`→`stocks`, `units=SI`) сохраняет ID и
   количества, идемпотентна, неизвестная версия fail-closed. Порядок загрузки не влияет на hash.
3. **Регион с движущимся объектом.** Объект (100 кг, cargo 50 кг, x0=-50 м, v=20 м/с) пересекает
   границу x=0 ровно один раз в t=2.5 с; в t=10 с x=150 м, регион B, transfer count 1, cargo=50 кг.
   Save/load в t ∈ {0.1, 1.0, 2.4, 2.5, 2.6, 5.0} даёт одинаковый финальный hash; выгрузка/загрузка
   региона после пересечения не дублирует объект/груз.
4. **Active↔Remote без двойного учёта.** Единый владелец `sim_time_s`; переключение закрывает
   интервал; 20 смешанных расписаний (active dt=1 с / remote event-driven): ошибка часов 0.0 с
   (≤1e-12), ledger residual 1.59e-16, ошибка состояния 1.16e-5 (≤1e-3). Мутант `transition_double_tick`
   ломает инвариант.
5. **Автономные агенты с ограниченным бюджетом.** 40 агентов, сутки: 5556 действий, 167400 раб-с,
   46 приёмов пищи; max AP/сутки = 24 (ровно бюджет), max решений/кадр = 32, потребности в [0,1],
   food ledger residual 0. Full tick dt=60/10/1 даёт ошибку 0 по действиям и рабочим секундам (пороги
   0.10/0.03/0.01). Масштабирование N=100/400/1600: шаги 13875/55503/222058; при N=1600 это 1.61%
   проверок full_tick(N=1600,dt=10) ≤5%. Мутант `agents_ignore_budget` ломает бюджет.
6. **Производственная сеть с явными источниками/стоками.** grain→flour/bran→bread; event-driven делает
   4 шага, ledger residual 0, stocks не отрицательны, финальный flour 43200 кг. Полный тик сходится
   монотонно: ошибка (норм. на суммарный поток) 6.58e-3 (dt=3600 с) → 1.10e-3 (600) → 1.10e-4 (60) →
   1.83e-5 (10) → 1.83e-6 (1 с), все ниже замороженных порогов; per-material и общий mass ledger
   замкнуты. Мутант `economy_create_mass` ломает баланс массы.
7. **Причинная цепочка локального дефицита.** Засуха снижает `grain_field` 1.5→0.5 кг/с; flour-буфер
   исчерпывается в 207360 с; дефицит стока `bread_ration_sink` = 32400 кг хлеба; конверсия обратно к
   зерну = 43200 кг; root cause `grain_field`, путь `[bread_ration_sink, bakery, mill, grain_field]`;
   наблюдаемая нехватка источника за интервал дефицита 51840 кг. Атрибуция сходится с дефицитом
   (≤1e-6).
8. **Краш-безопасная запись в отдельном тестовом хранилище.** Только OS temp каталог
   `worldsim-rd-store-*`, не production `Saved`. 6 логических точек сбоя × 5 испытаний = **30/30**
   восстановили последнее подтверждённое поколение; после `after_manifest` подтверждена новая
   генерация; повреждённый последний без резерва → явный `StoreCorrupt`; с предыдущим manifest →
   откат к A. Мутант `store_nonatomic_no_checksum` ломает восстановление.
9. **Сравнение full tick / event-driven / aggregated.** Event-driven точен (один танк против
   аналитики: ошибка 0 на 4 случаях) и на 5 порядков дешевле fine full tick по шагам (4 против
   604800; p50 0.244 мс против 3.98 с). Aggregated coarse дешевле, но ошибка растёт с шагом:
   1 ч → 6.58e-3, 6 ч → 3.95e-2, 1 сут → 0.158 — агрегат допустим только с явным запасом ошибки.
10. **Мутации/негативные тесты.** 11/11 мутантов (10 обязательных + `economy_mutate_causal_root`)
    уронили целевые инвариант-тесты в отдельных процессах; отсутствие падения не выдаётся за
    корректность.

## Агрегированная модель империй Жизни и Смерти

- 2 архетипа × 4 провинции, 3650 суток, 32 seed. Модель O(провинции) в сутки, без симуляции каждого
  NPC/кадра: `op_count=14600` одинаков для населения 1e5 и 1e8; p50 0.163 с vs 0.181 с (≤5×).
- **Нет жёстко заданного результата:** Life — 8 collapse / 22 stagnant / 2 thrive; Death — 20 / 10 / 2.
  Оба архетипа могут и рухнуть, и вырасти в зависимости от seed/шоков; победитель не захардкожен.
- **Физическая истина отделена от социальных оценок:** физический слой (persons, grain kg, fuel J)
  обновляется только через явные потоки (урожай, spoilage, потребление, переводы) и замыкается с
  residual ≤ 8.3e-15; социальные индексы (legitimacy, cohesion, fear, zeal, unrest, admin_capacity)
  — `ESTIMATE` в [0,1] с разбросом по ансамблю. При `policy_feedback=False` изменение социальных весов
  ×2.5 не меняет physical hash, но меняет оценки; при feedback социальные оценки лишь инициируют
  явные переводы зерна, ограниченные запасом, с записью в ledger.
- Параметры (yield/fuel/birth/shock) — калибровочные гипотезы модели, не канон и не `materials.csv`.

## Gate D — сопоставление с проектом и WMS/WGS/ARS/SAR

- Реальные интерфейсы изучены: `UGameTimeSubsystem` (клок, но без persistence), `WorldRulesData`
  (SimLOD/бюджеты), `SimLoadGovernor` (p95/гистерезис/лестница, read-only API), `SimLoadShard`
  (mass ledger, pure-logic core), `ZoneStateSubsystem`/`ZoneDisk`/`ZoneSaveGame`/`ZoneBodyEvents`
  (per-zone lifecycle, temp+replace+FNV footer, expected-hash guard, SchemaVersion 1/2, fail-closed),
  `StTerrainLod`/`StTerrainWorld`/`StTerrainZones` (рендер/коллизия LOD и world-данные, не sim-LOD).
- **Scoped lifecycle не расширен до общего PASS:** WMS — принят scoped только standalone R2
  `89026028…`, integrated runtime/durability flags false, блокеры B1/C1/D1/D2/E1/F + PROV-1;
  WGS — offline TEST_ONLY candidate, production flags false; ARS — render-only shadow, schema match
  NOT_VERIFIED; SAR — proposal-only, actuator NONE. R&D использует их только как read-only контекст.
- Минимальные адаптеры (PROPOSED, не существующий API): единый клок региона на базе существующего
  `GameTimeSeconds`; sim-LOD отдельно от рендерного; persistence через WMS/WD3-паттерн (один писатель,
  snapshot+event tail, fail-closed, tombstone не воскрешать); стабильные ID/события; production
  network/society — вне runtime. Полный список — `GATE-D.md`.

## Что НЕ доказано / открытые блокеры

- Нет UE/UBT/RHI/GPU/Monolith прогонов; Python-времена не являются доказательством UE frame budget
  (RTX 3060 Laptop, 33.3 мс). `WS-B2`.
- Не проверена кросс-языковая/кросс-платформенная бит-в-бит детерминированность (Python vs C++/UE);
  FName-маппинг ID и float-суммы не валидированы. `WS-B3`.
- Нет контракта персистентности игрового клока/режима региона; production API симуляции региона,
  журнала событий, производственной сети и социума не существует — адаптеры не придумывались. `WS-B4`, `WS-B6`.
- WMS/WGS/ARS/SAR сохраняют собственные открытые блокеры. `WS-B5`.
- Параметры society/economy — калибровочные гипотезы, ансамбль 32 seed; не канон/не gameplay acceptance.
  `WS-B7`, `WS-B8`.
- Независимое read-only ревью сессии записано (`ACCEPT_WITH_NOTES`), но owner acceptance — отдельный акт; агент не самопринимает работу. `WS-B9`.
- Воспроизводимость подтверждена на Windows 10 / Python 3.14.7; crash-тест симулирует логические
  точки сбоя, не аппаратную потерю питания/NTFS-кэш. `WS-B10`.
- Полный перечень — `OPEN_BLOCKERS.json`.

## Нужные решения владельца

1. Принять или отклонить офлайн-принципы/модели как основание для будущей отдельной интеграции.
2. Определить владельца и контракт персистентности игрового клока/режима региона (WS-B4) и scope
   WMS provider для региона/событий (WS-B5).
3. Выделить отдельный UE-слот для C++ core + exact automation + RHI/perf на RTX 3060 Laptop,
   если интеграция будет одобрена.
4. Провести отдельную owner-приёмку (ревью-сессии записано; owner acceptance остаётся PENDING) и
   обновить `ACCEPTANCE_MATRIX.json`/`OPEN_BLOCKERS.json` по её итогу.

## Следующий шаг

Прочитать `INTEGRATION_HANDOFF.md`, `SPEC.json`, `ACCEPTANCE_MATRIX.json`, `OPEN_BLOCKERS.json`,
`GATE-A..D.md`; повторить `python scripts/run_all` и `python scripts/verify_manifest.py`; не
переносить R&D-код в production и не включать runtime без отдельного решения владельца.
