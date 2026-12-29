# HANDOFF-KIMI — переезд в Kimi Code

> **АРХИВ (2026-11-19). НЕ АВТОРИТЕТ.** Устарел: остров Casting снят (run-20261122-172846),
> DATA-1/SI/Arrhenius закрыты (run-210556/221442), TimeRate закрыт (run-223233), комната
> играбельна (PLAY1 8/12 к приёмке). Текущее состояние: `Game/docs/STATUS.md` +
> `SESSION-2026-11-23b.md`. Порядок чтения — AGENTS.md §8.

## Актуальное состояние — 2026-11-19 16:15 (сессия Qwen: закрыты PH0, FI1-3, CS1-4, L3, CR1-4, fix-crash, MAT-R3)

- **Инструменты**: Monolith v0.24.0 UE5.8 подключён к Qwen (`.qwen/settings.json` →
  monolith_proxy.exe → localhost:9316); 18 UE-скиллов в `.qwen/skills/`. Активация —
  рестарт Qwen + запущенный редактор; проверка `/mcp` + `monolith_status()`. Порт 9316
  слушает все интерфейсы — рекомендуется firewall-правило. Offline: monolith_query.exe.
- **Мастер-план принят**: `Game/docs/MASTER-PLAN.md` (аудит кода/технологий UE 5.8,
  тиры T0–T4, очередь сессий). Развилки решены: F1 — ГИБРИД (GC объекты + воксели
  terrain, решение человека); F2 — свой RuneFieldChaos; F3 — свой пул чанков + Mass
  для существ; F4 — Affinity авторитет; F5 — spike SetGravityDirection; Casting-остров
  подключить при CS3. Запись в канон §14 — за человеком.
- **Аудит кода** (полностью в MASTER-PLAN §1.3): 292 теста; данные-ассеты есть, но
  production их не читает (switch RuneEffects.cpp:331) → DATA-1; Casting — остров;
  угловой момент не реализован (флаги); игровое время — заглушка → WD0; CR1 — 11
  существ вместо 15; корневой Game.uproject — leftover.
- **PH0/MAT-C2 — ЗАКРЫТ (pass)**: PreSolve-callback читает контейнер контактов solver'а
  каждый шаг; expiry 0; wake pump сохранён (sleeping-контакты эмпирически выпадают из
  visitor'а); площадь патча = overlap world-AABB на плоскости контакта (hull манифолда
  занижал: 0.12 vs 0.16). Три корня доказаны: (1) фикстуры не.stepали solver — World->Tick
  недостаточно, применён проверенный Runes-идиом SetUpForFrame+StartFrame/WaitPhysScenes/
  EndFrame; (2) FPhysicsSolverBase.cpp:492-500 диспатчит PreSimulate всем SimCallbackObjects
  без проверки опции → no-op override OnPreSimulate_Internal; (3) модель площади.
  **8/8 green: run-20261119-142637** (ContactGraph×4, HeatSpreads=FI1, ContactOxidation=FI2,
  ExchangeConservesEnergy, FireSpreads=FI3). field-gates FI1/FI2/FI3 = pass. Assert'ы не менялись.
- **CS2 — ЗАКРЫТ (pass)**: fixture с настоящим ULocalPlayer (NewObject+SetPlayer) +
  SpawnPlayerCameraManager + UpdateCamera; **3/3 green: run-20261119-142952**. Production не менялся.
  CS4 BlocksAim требует того же ULocalPlayer-паттерна в UI/ChainBuilderTests.cpp (следующая задача).
