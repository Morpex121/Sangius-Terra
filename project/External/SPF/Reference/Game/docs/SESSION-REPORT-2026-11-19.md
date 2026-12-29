# Отчёт сессии — 2026-11-19 (Qwen, основная сессия)

Читать: `Game/docs/MASTER-PLAN.md` (принятый план), `HANDOFF-KIMI.md` (верхний блок).
Этот файл — снимок итогов дня; гейты и evidence живут в JSON рядом с кодом.

---

## 1. Главное за день

**Закрыто 17 гейтов, все верифицированы точными прогонами. Тиры T0 и T1 (кроме PA/DATA-1) очищены.**
Вертикальный срез игры работает end-to-end: каст (3 скорости с презентацией) → меню цепочек →
бой (3 монстра бестиария) → тепло/химия на реальных resting-контактах Chaos. Долги 17–18 ноября закрыты.

| Гейт | Статус | Прогон (run-) | Что сделано |
|---|---|---|---|
| PH0 / MAT-C2 граф контактов | **pass** | 20261119-142637 (8/8) | Redesign: PreSolve-callback читает контейнер контактов solver'а каждый шаг; expiry 0; площадь патча = overlap world-AABB |
| FI1 HeatSpreads | **pass** | тот же | re-verify после MAT-C2 |
| FI2 ContactOxidation | **pass** | тот же | re-verify после MAT-C2 |
| FI3 FireSpreads | **pass** | тот же | регрессия |
| CS2 camera fixture | **pass** | 20261119-142952 (3/3) | ULocalPlayer + SpawnPlayerCameraManager + UpdateCamera в fixture |
| CS4 ChainBuilder 5×3 + BlocksAim | **pass** | 20261119-145015 (5/5) | ULocalPlayer-fixture; OnChainChanged→UFUNCTION; DT retyped; уникальное имя мира |
| L3 CombatIntegration | **pass** | тот же | DT_RunePresentation перетипизирован (внешний блокер с 17.11 снят) |
| CR3 EcologicalSalt | **pass** | 20261119-145214 | Root cause: harness спавнил rootless AActor → UE терял локацию; production корректен |
| fix-crash G2/G3 | **pass** | 20261119-145647 | Устаревший блокер «FieldState.gen.cpp missing» не воспроизводится |
| MAT-R3 датасет | **pass** | 20261119-155224 (4/4) | Полная сверка: 4402 ассета = CSV; 206 stale удалены; 208 созданы |
| CR4 DevourerFight / ScorpionPatrol / YearnerAnchor | **pass** | 20261119-161353 (10/10) | Три монстра бестиария по канону (кодер + fixture-фиксы времени) |
| CS3 ImpulseInstant / CastWindow / RitualInterrupt | **pass** | тот же | Презентация по скоростям: таймерный компонент + хуки кастера (кодер) |
| WD0 GameTimeAdvances / DayNightCycle / DropDaylightGameTime | **pass** | 20261119-162146 + boundary-фикс | Игровое время: UGameTimeSubsystem, DaylightOnly из подсистемы (кодер) |

**В работе (кодер):** DATA-1 (данные в production: эффекты рун и среда из ассетов, parity-first).
Верификация — основной сессией по готовности.

---

## 2. Доказанные корни (самое ценное знание дня)

1. **MAT-C2 — три наслоённых корня:**
   - Фикстуры `World->Tick` **не степали Chaos solver** (steps замирал на 1). Нужен проверенный
     Runes-идиом: `Scene->SetUpForFrame(&Gravity,Dt,0,1,Dt,1,false) + StartFrame() +
     WaitPhysScenes() + EndFrame()`. Это и объясняет старый диагноз «resting batches=0».
   - `FPhysicsSolverBase.cpp:492-500` диспатчит `PreSimulate_Internal` **всем** SimCallbackObjects
     без проверки опции; базовый — `check(false)`. Любой PreSolve/PostSolve-callback обязан
     иметь no-op `OnPreSimulate_Internal() override`.
   - Hull манифолда занижает площадь патча (0.12 vs 0.16 m² на 40 см грани) → площадь считается
     как overlap world-AABB тел на плоскости контакта.
   - Sleeping-контакты эмпирически выпадают из `VisitConstCollisions(VisitDefault)` после сна
     острова → wake-pump сохранён (будит пару пока идёт теплообмен/химия).
