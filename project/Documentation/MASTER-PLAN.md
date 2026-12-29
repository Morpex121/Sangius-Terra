# SANGIUS TERRA — Мастер-план реализации

Обновлён: 2026-11-19 (сессия Qwen: аудит проекта, технологий и инструментов; решения по развилкам)
Статус: **принят к исполнению** (2026-11-19). F1 — гибрид (решение человека);
F2–F5 — по рекомендациям (делегировано исполнителю); Casting — подключить при CS3.
Запись решений в канон §14 — за человеком (канон агент не правит).
Основание: `CANON.md` — единственный авторитет по геймплею. Сводит в один граф зависимостей
`archive/IMPLEMENTATION-PLAN-CPP.md` (CS/CR/AI/FI/PA/WD, архив), `PHYSICS-MODERNIZATION-PLAN.md` (PH0–PH7),
`PLANET-PLAN.md` (A–F) и фактическое состояние гейтов. Не заменяет их и не меняет канон.

Дисциплина исполнения: `AGENTS.md` + канон §15. Одна сессия — один гейт. Snapshot до/после
каждой правки. Файлы >10 КБ — только `safe_replace.ps1`. Assert'ы не ослаблять. ANTI-LOOP:
две неудачные попытки одной проверки — стоп. Один сборщик в один момент. Один писатель на файл.

---

## 1. Текущее состояние (сверено 2026-11-19)

Сборка GameEditor зелёная: `RESULT=0`, `C:/Temp/ue-runs/build-20261119-123121.log`;
19 тестов OK: `run-20261119-123121` (Data×4, ReactionData×3, Enthalpy non-contact×4,
legacy Materials×7, FireSpreads).

### 1.1 Гейты по JSON-файлам состояния

| Зона | Гейты | Статус |
|---|---|---|
| Инфраструктура | build-test, infrastructure, linkowner G1 | done |
| Комната | L1/L2/L4, P1–P5 | pass |
| Бой/магия/данные | combat C1–C4, magic G1–G6, materials M1–M6, data, chem, em, stellar, p3/p4/p5 | done |
| Скорости каста | CS1–CS4 все pass (CS3 презентация закрыта run-20261119-161353) | cast-speed-gates.json |
| Бестиарий | CR1–CR4 все pass (три монстра в бою, run-20261119-161353) | creature-gates.json |
| Поля | FI1/FI2/FI3 pass (re-verify run-20261119-142637 после закрытия MAT-C2) | field-gates.json |
| Материалы | MAT-H1/H2/C2 pass; MAT-R3 данные pass, **208 ассетов** не переимпортированы | mat-gates.json |
| Уровни | L1–L4, P1–P5 pass (L3 закрыт: DT_RunePresentation retyped через UDataTableTools + commandlet) | level-gates.json |
| Fix-crash | G1 pass; **G2/G3 blocked** причиной «FieldState.gen.cpp missing» — диагностика эпохи сломанной сборки, вероятно устарела (сборка зелёная), требует перепроверки | fix-crash-gates.json |

### 1.2 Что работает / не работает (канон §13 + HANDOFF)

Работает: [Fehu, Isa] ломает камень; враг преследует и атакует; парирование стаггерит;
резонанс тратится и растёт; материалы помнят тепло; реакции определяются данными;
комната L_TestRoom играбельна (свет, меши, ввод — P1–P5 закрыты).

Не работает: устойчивый контактный теплообмен и окисление (MAT-C2); меню цепочек и
скорости каста в production (CS2–CS4); монстры бестиария (CR3/CR4); пространственная
симуляция полей; персистентность зон (WD3); планета; LLM для NPC.

### 1.3 Инвентаризация кода (аудит 2026-11-19, read-only)

Модуль `Game/Source/Game`: 122 `.h`, 177 `.cpp`. **292 автоматических теста**:
Runes 227 (+1 с опечаткой префикса `Game.Rune.*`), Materials 22, Magic 13, Physics 6,
UI 5, Data 5, Levels 5, Creature 4, Casting 4. Физическое ядро — самый развитый и
покрытый тестами слой.

| Папка | Факт |
|---|---|
| Runes (~150 файлов) | Ядро каста/поля (RuneEffects switch `ApplyRuneById:331`, RuneMatrix, Resonance, Loadout, Caster, Parkour Dash/ExplosionJump/GrapplePull); Chaos SI-слой (RuneFieldChaos sim-callbacks + леджер, RuneCapture ~15 файлов, RunePhysicsSceneSubsystem 40 КБ, фикс-шаг 1/60, бюджет тел); voxel/fracture (RuneRoomVoxelSource.cpp **543 КБ**, SparseVoxel, ConvexFracture, Hybrid); ~45 тестовых файлов |
| Materials (19) | Энтальпия (MaterialProfile), MaterialStateComponent, ThermalPropagationSubsystem (граф контактов, **сломан MAT-C2**), MaterialContactReactions, MaterialRegistrySubsystem (линейный скан), RunePhysicalMaterial |
| Creature (8) | UCreatureDefinition (11 канонических ID, не 15), CreatureDropComponent, EcologicalEffectSubsystem (радиус 2000 uu) |
| Magic (10) | CastPipeline (**test-only**), CastSpeedTests, CanonicalSpells, EnvironmentModifier, Progression, SilentOne. **CastPresentation (CS3) отсутствует** |
| Casting (10) | **Остров**: DispatchCast/ReplayProtection/TargetResolution/CastSnapshot не вызываются из production; `#ifdef P5_STANDALONE` ссылается на отсутствующий P5StandaloneUEStubs.h; в папке P5StandaloneTests.exe |
| Data | URuneData/UMaterialData : UPrimaryDataAsset **есть** (44/4400 ассетов), но реестры читают только тесты и python-импортёр; **production эффекты рун — switch, среда — inline-switch FieldState.h** |
| Combat/Characters | EnemyComponent (стейт-машина, DetectionRadius=800, **без perception**), Sword, StatusEffect (GameplayTags, не GAS); PlayerCharacter (EnhancedInput + ChainBuilder), EnemyCharacter |
| UI | ChainBuilderWidget (5×3, UMG кодом), RuneTestWidget (не в viewport) |
| Physics | StellarPhysics (фазы HotGravity→BlackHole), MaterialReactions, ChemTuning, EMTuning |
| Levels/NPC/Narrative | TestRoomGameMode + 5 интеграционных тестов; BasicNPC (заглушка); Narrative — 2 микрофайла без UE-интеграции |
| **Отсутствуют** | Папки AI/, World/, Data/Biome*; USaveGame/SaveGameToSlot — 0; AIPerception/BehaviorTree/PCG — 0 |