- **Оркестрация кодеров**: три параллельных кодера в непересекающихся зонах (CS2 fixture /
  208 имён MAT-R3 / CR3 Soil), сборки только у основной сессии (мьютекс). CS2 верифицирован;
  CR3 закрыт (EcologicalSalt green run-20261119-145214, фикс кодера в Creature/*);
  MAT-R3 карта готова: 208 расхождений = 36 create_new + 172 ambiguous + 0 чистых rename
  (docs/data/asset_name_reconciliation.csv, summary.json, reconcile_asset_names.py) —
  нужно решение по ambiguous и editor-side rename (Monolith, редактор офлайн).
  Правила ANTI-LOOP/один-гейт — для подсессий, не для основной (уточнение пользователя).
- **CS4 — ЗАКРЫТ (pass)**: 5/5 ChainBuilder green run-20261119-145015. Фиксы: ULocalPlayer
  в BlocksAim-fixture, OnChainChanged → UFUNCTION(), DT_RunePresentation retyped, уникальное
  имя мира fixture (NAME_None → WorldSettings collision, LevelActor.cpp:586).
- **L3 — ЗАКРЫТ (pass)**: CombatIntegration green run-20261119-145015. Внешний блокер снят:
  DT_RunePresentation пересоздан с нативным FRunePresentationRow (44 строки, Icon/Gesture
  сохранены где были) через новую C++-утилиту UDataTableTools::SetTableRowStruct
  (RowStruct read-only в Python) + commandlet docs/data/fix_rune_presentation_dt.py.
  PRESENTATION_ART_PENDING: иконки/жесты null до арт-маппинга (косметика).
- **CR3 — ЗАКРЫТ (pass)**: EcologicalSalt green run-20261119-145214; CR4 разблокирован.
- **CS3 — ЗАКРЫТ (pass)**: UCastPresentationComponent (таймерный, CANON §2) + хуки кастера;
  Impulse мгновенно, Cast 0.4с/окно 0.15с с полным refund, Ritual 2.5с канал → урон прерывает,
  50% refund + Void растёт (канон §7). 3/3 green run-20261119-161353.
- **CR4 — ЗАКРЫТ (pass)**: Пожиратель (дренаж жизни/самолечение/Resistance/соль после смерти),
  Скорпион (патруль/костяные осколки/хвост+проклятие), Yearner (неубиваем/leash/аура will-loss/
  fade после смерти якоря). 3/3 green + 4 регрессии Creature, run-20261119-161353 (10/10).
- **Урок fixture-времени (общий для всех будущих тестов)**: `++GFrameCounter` перед каждым
  `World->Tick` — TickTaskManager.cpp:624 и TimerManager.h:466 пропускают тик при неизменном
  GFrameCounter (World->Tick его не двигает). Большие dt клампятся (1.0с → 0.4с в тик-функциях) —
  мелкие шаги 0.1с. Без GameMode нужен `GetWorldSettings()->NotifyBeginPlay()`.
- **WD0 — ЗАКРЫТ (pass)**: UGameTimeSubsystem (World/*, таймер 1с, CANON §2), сутки 1200с
  default (канон молчит — CANON_AMBIGUITY, закрепить человеку), ночь = вторая половина;
  DaylightOnly-заглушка в дропе заменена (legacy fallback только без мира). Тесты
  GameTimeAdvances/DayNightCycle/DropDaylightGameTime + 6 регрессий Creature green
  (run-20261119-162146 + boundary-фикс 3.3с). Гейты: World/world-gates.json (WD1-3 open).
- **КАНОННАЯ ПРАВКА (пользователь, 2026-11-19)**: Забвение приходит ТОЛЬКО от действий
  игрока, никогда само по себе (ни по таймеру, ни по дням). CANON.md:339 и
  GAME-DESIGN-CANON.md:119/208 содержат устаревшее «через N игровых дней» — правка канона
  и запись §14 за человеком. WD3-кодер получил уточнение: ForgetZone только из хука
  действия игрока; тесты ZonePersistsAcrossDays (время НЕ стирает) + ZoneForgetsOnPlayerAction.
- **В работе (кодеры)**: DATA-1 (данные в production: RuneEffects/FieldState из ассетов,
  parity-first). Зона DATA-1: Runes/RuneEffects.*, Runes/FieldState.h, Data/*ParityTests.
  Сборки только у основной сессии.
- **Очередь дальше**: верификация DATA-1/WD0 → PA1/PA2 → WD3 персистентность → AI1–AI4 →
  планета A–F. Долги API: публичный RefundChannel/drain в ResonanceComponent; bestiary 14/15;
  PRESENTATION_ART_PENDING. Отчёт дня: `Game/docs/SESSION-REPORT-2026-11-19.md`.

## Актуальное состояние — 2026-11-19 (сессия Qwen, канон сверен)

Источник истины по гейтам: `Game/Source/Game/Materials/mat-gates.json`,
`field-gates.json`, `creature-gates.json`, `cast-speed-gates.json`. Канон
обновлён по прямому указанию пользователя (записи §14 от 2026-11-19).

- Сборка GameEditor зелёная: RESULT=0, C:/Temp/ue-runs/build-20261119-123121.log.
  Прогон 19 тестов RESULT=0 TESTS_OK: run-20261119-123121 (Data×4, ReactionData×3,
  Enthalpy non-contact×4, legacy Materials×7, FireSpreads).
- **MAT-H2 pass**: согласованность фаз энтальпии. Air получил точки 63/81 K,
  Lava 1200/3000 K при 1500 K; `ToProfile` инициализирует Phase по температуре.
  Исправлен `ReactionData.ContactHeatAddsEnergyOnce` (воздух числился Solid).
- **MAT-R3 данные pass, ассеты частично**: генератор выводит способности
  (oxidizes/chars/cracks_frozen/freezable), flammable, magic_cond,
  brittle_response из phystype/category; aff нормализован к EElement
  (Water→Ice, Air→Wind, Earth→Nature). `EMaterialType` приведён к канону §5
  (10 значений: добавлены Soil/Fiber/Food — код имел 7, импорт отклонял 801 строку).
  `ImportFromRow` парсит flammable; новый тест `Game.Data.MaterialCapabilities`.
  Пайплайн exit 0, 4402 строки, 0 невалидных aff, 0 collateral-изменений.
  Переимпортировано 4194/4400 ассетов (скрипт ищет существующие по id через
  AssetRegistry). **Остаток 208**: CSV-id расходятся с историческими именами
  ассетов (Flora/Wood варианты, напр. BleedingIvy*) — нужна сверка имён,
  отдельная сессия. Дубликаты удалены, ассетов ровно 4400.
- **MAT-C2 BLOCKED (redesign)**: callback Chaos ContactModification срабатывает
  только на удар, не на resting-шагах (эмпирически: batches=0 на resting даже
  при отключённом сне тел). Граф контактов голодает → долгий теплообмен и
  контактное окисление не работают. Экспериментальные правки откатаны к
  baseline 4094b5f3. Diagnosis: mat-gates MAT-C2, runs 20261119-103857…110905.
- **field-gates**: FI3 FireSpreads pass (run-20261119-123121). FI1 HeatSpreads /
  FI2 ContactOxidation ПЕРЕОТКРЫТЫ — evidence от 17.11 предшествует MAT-C2;
  на текущем коде FI2 падает, FI1 current fixture не прогонялся зелёным.
- Не изменилось с 17.11: CS2/CS4 in_progress (ANTI-LOOP исчерпан, нужна fixture
  с настоящим ULocalPlayer/camera manager), CR3 open (Soil→SaltPanSoil на 3000 uu),
  CR4 blocked; внешний блокер DT_RunePresentation row-type не перепроверялся.
- Следующие сессии (по одному гейту): (1) MAT-C2 redesign графа контактов →
  re-verify FI1/FI2 + ContactGraph×4 + ExchangeConservesEnergy; (2) сверка 208
  имён CSV↔ассет → полный переимпорт; (3) CS2 camera fixture; (4) CR3 Soil.

## Актуальное состояние координатора — 2026-11-17 12:12 +05:00 (устарело, см. выше)

- Базовая сборка main подтверждена: RESULT=0 BUILD_OK, C:/Temp/ue-runs/build-20261117-092815.log. Полный regression не запускался.
- CR1/CR2 остаются pass. CR3 по-прежнему не принят после RESULT=12 в run-20261117-092029 (Soil на 3000 uu стал SaltPanSoil); CR3/CR4 в этой линии не продолжались.
- CS2 не закрыт. Запуски 092851 и диагностический 094129 вернули RESULT=12 для CasterRitualZeroes и CasterVoidScales. CS2DIAG доказал PlayerCameraManager=null: State=Playing, pawn=(15000,500,300), ViewTarget=PlayerController_0 и CamLoc=(0,0,0), direct trace bHit=0. CacheTime=-1 является sentinel диагностики, не доказательством stale cache. Следующая fixture-гипотеза: SpawnPlayerCameraManager при null; она НЕ проверена. Production trace и assertions не менялись. Evidence: Game/Saved/Logs/Tests-20261117-094129.log:2504-2505,2522-2529; Game/Saved/Automation/run-20261117-094129/index.json. ANTI-LOOP исчерпан.
- Read-only карта подтвердила существующие production-пути Runes/RuneMatrix/RuneCaster/RuneLoadout, материалов 3B, разрушения, L_TestRoom/TestRoomGameMode и rune input. CastPipeline остаётся test-only. Выбраны только два существующих, но не подключённых класса: UChainBuilderWidget и UEnemyComponent. Новых боевых, рунных или UI-подсистем не создавалось.
- INT-UI: APlayerCharacter теперь создаёт существующий ChainBuilder при possession локальным PC, добавляет его в viewport, связывает компоненты, переключает по Tab и блокирует cast при открытом меню. Первая проверка RESULT=1 (UHT private BlueprintReadOnly), вторая RESULT=12 failed=1 total=5: LockedBelow200, FifteenSlots, TruncatesEmpty и PreviewMatchesApply прошли; BlocksAim упал, поскольку fixture PC нелокальный и CreateWidget вернул null. Report Game/Saved/Automation/run-20261117-120309/index.json. Последующий guard IsLocalPlayerController устранил UI error из CombatIntegration; UI после guard НЕ перезапускался по ANTI-LOOP. Следующая fixture должна создать настоящий ULocalPlayer. CS4 остаётся in_progress.
- INT-AI: AEnemyCharacter создаёт существующий UEnemyComponent через CreateDefaultSubobject; CombatIntegration получает его от production enemy вместо ручного NewObject. Запуски 120430 и 120741 вернули RESULT=12. Во втором нет UI/PIE error и нет failed combat assertions, но остаётся LogDataTable Error: DT_RunePresentation имеет несовместимый row type; автоматика помечает тест Fail. Внешняя зависимость: RuneCasterComponent.cpp:438-439, GetAllRows<FRunePresentationRow>. Report Game/Saved/Automation/run-20261117-120741/index.json. L3 переведён в in_progress, гейт не объявлен пройденным; кастер и asset не изменялись.
- Живая проверка комнаты после интеграционных изменений НЕ выполнялась: обе принятые к запуску проверки остановлены по ANTI-LOOP, а сохранённые PIE-скрипты в репозитории отсутствуют. Не выдавать сборку или assertions за зелёный гейт: точные команды завершились RESULT=12. Следующая отдельная сессия должна сначала разрешить внешний DT_RunePresentation row-type mismatch, затем повторить только CombatIntegration; UI и CS2 продолжать независимо с новыми fixture-сессиями.

## Архив состояния — 2026-11-17 09:24 +05:00

- SYNC-0 закрыт и подтверждён: CR1/CR2 pass. Оба CR2 теста в main вернули RESULT=0 TESTS_OK total=2; report Game/Saved/Automation/run-20261116-234500/index.json.
- A1 реализован только в Magic/CastSpeedTests.cpp: активная зарегистрированная UCameraComponent на root pawn, направление +X, контроллер переведён из Spectating в Playing. Production trace и assertions не изменены. Две проверки завершились до запуска тестов: RESULT=1 в C:/Temp/ue-runs/build-20261117-090341.log (неверный include, исправлен) и RESULT=1 в C:/Temp/ue-runs/build-20261117-090536.log (чужая утечка макросов StellarPhysics). CS2 остаётся in_progress; после последующей зелёной сборки тесты A1 не перезапускались из-за ANTI-LOOP.
- B1 реализован в Creature/*: UEcologicalEffectSubsystem, OnDeath-listener, canonical Devourer effect и Game.Creature.EcologicalSalt. Первая проверка RESULT=1 (build-20261117-091649.log, внешний unity-блокер). Вторая собрала GameEditor, но тест вернул RESULT=12: Soil outside 20 m expected Soil, actual SaltPanSoil. Test log Game/Saved/Logs/Tests-20261117-092029.log; report Game/Saved/Automation/run-20261117-092029/index.json. CR3 open, CR4 заблокирован зависимостью.
- BUILD-FIX-1 изменил только Physics/StellarPhysics.cpp: push/pop для UENUM, USTRUCT, GENERATED_BODY, UPROPERTY, GAME_API и undef маркера. Общая сборка C:/Temp/ue-runs/build-20261117-092029.log завершилась Result: Succeeded.
- Обе линии A1/B1 остановлены после двух неудачных проверок. Для следующей сессии: сначала найти причину преобразования Soil на 3000 uu и исправить CR3 без ослабления assertions; CS2 требует отдельной новой проверки после остановки ANTI-LOOP. CS3/CS4 ждут CS2, CR4 ждёт CR3. Независимые FI1/PA1 не начаты.

## История SYNC-0 — 2026-11-16 23:45 +05:00

- SYNC-0 завершён: пять точечных unity-исправлений RuneRoom, CR2 DispatchBeginPlay и fixture-изменения CastSpeedTests перенесены из CS2-work без wholesale copy. RuneCasterComponent не изменён.
- CR1 и CR2: pass. В основном репозитории Game.Creature.DropChance и Game.Creature.DropBlockedByConstraint прошли с RESULT=0 TESTS_OK total=2. Build log: C:/Temp/ue-runs/build-20261116-234500.log. Test log: C:/Users/Hasee/Desktop/projekt/Game/Game/Saved/Logs/Tests-20261116-234500.log. Report: C:/Users/Hasee/Desktop/projekt/Game/Game/Saved/Automation/run-20261116-234500/index.json.
- CS1: pass. CS2: in_progress. CasterRejectsLong проходит в CS2-work; CasterRitualZeroes и CasterVoidScales падают из-за trace miss с CamLoc=(0,0,0). SetViewTarget и SetControlRotation не помогли. Игровую трассировку не менять.
- Следующие независимые задачи: A1 — явная UCameraComponent только в Magic/CastSpeedTests.cpp; B1 — CR3 EcologicalEffectSubsystem только в Creature/*. Сборки выполняются последовательно.
- Ниже сохранён исторический журнал на 21:10. При противоречии новее этот блок и gate-JSON.

Состояние на 2026-11-16 21:10 +05:00. Проект: Sangius Terra, Unreal Engine 5.8, C++.
Корень git: `C:\Users\Hasee\Desktop\projekt\Game`. UE-проект: `...\Game\Game`.

**Читай в этом порядке:** `AGENTS.md` (правила, короткий) → этот файл →
`Game\docs\CANON.md` раздел 15 → `Game\docs\IMPLEMENTATION-PLAN-CPP.md`.

---

## 0. Первое действие в новой сессии

```
powershell -ExecutionPolicy Bypass -File tools\ue\build_ue.ps1
```

Ожидаемо `RESULT=0`. Если нет — смотри раздел 6, там точка отката.

Потом — раздел 4, пункт 1 (CS2). Это единственная задача, которая блокирует две другие.

---

## 1. Что сделано в этой сессии

| Что | Доказательство |
|---|---|
| Сборка `GameEditor` зелёная | `RESULT=0`, `C:\Temp\ue-runs\build-20261116-194055.log` |
| Найдена причина 84 ложных ошибок | `Game\Saved\UnrealBuildTool\BuildConfiguration.xml`, в git |
| Исправлены unity-конфликты в 9 файлах | коммит `4234949f` |
| Защита от потери файлов | `tools\ue\safe_replace.ps1`, `tools\ue\snapshot.ps1` |
| `.gitignore` починен | 11 файлов сборки убраны из индекса |
| Канон: раздел 15 | `Game\docs\CANON.md` |
| Правила для агентов | `AGENTS.md` (новый) |
| Рецепты кодеров перенесены в репозиторий | `Game\docs\agents\C6,C8,C10` |

### Главное открытие: 84 из 133 ошибок были ложными

Предыдущий хендофф утверждал, что сломаны два тестовых файла. В логе
`build-20261116-172909.log` было 133 ошибки в десяти файлах, шесть из них боевые.

Причина большей части: **UBT перешёл в adaptive non-unity build по `git status`**.
Как только в папке появился репозиторий, UBT стал выдёргивать каждый незакоммиченный
`.cpp` из его unity-блоба и собирать отдельно. Десять файлов модуля `Game` никогда не
собирались вне unity и не несут своих транзитивных include — они падали с
`C2872`/`C2084`/`C2011`, которые не являются ошибками кода.

Лечится `bUseAdaptiveUnityBuild=false`. **Этот файл не трогать.**

Второй слой: пересборка блобов сдвинула соседство файлов, и в один translation unit
попали одноимённые помощники из анонимных namespace плюс протёкшие `using namespace`.

### Что именно исправлено в коде

| Файл | Правка |
|---|---|
| `RuneRoomSparseFractureTest.cpp` | 14× `EFailure::` → `RuneRoomSparseFracture::EFailure::` (это enum фрактуры, не Voxel — `RuneRoomSparseVoxel::EFailure` вообще не существует); лямбда `CheckReject` принимает квалифицированный тип; `MaxCells` → `RuneRoomSparseVoxel::MaxCells` |
| `RuneRoomMeshJobsTest.cpp`, `RuneRoomFractureDispatch.Test.cpp`, `RuneRoomMeshPublishIntegrationTest.cpp` | `EResult` → `RuneRoomSparseVoxel::EResult`; `EFailure`/`FResult` → `RuneRoomMeshJobs::` |
| `RuneRoomMeshJobs.cpp` | `EResult` → `RuneRoomSparseVoxel::EResult` |
| `RuneRoomSourceIntegration.Test.cpp`, `RuneRoomSourcePreparation.cpp` | `FResult` → `RuneRoomVoxelSource::FResult` (конфликт с `RuneRoomPairImpact::FResult`) |
| `ThermalPropagationSubsystem.cpp` | помощники получили префикс `Thermal*`: `FindPrimitive` конфликтовал с `MaterialContactReactions.cpp` |
| `RuneLocomotionBindings.cpp` | `GetEim` → `LocomotionGetEim`: конфликт с `RuneInputRuntimeBindings.cpp` |
| `RuneInputVariantADedupTest.cpp` | `SlotActionPaths`/`SlotKeys` → `DiskSlot*`: `C4459`, тень на глобальные массивы |
| `RuneCasterComponent.cpp` | `CastAtCursor` повторно ищет `Loadout`, если кэш из `BeginPlay` пуст |

---

## 2. Две потери файлов и одна порча за день — системная проблема

| Время | Файл | Что стало |
|---|---|---|
| 15:21:47 | `Runes\RuneCasterComponent.cpp` | 25 КБ → 1 байт |
| 15:22 | `Materials\FieldInteractionTests.cpp` | перезаписан; тест `HeatSpreads`, прошедший в 15:12, исчез |
| ~17:30 | `Runes\RuneRoomSparseFractureTest.cpp` | слепая regex-замена `EFailure::` на неверный namespace, 14 мест (исправлено) |

Механизм потерь один: запись файла целиком вместо точечной правки. Связь второй
потери с первой — вывод по времени записи (минута разницы), а не доказанный факт. Кастер восстановлен вручную
(490 строк). **`HeatSpreads` восстановить нечем** — см. раздел 3.

Поэтому в `AGENTS.md` пункт 1 железный: файлы больше 10 КБ целиком не писать, только
`safe_replace.ps1`. Он отказывается работать при неуникальном якоре, сжатии больше 20%,
схлопывании в заглушку и NUL-байтах. Проверен в обе стороны.

---

## 3. FI1 — гейт стоит на тесте, которого больше нет

`Game\Source\Game\Materials\field-gates.json` говорит `FI1: pass`, evidence ссылается на
отчёт. Отчёт настоящий:

```
Saved\Automation\run-20261116-151204\index.json → Game.Materials.HeatSpreads :: Success
```

Но исходника теста **нет ни в рабочем дереве, ни в одном коммите**:
`git log --all -S HeatSpreads` находит только строку в самом `field-gates.json`.
`FieldInteractionTests.cpp` (1869 байт, 15:22) содержит только `Game.Materials.ContactOxidation`.

Вывод: тест существовал, прошёл в 15:12, и через десять минут был уничтожен перезаписью
файла — вместе с кастером.

**Что делать:** либо написать `Game.Materials.HeatSpreads` заново (распространение тепла
между соседними `UMaterialStateComponent`, логика в `ThermalPropagationSubsystem.cpp`,
константы `ThermalTickSeconds=0.25`, `ThermalContactRadius=200`, `ThermalMaxNeighbours=64`),
либо честно перевести FI1 в `open`. Оставлять `pass` без исходника нельзя.

---

## 4. Что делать дальше — по приоритету

### 1. CS2: доказать цену каста (блокирует CS3 и CS4)

Файлы: `Game\Source\Game\Magic\CastSpeedTests.cpp`, при необходимости
`Game\Source\Game\Runes\RuneCasterComponent.cpp`.

Тесты уже написаны. Два падают:

```
Game.Magic.CastLimits.CasterRitualZeroes  — 'twelve rune ritual succeeds' to be true
Game.Magic.CastLimits.CasterVoidScales    — 'impulse succeeds' to be true
Game.Magic.CastLimits.CasterRejectsLong   — проходит
```

`CastAtCursor()` возвращает `false` уже после гейта скорости: цепочка валидна, лимит
проходит, отказ дальше. Порядок проверок в `CastAtCursor`:

1. `!OwnerPawn` — фикстура спавнит `ADefaultPawn` и делает `Possess`, скорее всего ок
2. `!PC` — спавнится голый `APlayerController`
3. `!bHit || !Hit.GetActor()` — трассировка от `GetPlayerViewPoint`

**Главный подозреваемый — третий.** Фикстура (`MakeFixture`, строка ~140) ставит pawn в
`(15000, 500, 300)`, цель `ADummyTarget` — на `+500` по X от него. У голого
`APlayerController` нет `PlayerCameraManager`, и `GetPlayerViewPoint` может вернуть
мировое начало — тогда луч уходит в пустоту.

**Порядок работ:**
1. Доказать, какая проверка отказывает. Кастер уже логирует два случая
   («chain %d exceeds limits», «no URuneLoadoutComponent»), поэтому тишина в логе
   означает отказ на шаге 2 или 3. Добавить по одному `UE_LOG` на ветку.
2. Чинить **фикстуру**, а не игру: задать явную точку зрения или камеру.
3. Трогать `RuneCasterComponent` только если тест докажет его неправоту. Трассировка от
   pawn вместо контроллера — **геймплейное решение**, молча не менять; записать в
   evidence как открытый вопрос.

Не ослаблять assert'ы.

### 2. CR2: тесты выпадения предметов

Файлы: `Game\Source\Game\Creature\*`. Компонент `CreatureDropComponent` готов, нет двух
тестов: `Game.Creature.DropChance`, `Game.Creature.DropBlockedByConstraint`.

Грабли, на которые я уже наступил (не повторяй):
- `UHealthComponent::OnDeath` — **динамический** multicast-делегат, `AddLambda` к нему
  не применить. Нужен слушатель-`UCLASS` с `UFUNCTION`, либо подсчёт заспавненных
  `ACreatureMaterialDrop` через `TActorIterator`.
- `Health` в секции `protected:` (`HealthComponent.h:31`), `ApplyHeal` выходит сразу
  при `IsDead()` — мёртвое существо не оживить. На каждую смерть нужен свежий актор.
- Правило, которое надо подтвердить: материал с гейтом (`TearSilver`=`RequiresIsa`,
  `AncientAlloy`=`WillOnly`) при убийце без тега даёт **1 сырую единицу**, с тегом —
  полный выкаченный счёт.

### 3. CS3: презентация по скорости

Новый `Magic\CastPresentationComponent.h/.cpp`. Impulse 0 с, Cast 0.4 с, Ritual 2.5 с.
Прерывание ритуала уроном: возврат 50% резонанса, Void не тратится.
Тесты: `Game.Magic.Presentation.ImpulseInstant`, `.CastWindow`, `.RitualInterrupt`.

### 4. CS4: меню цепочек 5×3

`UI\ChainBuilder*`. Зависит от `GetLastCastSpeed()` из CS2.
`Game.UI.ChainBuilder.LockedBelow200` уже проходит.

### 5. FI2, FI3 + восстановление FI1

`Materials\Thermal*`, `Materials\Reaction*`. См. раздел 3.

---

## 5. Состояние гейтов (проверено)

```
done:        build-test, infrastructure, linkowner, p5 (Casting), combat,
             data, level, magic, materials, p4, stellar, p3, chem, em
in_progress: cast-speed (CS1 pass, CS2 in_progress, CS3 open, CS4 in_progress)
             creature  (CR1 pass, CR2/CR3/CR4 open)
             field     (FI1 "pass" но без теста, FI2/FI3 open)
blocked:     fix-crash (G1 pass, G2/G3 blocked)
```

**`fix-crash-gates.json` стоит перепроверить.** G2 заблокирован причиной
«отсутствует `FieldState.gen.cpp`, сборка не подтверждена» — это диагностика той эпохи,
когда сборка была сломана. Сейчас сборка зелёная, блокировка может быть устаревшей.

---

## 6. Точки отката

```powershell
# текущая зелёная сборка
git show 4234949f --stat

# если RuneCasterComponent.cpp снова обнулится
git show 4234949f:Game/Source/Game/Runes/RuneCasterComponent.cpp > Game\Source\Game\Runes\RuneCasterComponent.cpp

# состояние до восстановления кастера
git show 877d982e --stat
```

История:

```
0c599cb3 auto: 2026-11-16 19:48:45
47cd7aad docs: correct handoff; CANON 15 build discipline; protection scripts
dca472f0 auto: 2026-11-16 19:44:10
4234949f fix: unity-build ambiguities, EFailure qualifier, named NS helpers; build RESULT=0
2c1511af docs: handoff for next session
500e4799 WIP: recovered RuneCasterComponent, CS2 cost path, materials synced 4400/4402
877d982e baseline: state before RuneCasterComponent recovery
```

---

## 7. Инструменты переехали в репозиторий

Раньше жили только в `C:\Temp` — то есть пропали бы при чистке. Теперь скопированы:

| Путь | Назначение |
|---|---|
| `tools\ue\build_ue.ps1` | сборка и тесты, коды возврата в `AGENTS.md` |
| `tools\ue\safe_replace.ps1` | якорная замена с защитой от усечения |
| `tools\ue\snapshot.ps1` | автокоммит перед сборкой |
| `tools\ue\run_tests.ps1` | прогон тестов отдельно |

Оригиналы в `C:\Temp` оставлены: на них ссылаются рецепты планировщика goose.
**В Kimi Code используй пути `tools\ue\*`.**

---

## 8. Планировщик goose остаётся позади

**Все три задания уже поставлены на паузу** (2026-11-16 21:12, `schedule.json`). Если goose держит расписание в памяти — продублируй паузу в окне Scheduler.
Иначе goose-кодер и Kimi будут писать одни и те же файлы (`CastSpeedTests.cpp`,
`Creature\*`) и драться за мьютекс сборки. Это нарушение правила «один писатель на файл».

Его состояние: `C:\Users\Hasee\AppData\Roaming\Block\goose\data\schedule.json`.
Было 11 заданий (6 копий C7, 4 копии C6, 1 пробник), осталось 3: C10 и C8 активны,
C6 на паузе. Резервные копии рядом: `schedule.json.bak-20261116-201424` и `-205637`.

**Важно:** cron у C8 и C10 разведён по разным минутам (`0,10,20...` против `5,15,25...`),
потому что сборка держит глобальный мьютекс — два одновременных запуска дают `RESULT=11`
и слот сгорает. Если в Kimi Code будет своя параллельность, правило то же: **один
сборщик в один момент**.

Тексты рецептов сохранены в `Game\docs\agents\`. Это описания ролей с правилами
владения файлами — пригодятся как ТЗ, даже без планировщика.

Оговорка: `last_run` у заданий — `10:50`, хотя они не на паузе. Похоже, goose держит
расписание в памяти и правку файла не подхватил. Для переезда это неважно.

---

## 9. Открытые вопросы по игре (нужно решение человека)

1. **Луч каста в тестах** — чинить фикстуру или менять кастер на трассировку от pawn?
   Влияет на геймплей. См. раздел 4, пункт 1.
2. **FI1** — писать `HeatSpreads` заново или переводить гейт в `open`?
3. **Потеря рун при Забвении** — временная или необратимая? Не решено.
4. **Кровь Дракона** — как пробуждается? В коде пока флаг и множитель +50%.
   Отложено до этапов 3–4.
5. Решено и не обсуждается: пороги каста 100/200/400; меню 5×3; ритуал прерывается
   уроном с возвратом 50%.

---

## 10. Быстрая проверка, что всё на месте

```powershell
cd 'C:\Users\Hasee\Desktop\projekt\Game'
git log --oneline -7
(Get-Item Game\Source\Game\Runes\RuneCasterComponent.cpp).Length          # ~15200, НЕ 1
(Get-Item Game\Source\Game\Runes\RuneRoomSparseFractureTest.cpp).Length   # ~47300
Get-Content Game\Saved\UnrealBuildTool\BuildConfiguration.xml             # bUseAdaptiveUnityBuild=false
cd Game\docs\data; python material_pipeline.py                            # 4402, doc agreement: OK
```

Последняя строка требует `set PYTHONIOENCODING=utf-8`, иначе падает на кириллице в выводе.
