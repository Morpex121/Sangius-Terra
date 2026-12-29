# LABORATORY-ROOM-MISSION — малая комната-лаборатория + плейтест-фиксы физики

Дата: 2026-11-28. Автор: оркестр. Исполнитель: Qoder-сессия 32a8efda (reuse).
Канон: LOG-49 (CANON.md). Протокол владельца: research → **поочерёдные** фиксы, один гейт за раз.

## 0. Зачем
Плейтест большого полигона: эффекты не проявляются, потому что почти всё статично/Indestructible/
Nanite/без MaterialState. Владелец решил: **сначала малая комната-лаборатория** для быстрой проверки
каждого поведения, потом перенос на ландшафт. База УЖЕ есть — `APlayRoomGameMode`
(`Game/Source/Game/Levels/PlayRoomGameMode.cpp`), пол 20×20м (Floor 2000×2000×100uu, :437).
Не строить с нуля — расширить PlayRoom станциями и починить поведения, проверяя в комнате.

## 1. Железные правила (AGENTS.md)
- Файл >10КБ — только якорная замена (Edit/safe_replace), не писать целиком.
- Перед сборкой и после каждой правки — `tools/ue/snapshot.ps1`.
- Сборка `tools/ue/build_ue.ps1` (GameEditor), RESULT=0 OK; тесты только точные имена через `+`.
- Unity-blob: префиксы помощников, квалифицировать enum, без file-scope `using namespace`.
- НЕ трогать: RuneMatrix пары/тройки, RuneFieldChaos, GC-backend ядро, резонанс LOG-43, energy-ledger.
- НЕ ослаблять assert. ANTI-LOOP: 2 неудачи одной проверки → стоп, evidence, конец сессии.
- Редактор/сборку управляешь сам: закрыть UnrealEditor/CrashReportClientEditor перед сборкой.
- Evidence = факт: точное имя теста, путь лога, путь скрина, строка-доказательство. Прямые слэши.

## 2. Evidence текущих багов (file:line)
- **Пол не реагирует**: PlayRoom Floor/Wall tagged `Indestructible` (PlayRoomGameMode.cpp:418) и
  статичны. `UnivFractCutTarget`/`ApplyFractureStress` refuse Indestructible/без MeshComp.
  Landscape на полигоне — статичный ALandscapeProxy (не Chaos-тело) → гравитация/огонь/лёд не берут.
- **Дерево→воксели, не горят**: fracture primary = GC source-mesh cut
  (FractureGC.cpp:1068 FractureGCProductionFracture), fallback = voxel debris
  (RuneVoxelBlock.cpp:248 SpawnFractureDebris — engine-cube cells re-skinned source mesh).
  GC cut refuses без CPU-readable LOD0 / bAllowCPUAccess (FractureGC.cpp:852-893) → Nanite-деревья
  полигона дают voxel fallback. GC carrier имеет ОДИН URunePhysicsComponent (FractureGC.cpp:1039,
  AddToActor Stone затем InheritThermalState) — отдельные осколки внутри GC не горят независимо.
  Voxel cells — UStaticMeshComponent БЕЗ physics/material-state → не горят.
- **Металл в лаве исчезает**: лава-пул полигона = статичный Stone-бокс T=0
  (PolygonGameMode.cpp:1163 PolygonBoxProp ...0.f...true), НЕ горячий. Фазовая модель корректна
  (MaterialProfile.cpp:105 GetStateFromEnthalpy Solid→Liquid→Gas; AddHeatEnergy:151).
  Presentation molten flow (MaterialStatePresentationComponent.cpp:186-210 SetMolten/SetFluid).
  Burn-out collapse hides owner (:162-172) только при bIsBurning && fuel<=0. Исчезновение металла
  надо ВОСПРОИЗВЕСТИ в комнате и найти причину (gas-фаза? kill-volume? выпадение из мира?).
- **Вода плещется, не течёт**: PlayRoom Water = статичный бокс (PlayRoomGameMode.cpp:459).
  На полигоне water visual flow params (PolygonGameMode.cpp:388-416 Flow Angle/Speed) — только
  визуал MID, нет направленного течения тела. RuneShallowWaterSubsystem/RuneBuoyancyComponent —
  WaterBody-gated мост. Нужен реальный направленный flow.
- **Рубить непонятно как**: cut-руна = Claw/Коготь (RuneTypes.h:59 RuneCutMapping::IsCutRune).
  Дефолтный loadout = Fehu/Isa/Raidho/Uruz/Gebo (RuneLoadoutComponent.cpp:23) — **Claw НЕ в слотах**.
  Cast = Q (IA_CastRune, PlayerCharacter.cpp:220). Слоты 1..5 (RuneInputRuntimeBindings.cpp:29).
  Владелец не знает, что надо экипировать Коготь и кастовать Q.
- **ЧД/звезда — сферы**: AGravityWellActor (GravityWellActor.cpp) — гравитация+приливный разрыв+жар
  ЕСТЬ (Tick:256-333), но тянут только `IsSimulatingPhysics()` тела (:270) и греют только актёров с
  UMaterialStateComponent (:326). Визуал = BasicShapeMaterial sphere (:240-252) + малый Niagara aura.
  В комнате с динамическими телами эффекты проявятся; визуал сферы — вторично.

## 3. Станции комнаты (расширить PlayRoom, поочерёдно)
Добавить в BuildPlayRoom компактные станции (каждая — отдельный гейт/тест/скрин):

