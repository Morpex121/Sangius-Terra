# D fix-гейт — FINDINGS (RESEARCH solver-path: корень подтверждён кодом, fix применён)

Статус: FragmentBound RED (broken=0 of 32) до fix3; TerrainUntouched GREEN.
RESEARCH-гейт (новая переменная solver-путь, не 3-я вариация strain): корень НАЙДЕН кодом.
Run-id: attempt1 run-20261122-211244, attempt2 run-20261122-215412 (build-20261122-215412 Succeeded).

## ПОДТВЕРЖДЁННЫЙ КОРЕНЬ (D-fix3, RESEARCH solver-path)
Дефолт ассета ImplicitType = **Chaos_Implicit_Convex** (GeometryCollectionObject.cpp:186).
CreateImplicitGeometry для Convex строит implicit листа ТОЛЬКО при наличии
`ConvexHullAttribute` (ConvexGroup) + `TransformToConvexIndices`
(**GeometryCollectionPhysicsProxy.cpp:5239-5254**: `if (ConvexGeometry && TransformToConvexIndices)`).
AppendStaticMesh/AppendTransform эти атрибуты НЕ создают (их делает fracture-tool /
UpdateConvexGeometry). Следствие: leaf `Implicits=null` даже при SimulatableParticles=true.
Цепь: leaf Implicits null → `EffectiveParticles[leaf]=false`
(CalculateEffectiveParticles, **GeometryCollectionPhysicsProxy.cpp:3207-3211**: требует
`Implicits[i].IsValid()`) → `FromTransformToParticleIndex[leaf]=INDEX_NONE` (:732) →
CreateNonClusteredParticles (:1170) НЕ создаёт leaf handle → facade-рёбра (:1714-1725)
не грузятся (оба SolverParticleHandles null) → root становится одиночным
BuildNonClusters_Internal (:1607, RigidChildren=0) → clusters=0/unions=0/edges=0 → broken=0.
Root clusterhdl=1 в замере — через workaround `bGeometryCollectionAlwaysGenerateGTCollisionForClusters`
(:87, CalculateClustersToCreateFromChildren :3120), НЕ через leaf particles.
GCFRAG run-215412 (leaf particle=0, root children=0) ТОЧНО соответствует этой цепи.

## МИНИМАЛЬНЫЙ FIX (применён, FractureGC.cpp FractureGCEnsureBreakableCollection шаг 0)
Перед cook: если ImplicitType==Convex И ConvexHullAttribute отсутствует →
`Shape.ImplicitType = Chaos_Implicit_Box`. Box строится из bounding box БЕЗ convex-атрибутов
(**GeometryCollectionPhysicsProxy.cpp:5219-5226**, NewImplicitBox) → leaf Implicits валидны →
EffectiveParticles=true → leaf particles создаются → facade-рёбра грузятся → cluster union →
strain 1000>thr 1.0 + CrumbleCluster ломают → FragmentBound broken>0.
Идемпотентно; cooked-ассет С ConvexHullAttribute не трогаем (остаётся Convex).
Production fix сохранён: cook BuildSimulationData, facade star-connect, классификация,
конфиг после SetRestCollection. TerrainUntouched/FractureThreshold/BrittlenessTemperature не затронуты.
GCFRAG-диагностика расширена: restImpl/dynImpl по каждому трансформу (верификация оркестратором).
FragmentBound assert BrokenCount>0 НЕ ослаблен. Ожидает замера оркестратором (build+tests).

## Что сделано (production fix сохранён, TerrainUntouched green)
FractureGC.cpp FractureGCEnsureBreakableCollection (вызывается из FractureGCSpawnFragments):
1. BuildSimulationData cook-шаг (NeedToInitializeSharedCollisionStructures guard) —
   Simulation-атрибуты Mass/Implicits/Simplicials/SimulatableParticles/Level.
2. FCollectionConnectionGraphFacade::DefineSchema/ResetConnections + Connect звезда
   между siblings (родители с >=2 детьми) — conn=3 на коллекции (4 листа → 3 ребра).
3. Классификация: лист=FST_Rigid+SimulatableParticles=true, родитель=FST_Clustered.
Конфиг EnableClustering/UserDefined/per-piece threshold ПОСЛЕ SetRestCollection
(ApplyAssetDefaults перезаписывает). TerrainUntouched: pump-цикл корректен + read-back ячеек.

## GCFRAG замер (run-20261122-215412, фрагмент 0, pre==post)
```
GCFRAG: EC=1 DM=0 Thr0=1.0 Sim=1 Root=4 NumT=5 clusters=0 unions=0 conn=3
t[0..3] (листья): simtype=1(Rigid) restSim=1 dynSim=1 active=1 dynstate=4 level=1 parent=4 geom=1 particle=0 clusterhdl=0
t[4] (root):      simtype=2(Clustered) restSim=0 dynSim=0 active=1 level=0 parent=-1 geom=0 particle=1 clusterhdl=1
root: children=0 disabled=0 edges=0 broken=0
```

## ДОКАЗАННЫЙ КОРЕНЬ (гипотеза a)
Конфиг доезжает до симуляции (EC=1/DM=0/Thr0=1.0/Sim=1, H3 опровергнута ещё run-203209).
ConnectionGraph facade имеет conn=3 (рёбра созданы fix-ом). НО:
- solver clusters=0, unions=0 — cluster union НЕ создаётся;
- листья particle=0, clusterhdl=0 — solver-частицы листьев НЕ созданы (geom=1 есть,
  SimulatableParticles=true стоит, но particle handle не появляется);
- root clusterhdl=1 есть, но children=0, edges=0 — рёбра facade (conn=3) НЕ загружены
  в ConnectivityEdges solver-кластера, GetChildrenMap()=0.
ВЫВОД: рёбра FCollectionConnectionGraphFacade не пропагируются в solver-структуру кластера;
leaf particles не создаются в InitializeDynamicCollection/BuildNonClusters_Internal
(GeometryCollectionPhysicsProxy.cpp:1170/1601). Корень ГЛУБЖЕ классификации листьев.
gc.MinGCClusterSize CVar — UObject GC (UObjectClusters.cpp:45), НЕ Chaos GC (опровергнуто c).

## НАПРАВЛЕНИЕ RESEARCH-гейта (следующая сессия, не угадывать)
- Почему InitializeBodiesPT (GeometryCollectionPhysicsProxy.cpp:1691-1730) не грузит
  facade-рёбра в ConnectivityEdges при conn=3? Условие загрузки facade vs proximity.
- Почему leaf particle=0 при restSim=1/dynSim=1/SimulatableParticles=true? Какой путь
  создаёт leaf handles (InitializeDynamicCollection :1102, BuildNonClusters_Internal :1170/1601)?
- Возможно нужен иной authoring-шаг (fracture engine cook cluster union, не просто facade),
  или persisted-ассет с baked clustering (transient NewObject не несёт solver-структуру).
- Замерять solver-путь создания частиц, не варьировать strain (1000>thr 1.0 достаточно).

## Гейты
- D1-TerrainUntouched: PASS run-20261122-215412 (pump-цикл + read-back).
- D1-FragmentBound: FAIL broken=0 of 32, RESEARCH-гейт нужен (корень выше).
- FractureThreshold/BrittlenessTemperature: PASS run-20261122-211244.
PLAY1 п.6 (гранит по прицелу на две половины) — НЕ готово (FragmentBound red + D6 не начат).
Временная GCFRAG-диагностика в FractureGCTests.cpp — удалить при закрытии RESEARCH/fix.