**Физика: есть/нет в C++.** Есть: Chaos sim-callbacks (Presimulate|PostSolve|Unregister,
ContactModification), FPhysicsSolver, PBDJointConstraints-линки, FBodyInstance,
UPhysicalMaterial-наследник, DynamicMesh/GeometryCore, D3D12RHI-учёт памяти, Niagara
(только cast-VFX). Нет: прямого чтения FPBDCollisionConstraints (только комментарий
в ThermalPropagationSubsystem.cpp:89), SetGravityDirection, async physics, GeometryCollection,
FieldSystem, MassEntity, WorldPartition-кода, LWC/FWorldLocation/RequestNewWorldOrigin.
В DefaultEngine.ini нет строк Physics/Chaos/Async/FixedFrameRate.

**Устройство MAT-C2 (для redesign).** ThermalPropagationSubsystem: тик 0.25 с;
граф `TMap<uint64 (uidA<<32|uidB), FMaterialContactEdge{Normal,Location,AreaM2,LastSeenTick}>`;
callback ContactModification (physics thread) → SPSC TQueue → game thread;
expiry `ContactExpiryTicks=8` (2 с); conductance `20000*min(kA,kB)`; обмен через
ApplyHeatEnergy (энтальпия); wake-помпа при |ΔT|>1 K. Комментарии «resting contacts
stream every step» **ложны** (эмпирика mat-gates: batches=0 на resting).
MaterialContactReactions: UpdateBurning без контакта (FI3 зелёный), окисление/поджог
только по рёбрам графа (FI2 красный).

**Заглушки и известные ограничения.** Угловой момент НЕ реализован и зафиксирован
флагами (`bAngularMomentumNotImplemented`, тесты F3/F4 ассертят флаги); ветки
контактов Pair/Impact/SustainedNotImplemented — fail-closed; ContactRest=NOT_IMPLEMENTED;
Resonance overload risk-эффекты — TODO by decision; `DaylightOnly` в дропе —
заглушка игрового времени (`FPlatformTime::Seconds() mod 120`, реальные 2 минуты).

**Расхождения док↔код (ключевые).** PLANET-PLAN ссылается на несуществующий
`ApplyGravityForce` (реально `ApplyGravityStatus`, RunePhysicsComponent.cpp:190);
CR1 — 11 существ вместо 15 из бестиария; HANDOFF §3 устарел: HeatSpreads fixture
восстановлен (FieldInteractionTests.cpp 13 КБ), но ни разу не зелёный на текущем коде;
MANIFEST.txt ссылается на отсутствующие CaptureTests.cpp и Game.Runes.PhysicsCapture.*;
корневой `Game.uproject` — leftover (Category Samples, фантомный модуль GameTests,
которого нет в Source); рабочий — `Game/Game.uproject`. В Source лежат бинарники
P3StandaloneTests*.exe (~1.85 МБ) и RunePhysicsSceneSubsystem.cpp.backup (39 КБ).
Build.cs: подключены, но не используются GameplayAbilities, GameplayTasks,
Json/JsonUtilities (RenderCore — кандидат на проверку).

---

## 2. Инструментарий (настроено в этой сессии)

### 2.1 Monolith MCP — основной инструмент работы с редактором

- Плагин **Monolith v0.24.0 UE5.8** (`Game/Plugins/Monolith-v0.24.0-UE5.8`):
  прекомпилированные DLL, `EnabledByDefault=true`, ~1600+ actions / ~30 namespaces
  (Blueprint, Material, Niagara, Mesh, Editor, Config, Source, Project, UI, GAS, AI,
  Animation, Audio, LevelSequence, Reflection Intelligence…). Использовался прежними
  сессиями (P4/P5: правка карты, PIE-захваты).
- MCP-клиент Qwen настроен: `.qwen/settings.json` → `mcpServers.monolith`
  (stdio → `Binaries/monolith_proxy.exe` → `http://localhost:9316/mcp`).
- **18 UE-скиллов** установлены в `.qwen/skills/` (unreal-cpp, unreal-build,
  unreal-debugging, unreal-materials, unreal-mesh, unreal-niagara, unreal-performance,
  unreal-project-search, unreal-blueprints, unreal-ui, unreal-gas, unreal-animation,
  unreal-audio, unreal-level-sequences, unreal-logicdriver, unreal-combograph,
  material-reference, niagara-reference).
- Проверка подключения: запустить редактор → в Output Log `LogMonolith`:
  «MCP server listening on port 9316» (первая индексация 30–60 с) → рестарт Qwen →
  `/mcp` → `monolith_status()`. Скиллы и MCP появляются после рестарта Qwen.
