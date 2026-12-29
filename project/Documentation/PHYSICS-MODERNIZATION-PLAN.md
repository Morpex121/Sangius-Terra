# SANGIUS TERRA — План модернизации физики (UE-рамки)

Обновлён: 2026-11-19
Статус: **проект плана, не принят к исполнению**. Архитектурные развилки (§2) требуют решения человека.
Основание: `docs/CANON.md` (единственный авторитет). Связанные: `IMPLEMENTATION-PLAN-CPP.md`, `PLANET-PLAN.md`.
Назначение: что доделать для полноценной физики, встроенной в штатные UE-подсистемы, с современными технологиями; в каком порядке; с какими гейтами.

> Метод проверки: греп по `Source/Game` на `GeometryCollection|FieldSystem|Niagara|MassEntity|AsyncPhysics|WorldPartition|LargeWorld|PhysicsField` + чтение `RuneFieldChaos.h`, `RunePhysicsSceneSubsystem.h`, `PLANET-PLAN.md`, `IMPLEMENTATION-PLAN-CPP.md`. Пункты «не обнаружено» означают отсутствие в C++ на 2026-11-19; часть может существовать в Blueprint/контенте.

---

## 1. Что уже есть (оценка текущего состояния)

Кастомный слой поверх Chaos развит и местами современен — **не переписывать ради переписывания**:

- `Runes/RuneFieldChaos.*` — sim-callback'и `Presimulate | PostSolve | PhysicsObjectUnregister`, SI-леджер в джоулях, generation-based revocation, потокобезопасная публикация GT→physics (`FAdmission` atomic), spatial admission зарегистрированных тел без world scan. Это идиоматичный async-safe Chaos.
- `Runes/RunePhysicsSceneSubsystem.*` — capture-поля, арбитраж владения, constraint-линки, retirement-fences, door capture/break с energy-бюджетами (joules).
- `Runes/RuneRoomSparseVoxel`, `RuneConvexFracture`, `RuneVoxelFracture` — воксельный fracture на `DynamicMesh`/`GeometryCore` (канон §11: Red Faction-like).
- `Materials/*` — энтальпийная модель (MAT-H1/H2), реакции из данных (MAT-R3), контактный граф (MAT-C2, **сломан**).
- `Game.Build.cs`: Chaos, Niagara, PhysicsCore, GeometryCore, DynamicMesh, GeometryFramework, D3D12RHI, RenderCore.

**Не обнаружено в C++:** Geometry Collections / Chaos Destruction, Chaos Field System, MassEntity, async physics tick, World Partition, LWC-аудит. Niagara используется только для cast-VFX (`RuneCasterComponent`).

---

## 2. Архитектурные развилки (решение человека, блокируют фазы)

| # | Развилка | Варианты | Что ограничивает |
|---|---|---|---|
| F1 | Разрушаемость: воксели vs Geometry Collections | (а) гибрид: GC для объектов + воксели для terrain; (б) только кастомные воксели; (в) только GC | Канон §11 требует воксели; GC mesh-based. Определяет «вписанность» в UE |
| F2 | Поля: свой `RuneFieldChaos` vs Chaos Field System | (а) оставить свой (SI-корректен), Field System только для визуализации/falloff; (б) мигрировать на Field System | Свой фреймворк уже мощный; миграция costly |
| F3 | Стриминг/бюджет: кастом vs World Partition + Mass | (а) свой пул чанков + бюджет 200 тел (как в PLANET-PLAN); (б) WP + HLOD + MassEntity | PLANET-PLAN явно отвергает RealtimeMeshComponent; WP/Mass дают стриминг/LOD/репликацию из коробки |
| F4 | Магическая проводимость | скаляр `MagicalConductivity` vs канонический `Affinity` (per-school) | Солвером пока не потребляется; открыто с MAT-R3 |
| F5 | Гравитация персонажа на сфере | `CharacterMovementComponent::SetGravityDirection` (UE 5.3+) vs своя логика | Проверить в 5.8 с Chaos-персонажем (открытый вопрос PLANET-PLAN §11) |

**Правило:** пока F1–F3 не решены, фазы PH3/PH5/PH6 не начинать beyond spike.

---

## 3. Фазы и гейты

Принципы `IMPLEMENTATION-PLAN-CPP.md` §0 действуют: порядок по зависимостям; каждый пункт заканчивается тестом; один писатель на файл; сначала данные/логика, потом визуал; 3 неудачи → читать документацию движка.

### PH0 — MAT-C2: граф контактов (блокер, тир 0)