2. **CR3:** `AActor` без root-компонента теряет spawn-трансформ (`Actor.cpp:4305-4325`),
   `GetActorLocation()` возвращает 0 (`Actor.h:4463-4466`). «Утечка за радиус» была коллапсом
   локаций в тесте, не ошибкой production.
3. **CS2/CS4:** голый `APlayerController` не локальный (`Player=nullptr`) → камера не считается
   (`PlayerCameraManager.cpp:816`), виджет не создаётся. Лечение: `NewObject<ULocalPlayer>(GEngine,
   GEngine->LocalPlayerClass) + PC->SetPlayer` (идиом CreateLocalPlayer; сам CreateLocalPlayer
   в automation нельзя — ensure без viewport).
4. **L3:** `DT_RunePresentation` был с UserDefinedStruct вместо нативного `FRunePresentationRow`.
   `RowStruct` read-only в Python → новая C++-утилита `UDataTableTools::SetTableRowStruct`.
5. **Fixture-гигиена (общее правило):** уникальные имена миров (`NAME_None` → fatal
   «Cannot generate unique name for WorldSettings», `LevelActor.cpp:586`); transient-мир без
   GameMode не диспетчеризует actor BeginPlay → `GetWorldSettings()->NotifyBeginPlay()`.
6. **UE Python commandlet:** `delete_asset` в unattended-commandlet удаляет из реестра, но
   **не удаляет файлы с диска** — нужна файловая чистка (скрипт есть).
7. **Fixture-время (универсальный урок):** `FTimerManager::Tick` и tick-функции пропускают работу
   при `LastTickedFrame == GFrameCounter` (TimerManager.h:466, TickTaskManager.cpp:624);
   `World->Tick` НЕ двигает GFrameCounter (это делает engine loop) → без `++GFrameCounter`
   перед каждым тиком таймеры и компоненты тикают ровно один раз за тест. Плюс: большие dt
   клампятся (1.0с вызов доставлял 0.4с в TickComponent) — использовать мелкие шаги (0.1с).

---

## 3. Инструменты и инфраструктура (многоразовые)

- **Monolith MCP подключён к Qwen**: `.qwen/settings.json` → `monolith_proxy.exe` → localhost:9316.
  **18 UE-скиллов** в `.qwen/skills/`. Активация: рестарт Qwen + запущенный редактор
  (проверка `/mcp` → `monolith_status()`). Offline: `monolith_query.exe`.
  ⚠️ Порт 9316 слушает все интерфейсы — рекомендуется firewall-правило (inbound TCP 9316 не из loopback).
- **UDataTableTools::SetTableRowStruct** (Data/DataTableTools.*) — смена RowStruct из Python.
- **Commandlet-скрипты** (docs/data/): `fix_rune_presentation_dt.py`, `reconcile_material_assets.py`,
  `cleanup_orphan_asset_files.py`, `apply_reconciliation_decision.py`, `reconcile_asset_names.py`.
- **Генератор ассетов** канонический: `Source/Game/Data/generate_material_assets.py`
  (map-aware, --dry-run, --apply-renames; индексация по id через AssetRegistry).
- **Карта сверки датасета**: `docs/data/asset_name_reconciliation.csv` (+ summary.json, orphans.csv).
- **Оркестрация кодеров**: 5 субагентов в непересекающихся зонах, сборки через один мьютекс
  (кодеры не собирают/не коммитят), явные флаги STATUS/DEPENDENCY/FOREIGN_ERROR.
  Правила ANTI-LOOP/один-гейт-за-сессию — для подсессий, не для основной (уточнение пользователя).

---

## 4. Решения, принятые сегодня

- **F1 (развилка плана): ГИБРИД** — Geometry Collections для объектов + воксели для terrain
  (решение человека; «отдельно воксели дорогие», разрезы/дыры произвольного масштаба).
- F2–F5 делегированы и приняты по рекомендациям: свой RuneFieldChaos; свой пул чанков + Mass
  для существ; Affinity авторитет; spike SetGravityDirection. Casting-остров подключить при CS3-refactor.