### FIX-A Реактивный пол (земля тянется/горит/мёрзнет)
- Структурный Floor/Wall оставить Indestructible (игрок не проваливается).
- Добавить «реактивные плитки» пола: динамические UStaticMeshComponent-тела (Wood/Soil/Ice),
  `SetSimulatePhysics(true)`, `SetEnableGravity(true)`, с UMaterialStateComponent + URunePhysicsComponent
  (профиль из UMaterialData через GetMaterialData), БЕЗ Indestructible. По ним: ЧД/звезда тянут,
  огонь жжёт, лёд морозит. Тест: плитка симулирует, имеет MaterialState, не Indestructible.

### FIX-B Огонь/лёд world-effect на пол (LOG-48)
- Fehu/Isa: bWorldEffect=true в cast-пути (RuneCasterComponent.cpp:361-388 регион) → каст огня/льда
  в точку пола спавнит world heat/cold, действующий на реактивные плитки.
- СОХРАНИТЬ резонанс-гейт LOG-43 (не ослаблять регрессию). Тест: огонь поджигает Wood-плитку
  (bIsBurning), лёд морозит Water-плитку (SolidFraction→1). Скрин: горящая/замёрзшая плитка.

### FIX-C Дерево → горючие щепки (не воксели)
- В комнате Log/Kindling = Wood-боксы (PlayRoomGameMode.cpp:501-502). Cut (Claw) → GC source-mesh
  shards. Убедиться: GC cut УСПЕШЕН (бокс имеет CPU LOD0), осколки наследуют Wood-профиль и
  **горючие** (per-shard MaterialStateComponent с bIsFlammable/Wood). Если GC refuse → voxel fallback,
  но voxel cells тоже должны наследовать горючесть. Тест: cut Wood → shards с Wood-профилем,
  поджигаются. Скрин: щепки горят. (Для Nanite-деревьев полигона — отдельно, после комнаты:
  bAllowCPUAccess/non-Nanite fracture mesh; НЕ в этой миссии.)

### FIX-D Металл в ГОРЯЧЕЙ лаве → трансформация (не исчезает)
- Добавить станцию «лава»: горячий пул Basalt/Stone профиль T≥1200K (MakeLavaProfile / данные),
  UMaterialStateComponent, проводит тепло (ThermalPropagationSubsystem contact). Metal Bar
  (Iron, PlayRoomGameMode.cpp:517) кладётся в лаву → AddHeatEnergy → Solid→Liquid (molten).
- ВОСПРОИЗВЕСТИ исчезновение и найти причину. Металл должен ОСТАТЬСЯ телом с другими свойствами
  (molten: течёт/светится, SetMolten), НЕ удаляться/не прятаться. Если gas-фаза прячет — исправить
  на трансформацию/диссипацию с видимым результатом. Тест: металл в лаве → Phase Liquid,
  actor жив/видим, MaterialState T растёт. Скрин: раскалённый/плавящийся металл в лаве.

### FIX-E Вода течёт (не плещется)
- Добавить канал/лоток с направленным течением: flow-velocity поле или Water plugin flow-map
  (research существующее колесо: WaterBodyRiver flow / NiagaraFluids advection). Вода visibly
  течёт по каналу, не просто плещется в статичном боксе. Тест: у воды есть ненулевой
  flow-velocity/направление. Скрин: текущая вода. (Если реальный flow требует RHI-editor —
  зафиксировать evidence и предложить минимальный data-driven flow, не изобретать велосипед.)

### FIX-F Cut-UX (рубить понятно)
- Добавить Claw (Коготь) в дефолтный loadout (RuneLoadoutComponent.cpp:23) ИЛИ отдельный слот,
  + on-screen toast-подсказка при старте: «Коготь (слот N) + Q = разрубить объект».
- Тест: дефолтный loadout содержит Claw; cut Log через Claw+Q даёт щепки. Скрин: toast + разрубленный Log.

### FIX-G ЧД/звезда — реальный визуал + тянут тела комнаты
- В комнате: спавн-пад для Gebo/TheOne/Cosmos рядом с реактивными плитками/props → гравитация
  visibly тянет динамические тела, жар греет MaterialState-тела. Код уже есть (GravityWellActor).
- Визуал: улучшить сферу (звезда — emissive radiant; ЧД — тёмный + аккреционный диск), не просто
  цветной BasicShapeMaterial. Вторично после того, как эффекты проявятся. Тест: well тянет
  симулирующую плитку (velocity к центру). Скрин: ЧД/звезда тянут объекты.

## 4. Порядок и приёмка
Поочерёдно A→B→C→D→E→F→G. Каждый: правка → snapshot → build (RESULT=0) → точный тест →
скрин станции (monolith MCP, integrated level, не isolated black) → evidence в level-gates.json →
коммит → следующий. НЕ self-accept: приёмка владельца у ПК.
Регрессия LOG-43/LOG-44 (резонанс-гейт, fracture/composition) — зелёная, не ослаблять.
Финал: отчёт оркестру — какие станции работают, скрины, что осталось для переноса на ландшафт.

## 5. Загрузка комнаты
Проверить, как PlayRoom грузится (map / GameMode override). Если нет playable map — завести
минимальный уровень или использовать существующий PlayRoom map, чтобы владелец мог зайти и
быстро тестировать. Evidence: путь map / как запустить.