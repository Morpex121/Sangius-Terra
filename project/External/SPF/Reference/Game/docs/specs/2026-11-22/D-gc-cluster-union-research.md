# Спека D-research: замер cluster union / ConnectionGraph (C++ диагностик)

Продукт гейта замера через Monolith (2026-11-23 ~18:08): мост жив, редактор самозапущен
(LOG-39, ~46 с до готовности), persisted GC создан в /Game/Dev/GCDiag/ и удалён после замера.
ОГРАНИЧЕНИЕ МОСТА: Python API GeometryCollection НЕ exposes cluster union / ConnectionGraph /
NumClusters. Доступны только: damage_model (asset default = Chaos_Damage_Model_UserDefined=0),
geometry_source (массив источников), root_proxy_data (mesh_transforms/proxy_meshes).
FClusterUnionManager / ConnectionGraph — внутренний C++, не UPROPERTY → через мост не читать.
Следовательно H1/H2/H3 НЕ разведены мостом; нужен C++ RESEARCH-диагностик (этот спек), не fix.

## Гипотезы (развести, не подтверждать одну)
H1 transient Collection не сериализует clustering-атрибуты → union не создаётся.
H2 GC одноуровневый (root без детей, 0 рёбер ConnectionGraph) → union не создаётся по определению.
H3 конфиг не доезжает до симуляции (DamageThreshold/Level рассогласованы).

## C++ диагностик (временный тест, удалить после замера; ANTI-LOOP strain не варьировать)
1. Построить ДВЕ инстанции с идентичным конфигом (EnableClustering=true,
   DamageModel=UserDefined, SetDamageThreshold([1.0]×N), Level root=0/leaves=1,
   SimulationType root=Clustered/leaves=Rigid, PrepareForSimulation):
   (а) persisted GC-ассет (сохранить+перезагрузить), (б) transient NewObject.
2. ДО нагрузки залогировать: NumTransforms, распределение Level, число Parent-рёбер,
   NumClusters и число рёбер ConnectionGraph ПОСЛЕ PrepareForSimulation (C++ доступ к
   FClusterUnionManager / GeometryCollection->GetAttribute groups).
3. Если NumClusters<=1 || рёбер 0 → H2 подтверждена, strain НЕ гонять, сразу вывод.
4. Иначе ОДНО ApplyExternalStrain(root,1000)+CrumbleCluster → IsRootBroken (без серий).
5. Сравнить persisted vs transient: если union есть в persisted но нет в transient → H1;
   если конфиг в симуляции отличается от заданного → H3.

## Известное из кода (read-only)
- Вариант C (FractureGCTests.cpp:151) имеет 2 уровня (root+4 leaves, ParentTransforms),
  т.е. H2 «root без детей» для варианта C маловероятна; но ConnectionGraph (clustering edges)
  строится по близости геометрии при PrepareForSimulation, не из Parent — замерить отдельно.
- FractureGCSpawnFragments (FractureGC.cpp:45-73) НЕ задаёт DamageModel/EnableClustering/
  DamageThreshold → долг fix-гейта: добавить их + устранение корня по подтверждённой H.

## Fix-гейт (после замера, отдельное решение владельца)
Добавить в FractureGCSpawnFragments EnableClustering=true, DamageModel=UserDefined,
SetDamageThreshold(per-piece); устранить корень (H1/H2/H3). Гейт FragmentBound (cap=32 на
РЕАЛЬНЫХ обломках) + D6 разрез по прицелу. PLAY1 п.6.