**Проблема.** `ContactModification` callback событийный: срабатывает на удар (records=1), не на resting-шагах (batches=0 даже при отключённом сне). Граф голодает → FI1/FI2 и долгий теплообмен не работают. Evidence: `mat-gates.json` MAT-C2, runs 20261119-103857…110905.

**Современное решение.** Пер-тиковое чтение персистентных контактов solver'а (`FPBDCollisionConstraints` / contact container `Chaos::FPhysicsSolver`), либо contact queries. Не полагаться на стрим callback'а. Альтернатива — тепловое поле через Field System (PH2, после WD3).

**Зона:** `Materials/ThermalPropagationSubsystem.*` (C11).

**Гейты (все должны пройти, assert'ы не ослаблять):**
- `Game.Materials.ContactGraph.HeatFlowsThroughActualContact`
- `Game.Materials.ContactGraph.NoTransferWithoutContact`
- `Game.Materials.ContactGraph.ContactEndsOnSeparation`
- `Game.Materials.ContactGraph.NoDuplicatePairsAndCleanTeardown`
- `Game.Materials.HeatSpreads` (FI1, переоткрыт)
- `Game.Materials.ContactOxidation` (FI2, переоткрыт)
- `Game.Materials.Enthalpy.ExchangeConservesEnergy`

**Зависимости:** нет. **После:** re-verify FI1/FI2 в `field-gates.json`.

### PH1 — стабилизация: физматериал + async physics + отладка (тир 1)

**Что делать.**
- Связать `UMaterialData.PhysicalMaterial` (`UPhysicalMaterial`: friction/restitution/density) с `FBodyInstance` при спавне тел; плотность/трение из CSV.
- Включить async physics tick (`SetAsyncPhysicsTickEnabled`), фиксированный timestep; проверить стабильность SI-леджера `RuneFieldChaos` на async.
- Подключить **Chaos Visual Debugger (CVD)** / `p.Chaos.Solver.DebugDraw` для контактов/островов сна (помогает PH0).

**Зона:** `Materials/*`, `Runes/RunePhysicsComponent.*`, конфиг.

**Гейты:**
- `Game.Physics.PhysicalMaterialDensity` — плотность тела совпадает с CSV-профилем.
- `Game.Physics.AsyncTickStable` — 1000 шагов async, энергия/позиции не дрейфуют относительно синхронного эталона.

**Зависимости:** PH0 (для контактной отладки). Дёшево, делать рано.

### PH2 — пространственные поля (тир 1, после WD3)

**Что делать.** Пространственная симуляция полей вместо мгновенного расчёта при касте (канон §4). Варианты по F2: Chaos Field System (`FieldSystemComponent`, falloff) для пространственных полей; GPU-compute через Niagara sim stages / compute shaders для пропагации.

**Ограничение канона:** compute shaders — **только после WD3** (`IMPLEMENTATION-PLAN-CPP.md` §11). Не начинать раньше.

**Гейты:**
- `Game.Field.SpatialPropagation` — тепло распространяется в пространстве, не только в точке каста.
- `Game.Field.GpuCpuParity` — GPU и CPU дают совпадающий результат в пределах допуска.

**Зависимости:** WD3 (персистентность), F2.

### PH3 — разрушаемость в UE-рамках (тир 1, по F1)

**Что делать.** По решению F1: гибрид Geometry Collections (объекты) + воксели (terrain), либо осознанный кастом. Если GC: fracture patterns, clustering, damage propagation; связь с `UMaterialData` (strength/fracture threshold/brittleness).

**Гейты:**
- `Game.Destruction.FractureByThreshold` — тело ломается при ThermalShock > FractureThreshold материала.
- `Game.Destruction.MaterialDriven` — granite (порог 1400) и wood (порог 30) ломаются по-разному от одного каста.
- `Game.Destruction.Persistence` — обломки сохраняются/восстанавливаются (с WD3).

**Зависимости:** F1, WD3.

### PH4 — персистентность зоны (WD3, тир 2)

Уже описано в `IMPLEMENTATION-PLAN-CPP.md` §7 (WD3). Канон §11: delta compression + zstd + offload. **Забвение ТОЛЬКО от действий игрока, не по времени** (канонная правка пользователя 2026-11-19; CANON.md:339 «Forgetfulness через N игровых дней» устарел — правка канона за человеком). Штатно — World Partition data layers + save-подсистема (по F3).

**Гейт:** `Game.World.ZoneRemembers` (из плана). **Блокирует планету** (PLANET-PLAN §8).

### PH5 — планета: физика масштаба (тир 2, по PLANET-PLAN)

Фазы A–F из `PLANET-PLAN.md` (A не начата). Физико-технологическая привязка:

| Фаза | UE-технология | Физические гейты (из PLANET-PLAN) |
|---|---|---|
| A floating origin | LWC (`FVector` double), `UWorld::RequestNewWorldOrigin`, аудит `FVector3f`/Chaos/шейдеры, `FWorldLocation`, `IGravitySource` | A1–A5 (дрожание тел на 16.7 млн м — главный риск) |
| B куб-сфера + гравитация | `SetGravityDirection` (F5), радиальная g linear inside | B1–B4 |
| C стриминг | WP + HLOD (F3) или свой пул; `UE::Tasks`, отменяемая генерация | C1–C4 |
| D рельеф | шум по сиду, коллизия только в радиусе 300 м | D1–D3 |
| E дыры | SDF/вычитание капсул, ключи `(PlanetId, ChunkKey, InstanceId)` | E1–E4 |
| F биомы | `UContinentBiomeData` + PCG, бюджет кэша 200 МБ | F1–F3 |

**Первое:** spike на сфере R=200 м с радиальной гравитацией и ребейзингом (PLANET-PLAN §8). Если физика дрожит — вся архитектура меняется.

**Зависимости:** WD3 (PH4), F3/F5.

### PH6 — экосистема и симуляция LOD (тир 2, по F3)

**Что делать.** Канон §11: ближняя/средняя/дальняя симуляция, тик раз в игровой час/день. Сейчас свой бюджет 200 тел (`URuneActiveBodyBudget`). Современный путь — **MassEntity (Mass framework)** для массовых сущностей + significance-based ticking + Chaos solver LOD.

**Гейты:**
- `Game.Sim.LodFarStatistical` — дальняя зона симулируется статистически, не потельно.
- `Game.Sim.BudgetHolds` — 1000 сущностей в бюджете памяти/кадра.

**Зависимости:** F3, CR4 (монстры), AI4 (экосистема).

### PH7 — жидкости и polish (тир 3)

- **Niagara Fluids** (GPU) / Chaos fluids — вода/лава/кровь. Гейт `Game.Fluid.VolumeConserved`.
- **GPU-compute поля** — после WD3 (см. PH2).
- **Iris + Chaos replication** — если multiplayer; сейчас не адресовано. Гейт `Game.Net.PhysicsReplicated`.

---

## 4. Рекомендуемый порядок (по зависимостям)

```
PH0 (контакты) ──► PH1 (физматериал/async/CVD)
                         │
WD3/PH4 (персистентность) ──► PH2 (поля) ──► PH3 (разрушение, F1)
                         │
                         └──► PH5 (планета A→F, F3/F5) ──► PH6 (Mass, F3)
                                                                  │
                                                            PH7 (fluids/net)
```

1. **PH0** — разблокировать FI1/FI2, тепло/химию.
2. **PH1** — дёшево, стабилизация + отладка.
3. **PH4 (WD3)** — без персистентности планета бессмысленна.
4. **PH5 A** — spike floating origin; затем B–F.
5. **PH2/PH3/PH6/PH7** — по мере масштаба и решений F1–F3.

---

## 5. Что НЕ делать сейчас (канон-согласовано)

- Compute shaders для полей — только после WD3 (план §11).
- Реальный рельеф на 33 380 км — только после A/B докажут стабильность физики.
- Миграция `RuneFieldChaos` на Field System wholesale — он SI-корректен и async-safe; сначала F2.
- Замена воксельной разрушаемости на GC без решения F1 (канон §11).
- Полный бестиарий/LLM — вне физики, по плану.

---

## 6. Открытые вопросы (человек)

1. F1–F5 (§2) — архитектурные развилки.
2. Терминальная скорость при падении в тоннель: физика или магия? (PLANET-PLAN §11)
3. Наклон оси/вращение планеты: влияют на гравитацию или только день/ночь визуально?
4. `SetGravityDirection` в UE 5.8 с Chaos-персонажем — работает или своя логика? (F5)
5. Атмосфера/высота: где «в мире» заканчивается и начинается космос?

---

## 7. Связь с evidence-бухгалтерией

- Текущий статус MAT/FI: `Source/Game/Materials/mat-gates.json`, `field-gates.json`.
- PH0 закрывает MAT-C2 и переоткрывает FI1/FI2 → после прохождения обновить оба JSON.
- Каждая фаза заканчивается записью evidence (точное имя теста, путь к логу/отчёту) и коммитом; одна сессия — один гейт (AGENTS.md §1).
- Канон обновляется только человеком с записью в §14.