- Offline-режим без редактора: `Binaries/monolith_query.exe` — read-only запросы
  source/project/reflection по индексам на диске.
- Правило использования: `monolith_discover()` перед незнакомым action; схемы —
  `describe_query("action_schema", ...)`; имена не угадывать.
- **Безопасность:** HTTP-сервер плагина слушает все интерфейсы (порт 9316).
  Рекомендация: правило Windows Firewall, блокирующее inbound TCP 9316 не из loopback.

### 2.2 Что уже есть и не используется

- Штатный UE `ModelContextProtocol` + `AllToolsets` (experimental, включён в uproject) —
  запасной MCP-путь; `DccMcpUnreal` включён.
- `unreal-mcp` (runreal, Python remote execution, Node-мост) — запасной вариант,
  требует PythonScriptPlugin + Remote Execution (включены).
- `omni-unreal-mcp` — только UE 5.7, heavy WIP; **не использовать** на 5.8.
- `UnrealGenAISupport`, `Autonomix` — отключены/не подключены; не трогаем без решения.

### 2.3 Сборка и тесты (без изменений)

```
powershell -ExecutionPolicy Bypass -File tools\ue\build_ue.ps1
powershell -ExecutionPolicy Bypass -File tools\ue\build_ue.ps1 -Tests "Точное.Имя+Второе.Имя"
powershell -File tools\ue\snapshot.ps1
powershell -File tools\ue\safe_replace.ps1 -Path <файл> -Anchor "<старое>" -Replacement "<новое>"
```

Коды возврата: 0 OK, 1 BUILD_FAILED, 10 BUSY, 11 EDITOR_RUNNING, 12 TEST_FAILED,
13 NO_TESTS, 14 CRASH, 15 TEST_TIMEOUT. Собирается GameEditor. Редактор закрыт перед
сборкой (мьютекс Live Coding). Monolith `live_compile` — только для .cpp-тел;
заголовки — полный UBT + рестарт редактора.

---

## 3. Аудит технологий UE 5.8 (июнь 2026; последний мажор UE5, UE6 EA ~начало 2027)

| Технология | Статус в 5.8 | Что даёт проекту | Решение |
|---|---|---|---|
| **Chaos contact container `FPBDCollisionConstraints`** | Проверено в локальном исходнике движка: `GetConstraints()`/`GetConstraintHandles()`/`NumConstraints()`, `FPBDCollisionConstraintHandle::GetContact()`, `AccumulatedImpulse`, `GetParticle0/1`, probe/disabled-флаги (`Engine/Source/Runtime/Experimental/Chaos/Public/Chaos/PBDCollisionConstraints.h`) | Пер-тиковое чтение активных контактов, включая resting → **PH0/MAT-C2 redesign** | Использовать. Точный путь доступа (solver→evolution→container) и потоковый контекст верифицировать в PH0 через Monolith `source_query` |
| Async physics tick (`SetAsyncPhysicsTickEnabled`) | Доступен | Фиксированный timestep, стабильность SI-леджера | PH1, после PH0 |
| Chaos Visual Debugger (CVD) | Beta с 5.4 | Отладка контактов/островов сна | PH0/PH1, инструмент диагностики |
| Geometry Collections / Chaos Destruction | Доступны; nondestructive authoring улучшен в 5.8 | Объектная разрушаемость | **F1 решён: гибрид** — GC для объектов, воксели для terrain; разрезы/дыры произвольного масштаба |
| Chaos Field System | Доступен | Пространственные поля/falloff | Развилка F2: свой RuneFieldChaos SI-корректен и async-safe; Field System — визуализация/falloff |
| MassEntity / Mass framework | Доступен (MassGameplay) | Массовые сущности, significance ticking | PH6, развилка F3; не раньше CR4/AI4 |
| World Partition + HLOD | Production | Стриминг/LOD/репликация из коробки | Развилка F3: процедурная куб-сфера PLANET-PLAN плохо ложится на WP; свой пул чанков |
| **Mesh Terrain** | **Experimental**, новинка 5.8: overhangs/пещеры | Потенциальная замена самописному рельефу | Наблюдать; не брать в фазу D планеты (experimental + несовместим с воксельной моделью). Пересмотреть после стабилизации |
| LWC / floating origin | `FVector`=double, `UWorld::RequestNewWorldOrigin` | Планета R=16 690 км | PH5A: ребейзинг + аудит FVector3f/Chaos/шейдеры + `FWorldLocation` |
| `CharacterMovementComponent::SetGravityDirection` | С 5.3/5.4; сообщество подтверждает сферическую гравитацию; альтернатива — новый Mover | Радиальная g персонажа | Развилка F5: spike на сфере R=200 м; fallback — своя логика |
| Niagara Fluids (GPU) | Доступен | Вода/лава/кровь | PH7, после WD3 |
| Iris (репликация) | **Production-ready** в 5.8 | Сетевая физика | Не адресовано (single-player); PH7 при multiplayer |
| Штатный UE MCP plugin | Experimental | Альтернатива Monolith | Monolith — основной (шире покрытие, уже использовался) |
| MegaLights / Lumen Lite | Production / Beta | Рендер | Вне физики; по мере нужды визуала |

