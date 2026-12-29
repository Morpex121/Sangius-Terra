# Skill: ue-gc-break-58 — Geometry Collection break в UE 5.8

Продукт RESEARCH-гейта фазы D (SESSION-2026-11-23b). Замеры, не угадывание.
Статус:конфиг разрушения установлен, но broken=0 в transient-фикстуре — корень глубже.

## API (GeometryCollectionComponent.h, GeometryCollectionSimulationTypes.h)
- `EDamageModelTypeEnum : uint8` (GeometryCollectionSimulationTypes.h:110):
  `Chaos_Damage_Model_UserDefined_Damage_Threshold` = **0** (первое значение),
  `Chaos_Damage_Model_Material_Strength_And_Connectivity_DamageThreshold` = 1.
- `EnableClustering` (bool UPROPERTY, :1002) — clustering вкл/выкл.
- `DamageModel` (EDamageModelTypeEnum UPROPERTY, :1024), setter `SetDamageModel` (:1027).
- `DamageThreshold` (TArray<float> per-piece, :1030), setter `SetDamageThreshold` (:1036).
- `ApplyExternalStrain(ItemIndex, Location, Radius=0, PropagationDepth=0, PropagationFactor=1, Strain=0)` (:714).
- `CrumbleCluster(ItemIndex)` (:733), `CrumbleActiveClusters()` (:740).
- `IsRootBroken()` (:827) публичный; `IsBroken(index)` НЕ публичный (внутренний
  BrokenAndDecayedStates.GetIsBroken, :1908). `GetRootIndex()` (:811).
- Sim-core defaults (GeometryCollectionSimulationCoreTypes.h:186): DamageModel=UserDefined,
  EnableClustering=true, DamageEvaluationModel=StrainFromDamageThreshold.

## Иерархия (вариант C доказан, FractureGCTests.cpp:151)
4 куска AppendStaticMesh + корень AppendTransform; ParentTransforms(root, pieces);
SimulationType[root]=FST_Clustered, pieces=FST_Rigid; **Level-атрибут** (TransformGroup):
root=0, leaves=1 (без Level корень не опознаётся как кластер); InitializeMaterials(false);
GeometryCollectionAlgo::PrepareForSimulation(Collection).

## ЗАМЕРЫ (run-20261122-162225 / 162559, transient FractureGCTestWorld, nullrhi)
1. GCBREAKDIAG: EnableClustering=1, DamageModel=0(UserDefined), SetDamageThreshold([1.0]×5),
   ApplyExternalStrain(root, Radius=100, Depth=1, Strain=1000)+CrumbleCluster(root), 3 шага
   → **IsRootBroken=0**.
2. GCBREAKDIAG2: +collision PhysicsBody/Block, 5 шагов инициализации, strain по ЛИСТОВЫМ
   (Radius=200, Depth=3, Strain=1e6), CrumbleCluster(root)+CrumbleActiveClusters(), 5 шагов
   → **IsRootBroken=0**.

## ВЫВОД
Конфиг (EnableClustering + DamageModel=UserDefined + DamageThreshold per-piece) НЕОБХОДИМ,
но НЕ ДОСТАТОЧЕН для разрушения в transient-фикстуре. FractureGCSpawnFragments сейчас НЕ
задаёт DamageModel/EnableClustering/DamageThreshold — это нужно добавить (production-фикс),
но замеры показывают: даже с полным конфигом cluster не ломается. Корень глубже: cluster
union / connection graph не создаётся или не инициализируется в transient-world.

## СЛЕДУЮЩИЙ RESEARCH (не угадывать, замерять)
- Создаётся ли ClusterUnion: inspect FClusterCreationParameters / ConnectionGraph после
  PrepareForSimulation; логирует ли GC component cluster count при RegisterComponent.
- Нужен ли `PrepareForSimulation` ДО SetRestCollection, или component сам строит connections
  при EnableClustering=true на RegisterComponent.
- Проверить на НЕ-transient ассете (сохранённый GC с clustering) vs runtime-built: возможно
  transient Collection не сериализует clustering-атрибуты (ClusterUnionIndex/ConnectionGraph).
- DamageEvaluationModel=StrainFromDamageThreshold: strain должен превысить DamageThreshold
  на единицу площади; проверить единицы strain vs threshold (возможно strain нормируется).
- Альтернатива: ApplyBreakingForce / radial damage вместо ApplyExternalStrain.

## ANTI-LOOP
2 замера (root strain / leaf strain+crumble) → broken=0. Не повторять те же вариации.
Следующий шаг — замер cluster union/connection graph, не новый strain.

