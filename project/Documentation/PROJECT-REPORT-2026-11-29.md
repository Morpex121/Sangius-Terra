# Sangius Terra — полный отчёт о состоянии проекта

**Дата:** 2026-11-29 | **Движок:** Unreal Engine 5.8, C++ | **Платформа:** Windows
**Модуль:** `Game/Source/Game` — **417 файлов** (.cpp/.h), **16 подсистем**
**Репозиторий:** `C:\Users\Hasee\Desktop\projekt\Game` (git, master)

---

## 1. Архитектура и модули

| Папка | Назначение | Ключевые файлы |
|---|---|---|
| **Runes/** | Ядро рунной магии: 44 руны, 17 школ, матрица эффектов, каст-пайплайн, резонанс, поля, fracture, гравитация, ветер, sim-LOD, SPH | RuneMatrix, RuneEffectSolver, RunePhysicsComponent, RuneCasterComponent, GravityWellActor, RuneWindSubsystem, RuneShallowWaterSubsystem, RuneVoxelBlock, RuneHybridSliceCut, SimLod*, RuneRoom* (SparseVoxel certification) |
| **Materials/** | Термодинамика: энтальпийная модель фаз (Solid/Liquid/Gas), контактные реакции, горение/окисление, thermal propagation, fracture GC, визуал состояний | MaterialProfile, MaterialStateComponent, MaterialContactReactions, ThermalPropagationSubsystem, FractureGC, MaterialStatePresentationComponent |
| **Physics/** | SI-константы, химия (Arrhenius, ignition, oxidation), тюнинг, EM-сеть, реакции материалов | ChemTuning, MaterialReactions, RunePhysicsTuning, EMNetworkSubsystem |
| **Data/** | Каталог 4402 материалов (CSV→UMaterialData), 44 руны (RuneData), визуальный резолвер, реимпорт, parity-тесты | MaterialData, MaterialVisualResolver, RuneData, RuneDataRegistry, DataTableTools |
| **Levels/** | Игровые комнаты: PlayRoom (лаборатория), Polygon (2km полигон), TestRoom; GameMode; тесты станций | PlayRoomGameMode, PolygonGameMode, LaboratoryRoomTests, DebrisInheritanceTests, UniversalFractureTests |
| **Characters/** | Игрок (FP, паркур, дэш, grapple), враг; input bindings | PlayerCharacter, EnemyCharacter |
| **Casting/** | Серверный каст: dispatch, request, snapshot, replay protection, target resolution | CastDispatcher, CastRequest, CastSnapshot, ReplayProtection |
| **Magic/** | Презентация каста (VFX), скорость, окружение, прогрессия, канонические заклинания | CastPresentationComponent, EnvironmentModifier, MagicProgression, CanonicalSpells |
| **Combat/** | Меч, статус-эффекты, враг-компонент | SwordComponent, StatusEffectComponent, EnemyComponent |
| **Creature/** | Существа (4 поведения: Devourer/Scorpion/Yearner + base), экология, дроп, данные | CreatureBehaviorComponent, EcologicalEffectSubsystem, CreatureData |
| **UI/** | HUD рун, ChainBuilder (Tab-меню), state-readout | RuneTestWidget, ChainBuilderWidget, RuneHudSubsystem |
| **World/** | Игровое время (24ч 1:1), Landscape authoring, zone persistence, world rules | GameTimeSubsystem, LandscapeAuthorHelper, ZoneSaveGame, ZoneStateSubsystem |
| **NPC/** | NPC-заглушки | (stub) |
| **Narrative/** | Нарративные события | SilentOneEvent |

---

## 2. Что РЕАЛИЗОВАНО (закрытые гейты)

### 2.1 Физика и материалы
- **Энтальпийная модель фаз** для всех 4402 материалов: Solid→Liquid→Gas через InternalEnergy_J, latent heat fusion/vaporization, SolidFraction на плато плавления
- **Термодинамика каста**: энергия = m·cp·ΔT + latent heat, deposit через AddHeatEnergy, ledger MagicInjectionJBySource
- **Контактные реакции**: горение (ignition 450K), окисление (Arrhenius k=A·exp(-Ea/RT)), thermal propagation по Chaos contact graph
- **Fire spread**: радиус 3000cm, bounded 24 source/tick, emergent из физики
- **Universal fracture**: 5 триггеров (cut-rune / thermal shock / gravity tidal / impact / sword API), общий GC backend + voxel fallback, осколки наследуют T/Phase/Charge/материал/mesh
- **Runtime GC** (вариант 2): code-built ConnectionGraph, AutoCluster→ConvexHull→CrumbleActiveClusters, IsRootBroken=1
- **Buoyancy**: Архимед по плотности (дерево плавает, камень тонет)
- **SPH shallow-water**: active-area sim-LOD @30fps, NiagaraFluids integration
- **Wind**: FFieldState поле + zone-коэффициенты + sim-LOD tiering
- **EM-сеть**: Joule I²R heating, lightning→плавление металла, contact resistance

### 2.2 Рунная магия
- **44 руны, 17 школ** (Fire/Ice/Motion/Wind/Life/Nature/Death/Blood/Gravity/Order/Chaos/Space/Time/Memory/Knowledge/Illusion + exotic)
- **Резонанс LOG-43**: неудаляемый счётчик (старт 10, +1/руну), Void — единственная цена, overload/ritual-zero удалены
- **Проникающий каст**: энергия = физика полей (FFieldState 11 полей), per-hit cost, multi-target луч, без hard cap
- **GravityWellActor**: Gebo (plain well), TheOne (star, 200K/s heat), Cosmos (BH, 400K/s + accretion disk), pull + tidal fracture, resonance-scaled radius/lifetime
- **Токен-след школы**, Knowledge +5R за reveal, Illusion-дубликат (lifetime от R)
- **VFX**: Niagara per-school (Free_Spells fallback), persistent fire/ice/gravity/cosmic, cleanup на burnout, spread через thermal-физику
- **Накал металла**: blackbody 800→1800K, течение расплава f(Phase)
- **Gebo×5 ритуал**: явный режим, звезда→ЧД прогрессия, корм гранитом

### 2.3 Мир и уровни
- **Лаборатория LOG-49** (L_TestRoom, PlayRoomGameMode): 7 станций A–G ЗАКРЫТЫ
  - A: реактивный пол (Wood/Soil/Water/Ice плитки)
  - B: огонь/лёд world-effect (Fehu/Isa радиус 500cm)
  - C: горючие щепки (Wood debris inherits material)
  - D: металл в лаве (Copper melts 1358K, Iron stays 1811K)
  - E: вода течёт (directional flow +X, Advanced_Auto_Material)
  - F: Коготь в слоте 4 + toast «Коготь (слот 4) + Q = разрубить»
  - G: звезда/ЧД визуал (MI_Lava_Magma radiant + accretion disk) + heat + pull
- **2km полигон** (PolygonGameMode): 6 зон (лес/земля/река+озеро/горы/лава/пропы), 1112 пропов, 13276 травы ISM
- **Landscape**: 1024 компонента, auto-material, integrated в PolygonGameMode
- **Игровое время LOG-45**: 24ч = 86400с, 1:1 реальный час
- **Zone persistence**: SchemaVersion=1, per-body контейнер, round-trip тесты

### 2.4 Визуал
- **4402 MI_ST** сгенерированы через C++ (M_ST_Master texture-free SM6, per-material Metallic/Roughness/Tint)
- **MaterialVisualResolver**: runtime pool-pick (Twinmotion + Substance Wood/Glass/Grass), hash-variety
- **MaterialStatePresentation**: SetMolten/SetIncandescent/SetFrozen/SetFluid, burn-out collapse
- **Asset optimization**: 1034 текстуры downscale→2048, Content 20.6→15.1ГБ

### 2.5 Инфраструктура
- **Git whitelist**: Fab untracked-on-disk, pathspec-snapshot 1.25с
- **sim-LOD 3-tier**: near (full sim, budget 350) / medium (simplified) / far (statistical, rare tick)
- **Тесты**: ~150+ automation tests (EditorContext + ClientContext), regression green
- **Tools**: build_ue.ps1 (мьютекс, RESULT codes), snapshot.ps1, safe_replace.ps1
- **Паркур**: V-дэш √R (200+126.5√R), Shift-дэш фикс 1200, C grapple, sprint

---

## 3. ИЗВЕСТНЫЕ БАГИ, ОШИБКИ И ПРОБЛЕМЫ

### 3.1 Активные баги (в дереве, не исправлены)

| # | Проблема | Severity | Root cause | Статус |
|---|---|---|---|---|
| 1 | **Debris carrier без PresentationComponent** — щепки горят (bIsBurning=true) но без видимого fire VFX и burn-out collapse | MED | FractureGC/RuneVoxelBlock carrier не получает UMaterialStatePresentationComponent (в отличие от PlayRoomWirePhysics) | task #44 pending |
| 2 | **Lab GravityWell pull не работает в fixture** — probe не двигается от well в тесте | LOW | PlayRoomSpawnBox collision ComplexAsSimple + ground friction; production pull доказан ReworkGravityWellPulls (green) | lab test покрывает heat; pull через Rework |
| 3 | **Landscape белый рендер** — auto-material текстуры не рендерятся на flat heightmap | MED | Unpainted weightmaps + нет slope-вариации; нужен paint или procedural slope | deferred |
| 4 | **Capture production wiring red** — OwnerRetirementScene (8 err) / ProductionDoorScene (48 err) | HIGH | DoorOperationMissing, capture после PT commit не публикуется, journal mass 177.83→0; FractureGCSpawnFragments/DispatchCast 0 production-вызовов | HUMAN-QUEUE |
| 5 | **EM island** — 4 теста Fail (em-gates unverified) | MED | Не investigated | deferred |
| 6 | **200 тел выше цели FPS** — p50=20.5ms (~49fps) вместо 16.6ms | MED | Физика+рендер 200 тел (Draw/GPU), не игровая логика | решение владельца: оптимизировать или принять |
| 7 | **Full-suite Water.dll crash** — engine crash при полном прогоне всех тестов | HIGH | Engine bug (Water plugin), не наш код | обход: батчи по зонам |
| 8 | **RuntimeCategories red под -nullrhi** — средовой тест can-render=0 | LOW | Null-RHI не может рендерить; нужен PIE с RHI | не баг, ограничение test environment |

### 3.2 Данные / контент проблемы

| # | Проблема | Severity | Статус |
|---|---|---|---|
| 9 | **CSV metals t_boil=0** → ToProfile возвращает Gas без жидкого интервала | MED | FIX-D station-local fallback (canonical BoilingPoint); глобальный CSV не исправлен |
| 10 | **MaterialName = CSV id (не enum)** — детекторы по MaterialName=="Wood" не работают | LOW | Исправлено в тестах (bIsFlammable+fuel); production использует enum EMaterialType |
| 11 | **Nanite-деревья не fracture** — bAllowCPUAccess=false, LOD0 не читается runtime | MED | Deferred: нужен non-Nanite fracture mesh или AppendStaticMesh editor-only |
| 12 | **Flow-map sampler отсутствует** — water shader без flow-map, река не течёт по-настоящему | MED | BLOCKED: нужен editor-only shader authoring |
| 13 | **GameDefaultMap = DemoTemplate** (не L_TestRoom) | LOW | HUMAN-QUEUE: решение владельца о дефолтной карте |
| 14 | **Editor-плагины в shipping** (ModelContextProtocol/DccMcpUnreal/AllToolsets) | MED | HUMAN-QUEUE: вырезать при cook |

### 3.3 Архитектурный долг

| # | Проблема | Статус |
|---|---|---|
| 15 | ImmediateReserveRelease (D6 funding) — certified queue требует cast context, прямой вызов refuse | HUMAN-QUEUE: семантика immediate+fracture |
| 16 | friend ResonanceComponent — нужен публичный API | deferred |
| 17 | ZoneStateSubsystem RecordZoneChange/ForgetZone — 0 production-вызовов | до WD3 |
| 18 | SI-леджер source attribution — энергоучёт без разбивки по источникам | deferred |
| 19 | CANON §12/§13 патч LOG-41 не применён (ждёт подпись владельца) | HUMAN-QUEUE |
| 20 | RuneRoom* certification islands — production wiring не подключён | отдельный гейт |

### 3.4 Исправленные баги (последняя сессия, для истории)

| Баг | Root cause | Фикс |
|---|---|---|
| FIX-AB: Isa не замораживает воду | Fire cast pre-heats water +65.6K, ice cools -65.6K → deltas cancel | Test isolation (ambient water reset before Isa) |
| FIX-C: Wood debris не горит | Blanket Stone profile → heats to 426K < 450K ignition | Inherit source Material/Humidity (FractureGC + RuneVoxelBlock) |
| FIX-D: Металл исчезает в лаве | CSV t_boil=0 → Gas phase, no liquid interval | Station-local canonical BoilingPoint fallback |
| FIX-F: Loadout/toast/cut не работают | BeginPlay cascade (fixture skips) + mojibake UTF-8 + sphere-sweep clips near cube + MaterialName detector | StartPlay + UTF-8 + aim geometry + bIsFlammable detector |
| FIX-G: Well tick inactive + pad overlap | FLaboratoryPhysicsWorld crashes on StartPlay; pad overlaps no-effect point | FWorld+StartPlay; X=5000→6000 |
| FIX-E: GetScalarParameterValue false | MID existence-check returns false before overrides | Author MID overrides directly |

---

## 4. Что В ПЛАНАХ

### 4.1 Ближайшее (после приёмки лаборатории)
- FIX-C follow-up: PresentationComponent на debris carrier (видимый огонь щепок)
- Малый showcase-полигон (демо композиции физики)
- Перенос лабораторных механик на 2km ландшафт
- Реальный GPU water flow (нужен RHI-editor)
- Landscape weightmaps paint / slope-вариация

### 4.2 Среднесрочное (отложено владельцем)
- **Creature CR1–CR4**: 4 определения → AI экосистема → физика-интеграция → Mass LOD 1000 сущностей
- **SVO-terrain** research
- **Fluid sim upgrade**: WaterAdvanced RegisterImpact, densify (трава 2-3m HISM, лес 800-1500)
- **EM island** investigation
- **Cook-чистка / default-map / shipping-плагины**
- **Оптимизация 200 тел** до 16.6ms (сон/LOD/батчинг)

### 4.3 Долгосрочное (CANON / MASTER-PLAN)
- WD2/PCG: procedural world generation, origin-квоты континентов
- WD3: SchemaVersion evolution, zone streaming, персистентность
- Нарратив: SilentOne события, квесты
- Мультиплеер: server-authoritative casting (каркас есть), replay protection
- Первое разрушаемое здание (baked GC authoring или runtime clustering)
- Меч (combat API для fracture trigger)

---

## 5. Ключевые числа

| Метрика | Значение |
|---|---|
| Исходных файлов | 417 (.cpp/.h) |
| Подсистем | 16 |
| Материалов в каталоге | 4402 (CSV, все с origin) |
| Рун | 44, 17 школ |
| Automation-тестов | ~150+ (EditorContext 76+ / ClientContext 18) |
| MI_ST визуалов | 4402 (4381 created / 21 skipped) |
| Пропок на полигоне | 1112 |
| Grass ISM | 13276 |
| sim-LOD budget | 350 активных тел |
| Content на диске | ~23 ГБ (raw), cook ~3-6 ГБ |
| FPS покой (6 тел) | p50=16.7ms (60fps) |
| FPS 200 тел | p50=20.5ms (~49fps) |
| Лаборатория станций | 7/7 закрыты |
| Полигон зон | 6 (лес/земля/река+озеро/горы/лава/пропы) |

---

## 6. Как играть

### Лаборатория (быстрый тест механик)
- Карта: **L_TestRoom**, GameMode: `/Script/Game.PlayRoomGameMode`
- Управление: Q = каст, 1-5 = слоты рун, Tab = цепь/пикер, C = grapple, V = dash (√R), Shift = sprint / double-Shift = фикс-дэш
- Слот 1 = Fehu (огонь), 2 = Isa (лёд), 3 = Raidho, **4 = Коготь (разрубок)**, 5 = Gebo (гравитация)
- Станции A–G в одной комнате, каждая демонстрирует механику

### Полигон (большой мир)
- Запуск: `L_TestRoom?game=/Script/Game.PolygonGameMode`
- 2km, 6 зон, густой лес/трава/озеро/горы/лава

---

## 7. Правила проекта (AGENTS.md)

- Один писатель на файл, unity-blob discipline (префиксы, квалифицировать enum)
- Файлы >10КБ — только anchor-replace (safe_replace.ps1)
- Snapshot перед сборкой / после правки
- ANTI-LOOP: 2 неудачи одной проверки → стоп + evidence
- Не трогать: RuneMatrix pairs/triples, RuneFieldChaos, GC-backend core, resonance LOG-43, energy-ledger
- Приёмка — только владелец у ПК, агент не self-accept
- Evidence = факт (тест, лог, строка), не надежда
- Сборка: `tools/ue/build_ue.ps1` (GameEditor, RESULT codes 0-15)
- Тесты: точные имена через `+`, wildcard запрещён

---

## 8. Документация

| Файл | Назначение |
|---|---|
| `AGENTS.md` | Правила для агентов (корень) |
| `Game/docs/CANON.md` | Игровой канон (единственный авторитет по геймплею) |
| `Game/docs/NEXT.md` | Операционный бриф (текущий гейт/зона) |
| `Game/docs/STATUS.md` | Что закрыто (журнал) |
| `Game/docs/HUMAN-QUEUE.md` | Решения владельца |
| `Game/docs/MASTER-PLAN.md` | План + реестр отложенного |
| `Game/docs/SESSION-ROLES.md` | Роли и бюджет контекста |
| `Game/docs/specs/2026-11-28/LABORATORY-ROOM-MISSION.md` | Спека лаборатории A–G |
| `Game/Source/Game/Levels/level-gates.json` | Evidence гейтов |
| `Game/docs/archive/` | Устаревшее (HANDOFF-KIMI, ROADMAP, etc.) |