Вывод: все ключевые механизмы плана доступны в 5.8. Главная техническая гипотеза
(PH0: пер-тиковые контакты solver'а) **подтверждена локальным исходником движка**.
Ждать UE6 не нужно: 5.8 — стабильная база, миграция на UE6 — отдельное решение позже.

Источники аудита:
- https://www.unrealengine.com/news/unreal-engine-5-8-is-now-available
- https://academyclass.com/blog/unreal-engine-5-8-new-features-explained/
- https://dev.epicgames.com/documentation/unreal-engine/API/Runtime/Chaos/FPBDCollisionConstraints?lang=en-US
- https://essamamdani.com/blog/unreal-engine-5-8-experimental-features-game-development-2026
- https://dev.epicgames.com/community/learning/tutorials/3RJz/unreal-engine-dynamic-planet-gravity-system
- Локальный исходник: `C:/Program Files/Epic Games/UE_5.8/Engine/Source/Runtime/Experimental/Chaos/Public/Chaos/PBDCollisionConstraints.h`

---

## 4. Архитектурные развилки — РЕШЕНЫ (2026-11-19)

F1 решён человеком; F2–F5 делегированы исполнителю и приняты по рекомендациям.
PH3/PH5/PH6 стартуют по зависимостям тиров (§5). Первый гейт — PH0.

| # | Развилка | Решение | Обоснование | Что блокирует |
|---|---|---|---|---|
| F1 | Воксели vs Geometry Collections | **ГИБРИД (решение человека)**: GC для объектов + кастомные воксели для terrain. Разрезы и дыры произвольного масштаба (вплоть до планеты) | Воксели по отдельности дороги; гибрид снимает масштабное ограничение и сохраняет канон §11 (воксельный terrain, Red Faction-like). GC — объектовая разрушаемость, не замена вокселей | PH3 (гибрид), PH5E (дыры — вычитание + GC по масштабу) |
| F2 | Свой RuneFieldChaos vs Chaos Field System | **Оставить свой** (SI-леджер в джоулях, generation-revocation, async-safe); Field System только для визуализации/falloff | Свой фреймворк мощный и корректный; миграция costly и теряет SI-гарантии | PH2 |
| F3 | Свой стриминг vs World Partition + Mass | **Свой пул чанков** для планеты (квадродерево граней, отменяемая генерация, бюджет 800 узлов); **Mass — для сущностей** в PH6 | WP не покрывает процедурную куб-сферу с ребейзингом; PLANET-PLAN отвергает RMC; Mass даёт LOD/репликацию существам | PH5C, PH6 |
| F4 | MagicalConductivity (скаляр) vs Affinity (per-school) | **Affinity — авторитет** (канон §5), скаляр — производный кэш для солвера; балансировка отдельно | Канон определяет per-school карту; скаляр не потребляется солвером | Потребление проводимости в полях |
| F5 | SetGravityDirection vs своя логика | **Spike SetGravityDirection** на сфере R=200 м с Chaos-персонажем; при проблемах — своя логика поверх IGravitySource | Штатный путь дешевле; сообщество подтверждает сферическую гравитацию на CMC; Mover — альтернатива | PH5B |

Открытые вопросы канона (не развилки, но нужны решения): терминальная скорость в
тоннеле (физика/магия); наклон оси/вращение (гравитация или день/ночь); граница
«мир/космос»; потеря рун при Забвении; пробуждение Крови Дракона (этапы 3–4).

Дополнительное решение по аудиту: **остров Casting/** (DispatchCast,
ReplayProtection, TargetResolution, CastSnapshot — гейт p5 pass, но production не
вызывает; отсутствующий include под P5_STANDALONE). **Решено (делегировано):**
подключить к production-касту как единый dispatcher при рефакторинге каста в CS3,
не раньше — иначе двойная ответственность за каст. До CS3 не трогать.

---

## 5. Единый граф фаз и гейтов

Принципы: порядок по зависимостям; каждый пункт заканчивается тестом; сначала
данные/логика, потом визуал; 3 неудачи → документация движка (Monolith `source_query`).

### Тир 0 — разблокировка (не зависит от развилок; можно параллелить по зонам)

| Фаза | Гейт/тесты | Зона (писатель) | Зависит от |
|---|---|---|---|
| **PH0 = MAT-C2 redesign** | ContactGraph.HeatFlowsThroughActualContact, ContactGraph.NoTransferWithoutContact, ContactGraph.ContactEndsOnSeparation, ContactGraph.NoDuplicatePairsAndCleanTeardown, HeatSpreads, ContactOxidation, Enthalpy.ExchangeConservesEnergy | Materials/Thermal*, Materials/Reaction* | — |
| **MAT-R3 остаток** | 208 имён CSV↔ассет сверены, переимпорт 4400/4400, MaterialImport + MaterialCapabilities зелёные | docs/data генераторы + Content (Monolith project_query/rename) | — |
| **CS2 camera fixture** | CasterRitualZeroes, CasterVoidScales, CasterRejectsLong | Magic/CastSpeedTests.cpp (fixture), при доказанной неправоте — RuneCasterComponent | — |
| **L3 внешний блокер** | DT_RunePresentation row-type исправлен → CombatIntegration зелёный | Content/Presentation + Runes/RuneCasterComponent.cpp:438-439 (чтение) | — |
| **CR3 Soil** | EcologicalSalt: Soil вне 20 м остаётся Soil | Creature/* | — |
| **fix-crash G2/G3 перепроверка** | точные тесты LinkOwner на зелёной сборке | Runes (read-only проверка) | — |

PH0 — главный приз: закрывает MAT-C2 и переоткрытые FI1/FI2, оживляет тепло/химию.
Дизайн: пер-тиковое чтение `FPBDCollisionConstraints` (см. §3) в physics-thread
контексте вместо событийного ContactModification; граф контактов питается каждый
тик; expiry — только для реально исчезнувших пар. Assert'ы не ослаблять.
После: обновить mat-gates.json + field-gates.json, re-verify FI1/FI2.

### Тир 1 — стабилизация и вертикальный срез

| Фаза | Гейт/тесты | Зона | Зависит от |
|---|---|---|---|
| **PH1** физматериал/async/CVD | PhysicalMaterialDensity (плотность тела = CSV), AsyncTickStable (1000 шагов, нет дрейфа) | Materials/*, Runes/RunePhysicsComponent.*, конфиг | PH0 |
| **CS3** презентация | Presentation.ImpulseInstant, CastWindow, RitualInterrupt | Magic/CastPresentation* (новый), RuneCasterComponent | CS2 |
| **CS4** меню 5×3 | ChainBuilder.LockedBelow200, FifteenSlots, TruncatesEmpty, PreviewMatchesApply, BlocksAim (fixture с настоящим ULocalPlayer) | UI/ChainBuilder* | CS2 (GetLastCastSpeed) |
| **CR4** три монстра | DevourerFight, ScorpionPatrol, YearnerAnchor | Creature/* | CR3 |
| **DATA-1** данные в production | эффекты рун из URuneData (замена switch RuneEffects.cpp:331), среда из UMaterialData (замена inline-switch FieldState.h); parity-тесты против hardcoded таблиц | Runes/RuneEffects.*, Runes/FieldState.h, Data/* | MAT-R3 (полный переимпорт) |
| **CR1 полнота** | определения всех 15 существ бестиария (сейчас 11), DefinitionValid расширен | Creature/CreatureData.* | — |
| **PA1/PA2** паркур | GrappleAttaches, TeleportThroughWall (телепорт Эфира отсутствует — создать), ReachesThirdTier | Runes/RuneParkour, Levels/* | — |
| FI1/FI2 re-verify | HeatSpreads, ContactOxidation | Materials | PH0 |

### Тир 2 — мир и экосистема

| Фаза | Гейт/тесты | Зона | Зависит от |
|---|---|---|---|
| ~~**WD0** игровое время~~ | **ЗАКРЫТ 2026-11-19**: UGameTimeSubsystem (таймер 1с, сутки 1200с default — канон молчит, CANON_AMBIGUITY), DaylightOnly из подсистемы; GameTimeAdvances/DayNightCycle/DropDaylightGameTime green | World/* | — |
| **WD1/WD2** биомы/ресурсы как данные | смена ассета меняет генерацию без перекомпиляции | Data/Biome*, World/* | DATA-1 |
| **WD3 = PH4** персистентность | World.ZoneRemembers (разрушил→перезагрузил→осталось); **Забвение ТОЛЬКО от действий игрока** (канонная правка пользователя 2026-11-19; CANON.md:339 «через N дней» устарел — правка канона за человеком); время НЕ запускает забвение | World/ZoneState* | WD0 |
| **AI1–AI4** экосистема | PerceptionNoOmniscience, ScheduleSleeps, RetreatAt30Percent, FactionWar | Creature/Schedule*, AI/* | CR4 (определения), WD0 (расписания) |

WD3 блокирует планету: без персистентности планета бессмысленна (канон §11, PLANET-PLAN §8).

### Тир 3 — планета и пространственные поля (по развилкам)

| Фаза | Гейт/тесты | Зависит от |
|---|---|---|
| **PH5A** floating origin spike | A1–A5: сфера R=200 м, 50 ребейзингов без дрейфа, тела не дрожат на 16.7 млн м, IGravitySource, FWorldLocation в 3+ системах | WD3 |
| **PH5B** куб-сфера + g | B1–B4: обход шара R=3000 м, низ=нормаль, предмет падает к центру, g линейно внутри | A, F5 |
| **PH5C** стриминг | C1–C4: 800 чанков в бюджете, отмена генерации на 1 км/с, швы/LOD без щелчков | B, F3 |
| **PH5D** рельеф | D1–D3: два биома, граница без обрыва, коллизия только в радиусе 300 м | C |
| **PH5E** дыры вычитанием | E1–E4: капсула вырезает, сквозной тоннель — одна запись, сохраняется, падение через центр | D, WD3 |
| **PH5F** биомы PCG | F1–F3: ассет меняет рельеф, PCG растительность, бюджет кэша 200 МБ | D, WD1 |
| **PH2** пространственные поля | Field.SpatialPropagation, Field.GpuCpuParity | WD3, F2; compute shaders — только после WD3 |
| **PH3** разрушаемость (гибрид F1) | Destruction.FractureByThreshold, MaterialDriven (granite 1400 vs wood 30), Persistence; GC-spike для объектов + воксельные разрезы terrain произвольного масштаба | F1 (решён: гибрид), WD3 |

Первое в планете — spike A на R=200 м: если физика дрожит, меняется вся архитектура.

### Тир 4 — масштаб и polish

| Фаза | Гейт/тесты | Зависит от |
|---|---|---|
| **PH6** Mass LOD | Sim.LodFarStatistical, Sim.BudgetHolds (1000 сущностей) | F3, CR4, AI4 |
| **PH7** жидкости/сеть | Fluid.VolumeConserved; Net.PhysicsReplicated (если multiplayer) | WD3; Iris production-ready |

### Граф зависимостей (сводно)

```
T0: PH0(MAT-C2) ─► PH1 ─► (CVD/async стабильны)
    CS2 ─► CS3 ─► CS4(ULocalPlayer fixture)
    CR3 ─► CR4 ─► AI1–AI4
    L3(DT_RunePresentation) ─► CombatIntegration green
    MAT-R3(208 имён) ─► полный переимпорт
T2: WD1/WD2 ─► WD3(персистентность)
T3: WD3 ─► PH5A ─► B ─► C ─► D ─► E/F
    WD3+F2 ─► PH2(поля)      F1+WD3 ─► PH3(разрушение)
T4: F3+CR4+AI4 ─► PH6(Mass)      WD3 ─► PH7(fluids/net)
```

---

## 6. Очередь сессий (одна сессия — один гейт)

1. ~~**PH0 / MAT-C2 redesign**~~ — **ЗАКРЫТ 2026-11-19**: PreSolve per-tick feed +
   fixture scene-frame idiom + AABB-площадь патча; 8/8 green run-20261119-142637;
   FI1/FI2/FI3 pass. Три корня и evidence — в mat-gates.json MAT-C2.
2. **MAT-R3 208 имён** — карта готова (docs/data/asset_name_reconciliation.csv:
   36 create_new, 172 ambiguous, 0 чистых rename). Нужно решение по ambiguous +
   editor-side rename/create через Monolith (редактор офлайн), затем переимпорт 4400/4400.
3. ~~**CS2 camera fixture**~~ — **ЗАКРЫТ 2026-11-19**: настоящий ULocalPlayer +
   SpawnPlayerCameraManager + UpdateCamera в fixture; 3/3 green run-20261119-142952.
   Паттерн переиспользовать для CS4 BlocksAim (UI/ChainBuilderTests.cpp).
4. ~~**L3 DT_RunePresentation**~~ — **ЗАКРЫТ 2026-11-19**: нативный FRunePresentationRow,
   44 строки; UDataTableTools::SetTableRowStruct (RowStruct read-only в Python) + commandlet;
   CombatIntegration green run-20261119-145015. PRESENTATION_ART_PENDING (иконки/жесты null).
5. ~~**CR3 Soil**~~ — **ЗАКРЫТ 2026-11-19**: EcologicalSalt green run-20261119-145214
   (фикс кодера в Creature/*). CR4 разблокирован.
6. **fix-crash G2/G3** — перепроверить на зелёной сборке (блокировка вероятно устарела).
7. **DATA-1** — данные в production: эффекты рун из URuneData, среда из UMaterialData,
   parity-тесты против hardcoded таблиц. После полного переимпорта MAT-R3.
8. **CR1 полнота** — определения всех 15 существ бестиария (сейчас 11).
9. **PH1** — физматериал из CSV (PM_* ассеты уже есть в Content) + async tick + CVD.
10. ~~**WD0**~~ — **ЗАКРЫТ 2026-11-19** (игровое время; канон: закрепить длину суток, default 1200с).
11. Далее по тирам §5, по одному гейту.
12. **Гигиена** (§10) — отдельная сессия, не смешивать с гейтами.

Параллельность: зоны файлов не пересекаются (§5), один сборщик в один момент
(мьютекс), cron разведён по минутам. Чужая compile-ошибка — `foreign_compile_error`
в evidence, не править чужое.

---

## 7. Риски и дыры (реестр)

| Риск | Митигация |
|---|---|
| PH0: доступ к контейнеру контактов из gameplay-потока небезопасен | Читать в physics-thread callback (PostSolve) или через solver query; публикация GT→physics как в RuneFieldChaos (FAdmission atomic); CVD + счётчики ThermalDiag |
| PH0: SI-леджер может разойтись с новым источником контактов | Enthalpy.ExchangeConservesEnergy — обязательный гейт; энергия в джоулях, не ослаблять |
| CS2/CS4: automation-мир без настоящего ULocalPlayer/camera manager | Fixture создаёт ULocalPlayer + SpawnPlayerCameraManager; доказательство — точные тесты, не PIE |
| Планета A: дрожание тел на 16.7 млн м | Spike R=200 м до всего; аудит FVector3f/Chaos/шейдеры; FWorldLocation вместо голых FVector |
| Unity-сборка: C2872/C2084 в чужих файлах | AGENTS §3: префиксы помощников, квалификация namespace, не открывать using на уровне файла; чужая ошибка — записать и остановиться |
| Потеря файлов (история: кастер 25 КБ→1 байт) | safe_replace.ps1, snapshot до/после, никогда не писать >10 КБ целиком |
| 208 ассетов: переимпорт может создать дубликаты | Индексация существующих по id через AssetRegistry (уже в генераторе); сверка имён до записи |
| DT_RunePresentation: несовместимый row-type | Данные/структура строки, не кастер; точный тест после фикса |
| Устаревшие gate-JSON (fix-crash G2/G3) | Не верить JSON без свежего прогона точных имён |
| Monolith: beta-плагин, редактор должен быть запущен; порт 9316 наружу | Offline monolith_query для read-only; firewall-правило; не полагаться на PIE для гейтов (automation-тест авторитетнее) |
| Mesh Terrain experimental | Не брать в фазу D; пересмотреть после стабилизации |
| UE6 EA ~2027 | Не ждать; 5.8 стабильна; миграция — отдельное решение |
| Угловой момент не реализован (флаги bAngularMomentumNotImplemented, fail-closed ветки контактов) | PH0 сохраняет fail-closed семантику; для планеты B и бросков оценить потребность отдельно, не реализовывать молча; тесты F3/F4 ассертят флаги — не ослаблять |
| Данные есть, но production их не читает (switch RuneEffects.cpp:331, inline-switch FieldState.h) | DATA-1 с parity-тестами; не ломать 227 Runes-тестов; тюнинг без перекомпиляции — требование планеты/PCG |
| Остров Casting: production не вызывает, отсутствующий include под P5_STANDALONE | Решение §4; не трогать до CS3, иначе двойная ответственность за каст |
| Игровое время — заглушка (реальные 2 минуты в DaylightOnly) | WD0 до AI2/WD3; не строить расписания/Forgetfulness на заглушке |
| RuneRoomVoxelSource.cpp 543 КБ, тесты до 308 КБ | Unity-блоб риск; только safe_replace; не дробить без необходимости |

---

## 8. Что НЕ делать сейчас (канон-согласовано)

- Compute shaders для полей — только после WD3 (план §11).
- Реальный рельеф на 33 380 км — только после A/B докажут стабильность.
- Wholesale-миграция RuneFieldChaos на Field System — сначала F2.
- Замена воксельного terrain на GC — запрещена (F1: гибрид, воксели для terrain, канон §11).
- Полный бестиарий (12 оставшихся) — после CR4; LLM для NPC — после AI4.
- 15 скоростей каста вместо трёх — нет.
- RealtimeMeshComponent — несовместим с воксельной системой (PLANET-PLAN §9).
- omni-unreal-mcp (5.7) — не использовать на 5.8.
- Ослаблять assert'ы / массовые regex-замены / править чужие зоны — запрещено.

---

## 9. Evidence-бухгалтерия

- Состояние гейтов — в JSON рядом с кодом (mat-gates, field-gates, creature-gates,
  cast-speed-gates, level-gates, fix-crash-gates и др.).
- Evidence — факт: точное имя теста, путь к логу/отчёту, строка-доказательство.
  Пути через прямые слэши. Несуществующий путь хуже пустого поля.
- После каждого гейта: обновить JSON, коммит, стоп (одна сессия — один гейт).
- Канон обновляется только человеком с записью в §14.
- Этот план — рабочий документ; изменения фаз/гейтов фиксировать здесь, канон не трогать.

---

## 10. Гигиена (отдельная сессия, не смешивать с гейтами)

По аудиту 2026-11-19, низкий приоритет, всё обратимо:

1. Корневой `Game.uproject` — leftover (Category Samples, фантомный модуль GameTests,
   которого нет в Source). Рабочий — `Game/Game.uproject`. Решение человека: удалить
   или оставить; инструменты могут путаться. Не удалять молча.
2. Бинарники в дереве исходников: `Runes/P3StandaloneTests*.exe` (~1.85 МБ),
   `Casting/P5StandaloneTests.exe` (279 КБ) — вынести в tools/ или удалить (решение человека).
3. `Runes/RunePhysicsSceneSubsystem.cpp.backup` (39 КБ мёртвой копии) — удалить после
   подтверждения, что актуальный cpp полон (git-история хранит всё).
4. `Runes/MANIFEST.txt` ссылается на отсутствующие CaptureTests.cpp и
   Game.Runes.PhysicsCapture.* — обновить или удалить.
5. Build.cs: GameplayAbilities, GameplayTasks, Json/JsonUtilities подключены, но не
   используются (0 совпадений). RenderCore — проверить транзитивность. Убирать только
   после зелёной сборки без них; GameplayAbilities может понадобиться под GAS/Monolith-gas
   в будущем — оставить, если планируется GAS.
6. Опечатка имени теста `Game.Rune.Room.RenderAdapter.BoundedLifecycle` → `Game.Runes.*`
   (единственное несогласованное имя; переименование требует обновления evidence-ссылок).
7. Комментарии ThermalPropagationSubsystem.cpp о «resting contacts stream every step»
   ложны — исправить при PH0 redesign (часть гейта, не отдельная гигиена).
8. HANDOFF-KIMI.md §3 устарел (HeatSpreads восстановлен) — обновить при следующей
   записи handoff; канон §13 счётчики файлов/строк устарели — обновить после аудита.

---

## 11. Отложено (реестр идей)

Зафиксировано: сессия продолжения 2026-11-23b, чтобы идеи не терялись между сессиями.
Реестр — не обязательства; каждая идея стартует только по решению владельца.

1. SchemaVersion во всё персистящееся — одно поле сейчас, недели ретрофита потом.
2. per-body extras ОДНИМ контейнером до WD3 (влага/история/заряд).
3. IGravitySource вместо чтения Gravity.Z (фаза B планеты).
4. Общий Flux не выносить до третьего потока (влага) — правило трёх; тепло и заряд
   разной формы (заряд требует итераций).
5. EMERG1 — гейт эмерджентности: 3 незапланированные цепочки через >=3 подсистемы
   (молния→окисление→меч ломается; Isa→морозный клин→GC; Fehu→пиролиз→пар→Humidity→
   мокрое дерево проводит).
6. Замер цены одного контакта за шаг (stat unit/Insights) до планеты.
7. Валидатор мёртвого MagicalConductivity.
8. RESEARCH дубля FCastResult/FRuneEffectPackage.
9. Замер строк Runes (62953 — сколько занимают таблицы констант/пар/троек).
10. Канон §10 планета — входы+формулы вместо таблицы результатов.
11. Fab Advanced C++ Stamina/Health (Mohamed Dev, бесплатные, UE 5.6–5.8): брать
    Dynamic Resistance Modifiers как потребителя Affinity; анти-чит velocity глушит
    реген после Dash — отключить; Shield/DBNO выключить; заголовки читать до
    интеграции. Только после черты «комната работает».
12. Проба NPC без LLM, читающего летопись.
13. Трейлер: перемонтаж 96 с в 36 с тизер + 6 с кадр геймплея из UE
    (цепочка→камень трескается/вода замерзает/металл течёт).
14. Этап 2: parts.csv + material_visuals.csv тем же генератором (масса и этажность
    ВЫЧИСЛЯЮТСЯ из materials.csv, не хранятся).
15. Грунт ограничивает высоту постройки (лёсс 100 кПа → гранит max 3.8 м, нужен
    фундамент/сваи) — идея из чата, решение владельца.
16. Разбор цепочек — композиция операторов поверх RuneMatrix (канон §6); перечисление
    взаимодействий (1936 пар, 85184 троек) — антипаттерн.
17. Колесо направлений Alt+wheel (ETargetMode есть, ACTOR vs область развести).
18. Прогрессия-свидетельства на хук FOnRuneCastObserved (существующий MagicProgression —
    старая уровневая модель, остров, противоречит LOG-32 — переделать, не подключать).

Аудит владельца 2026-11-23 (severity: HIGH/MED; реестр — не обязательства):

19. [HIGH] origin-покрытие: 2262/4402 (51.4%) строк materials.csv с пустым origin
    (сверено подсчётом 2026-11-23; Ore/MagicOre/Wood заполнены полностью, пустые —
    Metal/Alloy/продукты переработки). Континентальная редкость (канон §22) и PCG
    по origin не сработают на половине датасета. Дубли RU/Latin имён континентов
    (Аэрида/Aerida и др., 16 distinct). Решение владельца НЕ принято (HUMAN-QUEUE).
    §15.7 ПРОВЕРКА 2026-11-23 (3 метода): цифра 307/7% — АРТЕФАКТ naive split
    (awk -F',' / split по запятой): имена с запятыми в кавычках («Абрикос (молодое,
    свежесрубленное, столярный)») смещают колонки. 307 + 1955 (строки с comma-name
    И пустым origin, которые naive split пропускает) = 2262. Robust csv.DictReader
    = 2262 пустых (51.4%); Metal origin пуст у ВСЕХ 200 (Алюминий/Ванадий/Висмут='').
    Владелец подтвердил 2262 независимой csv.DictReader проверкой 2026-11-23 (3740 строк с запятыми), поправка 307 отозвана. Финально 2262/51.4%, флаг ревью снят.
20. Удаление временной GCFRAG-диагностики из FractureGCTests.cpp при закрытии D
    (делает D6).
21. Обновление счётчиков §13 канона (файлы/строки/тесты по модулям) — требует
    аудита: точных чисел нет, старые (Runes 195/62953/168 и др.) не сверены.
22. [HIGH] Бюджет 200 только PlayRoomGameMode.cpp:111; production ScatterVoxels
    (RuneVoxelBlock.cpp:178,274) — физика БЕЗ бюджета → неограниченный debris.
    Гейт до первого разрушаемого здания.
23. [HIGH] Энергоучёт: кастовое тепло мутирует Temperature мимо AddHeatEnergy+
    MagicInjectionJBySource (RunePhysicsComponent.cpp:112); два хранилища
    температуры (gameplay K и SI Temperature_K) разъедутся; SI-леджер без тепла
    (LOG-21). Гейт «кастовое тепло через AddHeatEnergy+счётчик источника».
24. [HIGH] SchemaVersion=0; ZoneStateSubsystem RecordZoneChange/ForgetZone —
    0 production-вызовов; per-body разрознен (StoredCharge/Humidity/temps/EM
    maps/injection). Вводить ДО первого сейва (WD3). Уточняет п.1–2 фактами аудита.
25. [HIGH] GC-конвейер: production-разрушение — ВОКСЕЛИ; FractureGCSpawnFragments
    0 production-вызовов, GC-ассетов Content=0; FractureGCEnsureBreakableCollection
    патчит ОБЩИЙ ассет в рантайме (ненадёжно для cooked). Baked clustering →
    authoring каждого объекта; решать до первого разрушаемого здания.
26. [HIGH] Острова честно: em-gates.json «pass» без run-id (4 EM теста Fail
    baseline) → unverified (§15.7); MagneticField пишут только тесты (Лоренц=0),
    ElectricPotential мёртв; Casting/DispatchCast/ReplayProtection/CastSnapshot/
    NPCCastRequest — 0 внешних ссылок (остров снят только для cursor), NPC не
    кастует; MagicProgression мёртв (OnRuneCastObserved.Broadcast 0 подписчиков) —
    старую уровневую модель НЕ подключать (LOG-32), хук для будущей
    прогрессии-свидетельств (п.18).
27. [MED] Input-гибрид, 4 пути: IMC дважды (PlayerCharacter:99 +
    PhysicsRoomGameMode:45), EI+BindKey, runtime-сабсистемы, dev-IMC. Миграция
    отдельным гейтом.
28. [MED] Персонажи: ATestRoomPlayerCharacter — пустой наследник, спавнится всеми
    режимами; BP_PlayerCharacter не используется native; игрок без
    MaterialState/RunePhysics; враг вне магии. Два источника правды.
29. [MED] FCastResult/FRuneEffectPackage/FRuneCastOutcome — три представления
    каста, дрейф (расширяет п.8).
30. [MED] ETargetMode ACTOR без AREA, Alt+колесо не забиндено — разрыв канон
    §8/LOG-31 (уточняет п.17).
31. [MED] Broadphase: CellSize=2*MaxReach → O(n²); MaxCachedPairs=1000, ротация →
    потеря теплообмена при 1000 тел; грид пересоздаётся каждый тик; 4 контактных
    конвейера 10/4/4/10 Гц.
32. [MED] Cook: Content 6.4 ГБ / 7804 uasset (Singapore_Canal 2.1 ГБ);
    GameDefaultMap=DemoTemplate, не L_TestRoom; editor-плагины
    (ModelContextProtocol/DccMcpUnreal/AllToolsets) не в shipping. Решение владельца.
33. Fixture vs production (системный класс): transient GC без ConvexHull,
    CreatureFightFixture physics off, FractureIntegrationTest через test-only
    CastPipeline. Правило: фикстура использует production-authoring +
    integration-тест вызова из production на модуль (§15.8).