## ГЕЙТ ЗАМЕРА CLUSTER UNION (2026-11-23 ~18:08, Monolith, самозапуск LOG-39)
Мост ЖИВ: редактор самозапущен (Start-Process UnrealEditor.exe + Game.uproject), готовность
~46 с (старт 18:07:34 → editor_query ответил 18:08:20). Persisted GC создан в /Game/Dev/GCDiag/
(GeometryCollectionFactory), damage_model asset default = Chaos_Damage_Model_UserDefined(0).
ОГРАНИЧЕНИЕ: Python API НЕ exposes cluster union / ConnectionGraph / NumClusters. geometry_source —
массив источников; root_proxy_data — mesh_transforms/proxy_meshes (root_proxy deprecated).
FClusterUnionManager / ConnectionGraph — внутренний C++, не UPROPERTY → мостом не читать.
H1/H2/H3 НЕ разведены мостом. Нужен C++ RESEARCH-диагностик → спека
docs/specs/2026-11-22/D-gc-cluster-union-research.md. Diag-ассет удалён, редактор закрыт штатно
(quit_editor), режим сборки восстановлен. Замер не имитирован.

## ДОЛГ PRODUCTION (read-only подтверждено, FractureGC.cpp:45-73)
FractureGCSpawnFragments создаёт UGeometryCollectionComponent только SetRestCollection +
SetupAttachment + RegisterComponent. НЕ задаёт DamageModel / EnableClustering /
DamageThreshold. Для fix-гейта: добавить EnableClustering=true,
DamageModel=UserDefined_Damage_Threshold, SetDamageThreshold(per-piece). Но замеры выше
показывают: даже полный конфиг на transient не ломает → сначала развести H1/H2/H3.

## САМОЗАПУСК РЕДАКТОРА (LOG-39 / §15.9, прямое указание владельца)
Агент сам управляет режимами: для editor-гейта стартует редактор, перед сборкой закрывает.
Команда запуска:
Start-Process "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe" -ArgumentList '"C:\Users\Hasee\Desktop\projekt\Game\Game\Game.uproject"'
Опрос monolith_status / editor_query(get_build_status) каждые 15 с, до 6 мин (холодный старт+шейдеры).
Перед сборкой: закрыть редактор (save→quit через MCP, иначе Stop-Process UnrealEditor), дождаться
завершения процесса (DLL свободна), сборка только C:/Temp/build_ue.ps1. HUMAN-QUEUE — только решения.

## C++ ЗАМЕР CLUSTER UNION (run-20261122-203209, фаза D RESEARCH закрыт)
Временный тест Game.Materials.GCClusterUnionDiag (УДАЛЁН после замера), две инстанции
с идентичным конфигом (EnableClustering=1, DamageModel=UserDefined(0), DamageThreshold[1.0],
Level root=0/leaves=1, SimulationType root=Clustered/leaves=Rigid, PrepareForSimulation):
(a) persisted GC save+reload (/Game/Dev/GCDiag/GC_DiagCpp, УДАЛЁН), (б) transient NewObject.
ДО нагрузки (обе): NumTransforms=5, ParentEdges=4, L0=1, L1=4 (2 уровня, иерархия корректна).
Persisted КОМПОНЕНТ: EC=1 DM=0 Thr0=1.0. SIMPARAMS после RegisterComponent: EC=1 DM=0
Thr0=1.0 Sim=1 → конфиг ДОЕЗЖАЕТ до симуляции, H3 ОПРОВЕРГНУТА.
Persisted СИМУЛЯЦИЯ: NumClusters=0, Unions=0, RootUnion=-1, ConnectionGraph Edges=0
→ H2 ПОДТВЕРЖДЕНА: cluster union не создаётся (0 рёбер), ломать нечего. Strain пропущен (ANTI-LOOP).
Transient: RegisterComponent CRASH — Assertion HasAttribute(Name, Group)
(ManagedArrayCollection.h:356) через proxy init (Chaos→GeometryCollectionEngine).
Persisted инициализируется (PostLoad сериализации чинит атрибуты), transient — нет.
ВЫВОД ПО ГИПОТЕЗАМ:
- H2 (корень): ConnectionGraph 0 рёбер → union не создаётся даже при полном конфиге,
  доезжающем до симуляции. Причина IsRootBroken=0 (run-162225/162559).
- H3 опровергнута: simparams == компоненту.
- H1 («union в persisted, нет в transient») опровергнута: persisted тоже 0 unions.
  Вторично: transient падает на proxy init (не несёт атрибуты, которые чинит диск).