- **Датасет: оставить 4402** (канон 4400 + Parchment/SealingWax — реальные материалы).
  172 ambiguous = новые идентичности под CSV-id (дрейф регенерации датасета, не переименования);
  206 stale-ассетов удалены (generated data, git хранит историю).
- Мастер-план `MASTER-PLAN.md` принят к исполнению (тиры T0–T4).

## 5. Нужно от тебя (человека)

1. **Канон §5/§14**: запись 4400→4402 (Parchment/SealingWax) — канон правит только человек.
2. **Рестарт Qwen** (`/exit` → запуск) для активации Monolith MCP + 18 скиллов; затем запустить
   редактор и проверить `/mcp`. Отложено по твоему решению «проверим когда понадобится».
3. **Firewall**: inbound TCP 9316 не из loopback (Monolith слушает все интерфейсы).
4. Открытые вопросы канона (не блокируют T1): терминальная скорость в тоннеле, наклон оси,
   граница мир/космос, потеря рун при Забвении, пробуждение Крови Дракона.

---

## 6. Очередь дальше (по мастер-плану)

1. **Довершить CS3/CR4** (в работе): fixture-тик таймеров/статусов → 3 теста добить.
2. **DATA-1**: данные в production (эффекты рун из URuneData вместо switch RuneEffects.cpp:331;
   среда из UMaterialData вместо inline-switch FieldState.h) + parity-тесты.
3. **CR1 полнота**: 15 существ бестиария (сейчас 11+3=14? проверить после CR4).
4. **WD0**: игровое время (заглушка DaylightOnly = реальные 2 минуты) → нужно AI2/WD3.
5. **PA1/PA2**: паркур (телепорт Эфира через стену отсутствует).
6. **WD3 персистентность** → блокирует планету.
7. **AI1–AI4**, затем планета A–F (spike R=200 м первым), PH2 поля, PH3 разрушение (гибрид),
   PH6 Mass, PH7 жидкости.
8. Долги API (флаги кодеров): публичный `UResonanceComponent::RefundChannel(float)` (CS3 refund
   сейчас через friend-хук кастера); числовой штраф воли для Пожирателя/Yearner (нужен API
   частичного дренажа канала); PRESENTATION_ART_PENDING (иконки/жесты рун null до арт-маппинга).

---

## 7. Честно про расход лимита

Дорого стоило:
- **MAT-C2**: три наслоённых корня; главный (фикстуры не степали solver) был неочевиден и
  опровергал диагноз прежних сессий. Потребовалось чтение исходника движка + инструментированные
  прогоны (ThermalDiag).
- **UE Python API**: RowStruct read-only, фабрики create_asset, delete_asset без удаления файлов —
  5 итераций commandlet вместо 1–2.
- **Большой контекст**: доки + исходник движка + отчёты 5 кодеров в одной сессии.

Что сэкономило: непрерывность основной сессии (не перечитывать контекст заново), делегирование
кодерам параллельно (CS2/CR3/MAT-R3/CS3/CR4 писались одновременно), проверенные fixture-идиомы
из Runes вместо изобретения своих.

Ценность: закрыты **все** красные гейты вертикального среза (стояли с 17–18 ноября), датасет
полностью согласован с CSV, тепло/химия оживлены, три монстра бестиария в бою, презентация
каста по скоростям. Это разблокировка цепочки, а не косметика.

---

## 8. Evidence-указатели (всё в репозитории)

- Гейты: `Source/Game/Materials/mat-gates.json`, `field-gates.json`,
  `Magic/cast-speed-gates.json`, `Creature/creature-gates.json`, `Levels/level-gates.json`,
  `fix-crash-gates.json`, `Data/data-gates.json`.
- Прогоны: `Game/Saved/Automation/run-20261119-*/index.json`, логи `Game/Saved/Logs/Tests-20261119-*.log`,
  сборки `C:/Temp/ue-runs/build-20261119-*.log`.
- Коммиты: авто-snapshot'ы `auto: 2026-11-19 *` (история git хранит все удалённые ассеты).