ConnectionGraph строится НЕ в PrepareForSimulation, а в InitializeBodiesPT
(GeometryCollectionPhysicsProxy.cpp:1648-1670) → FRigidClustering::GenerateConnectionGraph
(PBDRigidClustering.cpp:2131/2178, вызов :310) по близости геометрии. 0 рёбер = куски
не опознаны как связанные → направление fix-гейта: условия GenerateConnectionGraph
(расстояния/overlap кусков, параметры кластеризации), не strain.
ДОЛГ PRODUCTION (read-only): FractureGCSpawnFragments (FractureGC.cpp:45-73) не задаёт
DamageModel/EnableClustering/DamageThreshold. Fix-гейт (решение владельца): добавить их
+ устранить корень H2 (0 рёбер ConnectionGraph). FragmentBound + D6 — после фикса.

## FIX-ГЕЙТ D — 2 ПОПЫТКИ, BLOCKED (run-20261122-211244 / 215412)
Владелец разрешил fix. FractureGCEnsureBreakableCollection (production, сохранён):
(1) BuildSimulationData cook-шаг (Simulation-атрибуты); (2) FCollectionConnectionGraphFacade
DefineSchema/Connect звезда между siblings → conn=3; (3) leaf=FST_Rigid+SimulatableParticles=true,
root=FST_Clustered; конфиг EnableClustering/UserDefined/threshold ПОСЛЕ SetRestCollection.
TerrainUntouched GREEN (pump-цикл + read-back). FragmentBound broken=0 of 32 ОБЕ попытки.
GCFRAG замер (run-215412, фрагмент 0): EC=1 DM=0 Thr0=1.0 Sim=1 Root=4 NumT=5 clusters=0
unions=0 conn=3; листья simtype=1 restSim=1 dynSim=1 geom=1 particle=0 clusterhdl=0;
root simtype=2 particle=1 clusterhdl=1 children=0 edges=0 broken=0.
КОРЕНЬ ГЛУБЖЕ: conn=3 на facade, но solver clusters=0/children=0 — рёбра facade НЕ грузятся
в ConnectivityEdges solver-кластера; leaf particle=0 (частицы листьев не создаются несмотря
на SimulatableParticles=true). InitializeBodiesPT :1691-1730 не грузит facade-рёбра;
InitializeDynamicCollection :1102 / BuildNonClusters_Internal :1170/1601 не создаёт leaf handles.
gc.MinGCClusterSize — UObject GC (UObjectClusters.cpp:45), не Chaos (опровергнуто).
ANTI-LOOP: 2 попытки исчерпаны → RESEARCH-гейт (docs/specs/2026-11-22/D-fix-findings.md),
не 3-я вариация. Следующее: замерять solver-путь создания leaf particles и загрузки facade-рёбер,
не варьировать strain. Возможно нужен baked cluster union (fracture engine cook) или persisted-ассет.

## КОРЕНЬ SOLVER-ПУТИ ПОДТВЕРЖДЁН КОДОМ (D-fix3 RESEARCH, 2026-11-23)
leaf particle=0 ⟺ EffectiveParticles[leaf]=false ⟺ leaf Implicits=null в DynamicCollection.
CalculateEffectiveParticles (GeometryCollectionPhysicsProxy.cpp:3207-3211) требует
`Implicits[i].IsValid()`; иначе FromTransformToParticleIndex=INDEX_NONE (:732) →
CreateNonClusteredParticles (:1170) не создаёт leaf handle → facade-рёбра (:1714-1725)
не грузятся (оба handle null) → root одиночный BuildNonClusters_Internal (:1607) → broken=0.
ПОЧЕМУ Implicits null: дефолт ImplicitType=**Chaos_Implicit_Convex** (GeometryCollectionObject.cpp:186);
CreateImplicitGeometry Convex строит implicit ТОЛЬКО при ConvexHullAttribute+TransformToConvexIndices
(**GeometryCollectionPhysicsProxy.cpp:5239-5254**). AppendStaticMesh их НЕ создаёт → leaf Implicits null
даже при SimulatableParticles=true. Root clusterhdl=1 — workaround
bGeometryCollectionAlwaysGenerateGTCollisionForClusters (:87/:3120), не leaf particles.
FIX (минимальный, runtime): перед cook если Convex && !ConvexHullAttribute →
ImplicitType=**Chaos_Implicit_Box** (NewImplicitBox из bounding box, :5219-5226, без convex-атрибутов).
Применён в FractureGC.cpp шаг 0. Cooked-ассет с ConvexHull не трогать. GCFRAG diag: restImpl/dynImpl.
НЕ strain, НЕ persisted-ассет, НЕ fracture-engine cook — тип implicit листа.