# Скилл: иерархия кластеров Geometry Collection в UE 5.8.4 (программно, transient)

Продукт RESEARCH-подсессии по спеке `Game/docs/specs/2026-11-20/RESEARCH-gc-hierarchy.md`.
Продолжение скилла `ue-gc-authoring-58.md` (базовый transient-путь создания GC).
Все факты проверены чтением исходников `C:\Program Files\Epic Games\UE_5.8\Engine` (далее — `Engine`).
Формат ссылки: `путь:строка`. Что не проверено — помечено «не подтверждено».
Бюджет: 10/10 вызовов. Два неудачных поиска зафиксированы в §6 (ANTI-LOOP не сработал:
каждый поиск делался один раз, повторов не было).

---

## 1. Главный вывод

Иерархию кластеров, пригодную для `ApplyExternalStrain`/`CrumbleCluster`, можно построить
программно ТРЕМЯ путями (все — C++, без диска):

- **A. Фрактуринг (рекомендуется):** `FFractureEngineFracturing::VoronoiFracture` /
  `PlaneCutter` / `SliceCutter` / `BrickCutter` — статические методы модуля **FractureEngine**
  плагина Fracture, работают прямо на `FManagedArrayCollection&` (т.е. на
  `GC->GetGeometryCollection()`), принимают готовый массив сайтов/плоскостей.
  Это НЕ editor-toolkit: классы без editor-only ограждений в заголовках (§4).
- **B. Ручная сборка из дочерних GC:** `UGeometryCollection::AppendGeometry(const UGeometryCollection&, ...)`
  (`GeometryCollectionObject.h:434`) / `FGeometryCollection::AppendGeometry(...)`
  (`GeometryCollection.h:182`) — добавляет другую коллекцию с корневым трансформом.
  Создаёт ли каждый вызов отдельную кластер-группу — **не подтверждено** (реализация не читалась).
- **C. Полностью ручная иерархия:** `FGeometryCollection::NewGeometryCollection` с массивами
  `Level`/`Parent`/`Children`/`SimulationType` (`GeometryCollection.h:163–172`) — полный контроль,
  но все массивы строятся вручную.

`AppendStaticMesh` параметра parent index НЕ имеет (§2) — иерархию он сам не строит.

## 2. AppendStaticMesh — полные сигнатуры (проверено первым RESEARCH)

Заголовок: `Engine/Source/Runtime/Experimental/GeometryCollectionEngine/Public/GeometryCollection/GeometryCollectionEngineConversion.h`
(класс `FGeometryCollectionEngineConversion`, все методы static):

- `AppendStaticMesh(const UStaticMesh*, const TArray<UMaterialInterface*>& Materials, const FTransform&, UGeometryCollection*, bool bReindexMaterials=true, bool bAddInternalMaterials=true, bool bSplitComponents=false, bool bSetInternalFromMaterialIndex=false)` — строки 79–80.
- `AppendStaticMesh(const UStaticMesh*, int32 StartMaterialIndex, const FTransform&, FGeometryCollection*, ...)` — строка 96.
- `AppendStaticMesh(const UStaticMesh*, const UStaticMeshComponent*, const FTransform&, UGeometryCollection*, bool bReindexMaterials=true, ...)` — строки 105–106 (компонент может быть nullptr).

Ответы на вопросы спеки:
- **parent index — НЕТ** ни в одной перегрузке; есть только `FTransform` (позиция куска).
- **несколько вызовов** аппендят геометрию в одну коллекцию; создаёт ли каждый вызов
  отдельный кластер/группу верхнего уровня — **не подтверждено** (реализация
  `GeometryCollectionEngineConversion.cpp` в этой подсессии не читалась; первый RESEARCH
  установил лишь «один целый кластер» для одиночного вызова).
- Требует `WITH_EDITORONLY_DATA` (editor-сборка) — доказано первым скиллом, §3.

## 3. Ручная иерархия: Append-подобные API (проверено grep + чтением)

### FGeometryCollection (Chaos)
Заголовок: `Engine/Source/Runtime/Experimental/Chaos/Public/GeometryCollection/GeometryCollection.h`:

- `CHAOS_API void AppendCollection(const FGeometryCollection& InCollection)` — строка 177
  (комментарий «Append a FGeometryCollection to a FGeometryCollection», 174–176).
- `CHAOS_API int32 AppendGeometry(const FGeometryCollection& GeometryCollection, int32 MaterialIDOffset = 0, bool ReindexAllMaterials = true, const FTransform& TransformRoot = FTransform::Identity)` — строка 182
  (комментарий «Append a single geometric object», 179–181). Возвращает int32 (индекс — семантика не подтверждена).
- `CHAOS_API bool AppendEmbeddedInstance(int32 InExemplarIndex, int32 InParentIndex, const FTransform& InTransform = FTransform::Identity)` — строка 187
  (единственный Append с явным `InParentIndex`, но для embedded-инстансов exemplar-механики;
  пригодность для обычной иерархии кубов — не подтверждена).
- `static CHAOS_API FGeometryCollection* NewGeometryCollection(const TArray<float>& RawVertexArray, const TArray<int32>& RawIndicesArray, bool ReverseVertexOrder = true, FGeometryCollectionDefaults InDefaults = ...)` — строка 156; `Init(...)` — 157.
- `static CHAOS_API FGeometryCollection* NewGeometryCollection(RawVertexArray, RawIndicesArray, RawBoneMapArray, const TArray<FTransform>& RawTransformArray, const TManagedArray<int32>& RawLevelArray, const TManagedArray<int32>& RawParentArray, const TManagedArray<TSet<int32>>& RawChildrenArray, const TManagedArray<int32>& RawSimulationTypeArray, const TManagedArray<int32>& RawStatusFlagsArray, FGeometryCollectionDefaults)` — строки 163–172.
  Это явный конструктор иерархии: уровни, родители, дети, типы симуляции задаются массивами.
- Полезные константы/enum там же: `GeometryGroup`/`BreakingGroup`/`MaterialGroup` — 101–103;
  `ESimulationTypes { FST_None=0, FST_Rigid=1, FST_Clustered=2 }` — 130–137;
  `FS_RemoveOnFracture = 0x00000004` — 145.

### UGeometryCollection (UObject-обёртка)
Заголовок: `Engine/Source/Runtime/Experimental/GeometryCollectionEngine/Public/GeometryCollection/GeometryCollectionObject.h`:

- `GEOMETRYCOLLECTIONENGINE_API int32 AppendGeometry(const UGeometryCollection& Element, bool ReindexAllMaterials = false, const FTransform& TransformRoot = FTransform::Identity)` — строка 434.
  Удобно для рецепта B: корневой GC + N дочерних GC-кубов, каждый со своим смещением.

### FTransformCollection
Заголовок: `Engine/Source/Runtime/Experimental/Chaos/Public/GeometryCollection/TransformCollection.h`:

- `CHAOS_API int32 AppendTransform(const FTransformCollection& GeometryCollection, const FTransform& TransformRoot = FTransform::Identity)` — строка 92 (комментарий с 88).
  Аппенд группы трансформов другой коллекции; создание родительского узла — не подтверждено.

**Вывод по вопросу 2 спеки:** 2-уровневую иерархию «корень + N дочерних кубов» собрать
можно через `AppendGeometry` (B) или через raw-конструктор с Parent/Children (C).
Гарантия «каждый AppendGeometry = отдельный кластер» по заголовкам НЕ доказана —
проверять первым же прогоном (число элементов в Transform-группе и Level/Parent массивы).

## 4. C++-API фрактуринга и кластеризации (модуль FractureEngine)

Путь: `Engine/Plugins/Experimental/Fracture/Source/FractureEngine/Public/`.
Glob всех Public-заголовков плагина Fracture дал ровно 10 файлов, ВСЕ в модуле
**FractureEngine** (FractureEditor-модуля в плагине нет). Макрос экспорта:
`#define UE_API FRACTUREENGINE_API` (`FractureEngineFracturing.h:11`).

### FFractureEngineFracturing — воронный/плоский/кирпичный фрактуринг
Заголовок `FractureEngineFracturing.h`, класс — строка 85. Все методы static:

- `int32 VoronoiFracture(FManagedArrayCollection& InOutCollection, FDataflowTransformSelection InTransformSelection, TArray<FVector> InSites, const FTransform& InTransform, int32 InRandomSeed, float InChanceToFracture, FIslandSplitSettings IslandSplitSettings, float InGrout, float InAmplitude, float InFrequency, float InPersistence, float InLacunarity, int32 InOctaveNumber, float InPointSpacing, bool InAddSamplesForCollision, float InCollisionSampleSpacing)` — строки 95–110.
  Сайты передаются готовым массивом — `UVoronoiDiagram` не нужен.
- `int32 PlaneCutter(FManagedArrayCollection&, FDataflowTransformSelection, const FBox& InBoundingBox, const FTransform&, int32 InNumPlanes, int32 InRandomSeed, float InChanceToFracture, FIslandSplitSettings, float InGrout, float InAmplitude, float InFrequency, float InPersistence, float InLacunarity, int32 InOctaveNumber, float InPointSpacing, bool InAddSamplesForCollision, float InCollisionSampleSpacing, TConstArrayView<FTransform> InCutPlaneTransforms = {})` — строки 118–135.
- `int32 SliceCutter(FManagedArrayCollection&, FDataflowTransformSelection, const FBox&, int32 InSlicesX, int32 InSlicesY, int32 InSlicesZ, float InSliceAngleVariation, float InSliceOffsetVariation, int32 InRandomSeed, float InChanceToFracture, FIslandSplitSettings, ...noise..., bool InAddSamplesForCollision, float InCollisionSampleSpacing)` — строки 146–165.
  `SliceCutter` с `InSlicesX/Y/Z >= 2` даёт регулярную сетку кусков — самый предсказуемый
  вариант для теста (>=4 куска тривиально: 2x2x1).
- `int32 BrickCutter(...)` — строки 179–198; `int32 MeshCutter(...)` — 216;
  `int32 MeshArrayCutter(...)` — 225; `int32 UniformFracture(...)` — 235 (полная сигнатура
  не читалась — не подтверждено; принимает настройки, см. `FUniformFractureSettings`).
- Генераторы трансформов резки: `GenerateSliceTransforms` — 112 и 137;
  `GenerateBrickTransforms` — 171; `GenerateMeshTransforms` — 200.
- `struct FUniformFractureSettings` — строки 50–66: `MinVoronoiSites`, `MaxVoronoiSites`,
  `InternalMaterialID`, `RandomSeed`, `ChanceToFracture`, `GroupFracture`, `SplitIslands`,
  `Grout`, `NoiseSettings`, `AddSamplesForCollision`, `CollisionSampleSpacing`.
- `void GenerateExplodedViewAttribute(...)` — 88–93 (атрибут «разнесённого вида», для теста не нужен).

### FFractureEngineClustering — кластеризация кусков в иерархию
Заголовок `FractureEngineClustering.h`, класс — строка 87:

- `static void AutoCluster(FGeometryCollection&, ...)` — строки 91 и 108 (две перегрузки;
  полные параметры не читались — не подтверждено).
- `static void ConvexityBasedCluster(FGeometryCollection&, ...)` — 126.
- `static TArray<FVector> GenerateGridSites(...)` — 133 и 140 (генерация сайтов решёткой —
  удобно для VoronoiFracture; параметры не подтверждены).
- `static bool ClusterSelected(...)` — 150; `static bool MergeSelectedClusters(...)` — 157;
  `static bool ClusterMagnet(...)` — 163.
- `static FBox GenerateBounds(const FGeometryCollection*, int32 TransformIndex)` — 50.

### FFractureEngineSelection — построение FDataflowTransformSelection
Заголовок `FractureEngineSelection.h`, класс — строка 14. Ключевые (все static, есть
перегрузки и под `TArray<int32>&`, и под `FDataflowTransformSelection&`):

- `GetRootBones(const FManagedArrayCollection&, FDataflowTransformSelection&)` — 18 (TArray-версия — 17).
- `SelectChildren` — 23–24; `SelectLevel` — 29–30; `SelectLeaf` — 35–36; `SelectCluster` — 38–39;
  `SelectParent` — 20–21; `SelectSiblings` — 26–27.
- `IsSelectionValid(const FManagedArrayCollection&, const TArray<int32>&, const FName ItemGroup)` — 51.

Тип `FDataflowTransformSelection` приходит из `#include "Dataflow/DataflowSelection.h"`
(`FractureEngineFracturing.h:7`). Конструирование «выделить всё» напрямую — не подтверждено;
рабочий кандидат — `GetRootBones` (корневые трансформы = весь куб до фрактуринга).

### FFractureEngineUtility — вспомогательное
Заголовок `FractureEngineUtility.h`, класс — 51: `ValidateGeometryCollection` — 94;
`SplitIslands` — 99; `FixTinyGeo` — 69; `RecomputeNormalsInGeometryCollection` — 83;
`ConvertBoxToVertexAndTriangleData(const FBox&, TArray<FVector3f>&, TArray<FIntVector>&)` — 57
(куб можно построить и без static-меша, полностью procedural).

### Editor-only или runtime?
- Модуль называется **FractureEngine** (не FractureEditor); в прочитанных заголовках нет
  `#if WITH_EDITORONLY_DATA`-ограждений вокруг сигнатур. Это тот же API, который используют
  dataflow-ноды фрактуринга. **Частично подтверждено**: Type модуля в `.uplugin`/`.Build.cs`
  не читался (бюджет). Для EditorContext-automation пригодность сомнений не вызывает;
  для чистой runtime-сборки — не подтверждено.
- Сам фрактуринг работает на `FManagedArrayCollection` и НЕ требует editor-only source-данных
  меша (в отличие от `AppendStaticMesh`, которому нужен editor-меш на входе).

## 5. Минимальный рецепт (псевдокод, реальные имена API)

Вариант A — фрактуринг (>=2 уровня, >=4 куска), поверх базового рецепта первого скилла:

```cpp
// 1. Куб → GC (проверено первым скиллом, §4): AppendStaticMesh + InitializeMaterials(false)
FGeometryCollection* Coll = GC->GetGeometryCollection().Get();      // Object.h:421-422
// 2. Выделить корневые трансформы (весь куб)
FDataflowTransformSelection Sel;
FFractureEngineSelection::GetRootBones(*Coll, Sel);                 // Selection.h:18
// 3. Voronoi: 8 сайтов внутри куба → >=8 кусков уровня 1 (или SliceCutter 2x2x2)
TArray<FVector> Sites = /* 8 точек внутри bounds куба, напр. GenerateGridSites, Clustering.h:133 */;
FFractureEngineFracturing::VoronoiFracture(*Coll, Sel, Sites, FTransform::Identity,
    /*Seed*/0, /*ChanceToFracture*/1.f, FIslandSplitSettings{},
    /*Grout*/0, /*Amp*/0, /*Freq*/0, /*Pers*/0, /*Lac*/0, /*Oct*/0, /*PointSpacing*/0,
    /*bAddSamplesForCollision*/false, /*CollisionSampleSpacing*/0); // Fracturing.h:95
// 4. (опц.) второй уровень: SelectChildren/SelectLevel → повторный VoronoiFracture
// 5. Подготовка и компонент (первый скилл):
GeometryCollectionAlgo::PrepareForSimulation(Coll);                 // Algo.h:173
Comp->SetRestCollection(GC);                                        // Component.h:867
// 6. Разрушение после тика физики:
Comp->ApplyExternalStrain(0, HitLoc, 50.f, 1, 1.f, 1.f);            // Component.h:714
// или Comp->CrumbleCluster(0);                                     // Component.h:733
```

Вариант B — ручная иерархия без фрактуринга (если фрактуринг не заработает в transient):

```cpp
UGeometryCollection* Root = NewObject<UGeometryCollection>(GetTransientPackage(), NAME_None, RF_Transient);
for (int32 i = 0; i < N; ++i) {                                     // N >= 4
    UGeometryCollection* Child = NewObject<UGeometryCollection>(...);
    FGeometryCollectionEngineConversion::AppendStaticMesh(Cube, nullptr, FTransform::Identity, Child, false);
    Root->AppendGeometry(*Child, /*ReindexAllMaterials*/false, FTransform(Offset_i)); // Object.h:434
}
Root->InitializeMaterials(false);
GeometryCollectionAlgo::PrepareForSimulation(Root->GetGeometryCollection().Get());
// далее компонент + разрушение как в варианте A
```

Вариант C — raw-иерархия: `FGeometryCollection::NewGeometryCollection` с явными
Level/Parent/Children/SimulationType массивами (`GeometryCollection.h:163–172`);
геометрию куба можно взять из `FFractureEngineUtility::ConvertBoxToVertexAndTriangleData`
(`FractureEngineUtility.h:57`). Полный контроль, но заметно больше кода.

Оговорки к рецептам (все — не подтверждено, проверять прогоном):
1. Создаёт ли `VoronoiFracture` дочерний уровень под выбранным трансформом (иерархия >=2) —
   реализация не читалась; это стандартное поведение fracture-нод, но доказательства строкой нет.
2. Значения noise-параметров (0 = без шума?) и дефолты `FIslandSplitSettings` — не подтверждены
   (определения структур не читались).
3. Создаёт ли `AppendGeometry` отдельную кластер-группу на каждый вызов — не подтверждено.
4. Индексация `ApplyExternalStrain(ItemIndex, ...)` после фрактуринга (какой индекс — корень,
   какой — кусок) — не подтверждена; смотреть Transform-группу коллекции.
5. Инициализация Chaos-физики в transient automation-мире — не подтверждена (наследие D1).

## 6. Что НЕ найдено / не подтверждено (честный список, включая неудачные поиски)

Неудачные поиски (по одной попытке каждый, повторов не было — ANTI-LOOP не нарушен):
1. Grep `class (FRACTUREEDITOR_API|PLANARCUT_API|GEOMETRYCOLLECTIONEDITOR_API|FRACTURE_API|GEOMETRYCOLLECTIONENGINE_API) \w+`
   по всем `Plugins/Experimental/**/*.h` → 1 совпадение, не относящееся к делу:
   `FGeometryCollectionSelectionCommands` (`GeometryCollectionPlugin/.../GeometryCollectionSelectionCommands.h:9`).
   Вывод: `FFractureEditorModeToolkit`, `UVoronoiDiagram`, `GeometryCollectionEditorLibrary`
   в публичных заголовках с такими export-макросами НЕ найдены. FractureEditor-модуля в
   плагине Fracture нет (glob Public-заголовков: только FractureEngine, 10 файлов).
   Существование этих классов в 5.8 под другими именами/макросами — не подтверждено.
2. Glob `Source/**/Public/**/*.h` в `Plugins/Experimental/PlanarCut` → 0 файлов.
   Плагина PlanarCut по этому пути НЕТ. При этом `#include "PlanarCut.h"` присутствует
   (`FractureEngineFracturing.h:6`) — модуль существует в другом месте (вероятно
   `Source/Runtime/Experimental/PlanarCut`) — локация не подтверждена (бюджет исчерпан).

Не подтверждено (не читалось/не доказано):
- Семантика нескольких вызовов `AppendStaticMesh` (отдельные кластеры?) — реализация не читалась.
- `AppendGeometry`/`AppendCollection`/`AppendTransform`: создание родительской группы — реализации не читались.
- Полные параметры `AutoCluster`/`ConvexityBasedCluster`/`ClusterSelected`/`GenerateGridSites`
  (первые строки объявлений есть, хвосты не читались).
- Полная сигнатура `UniformFracture` (`FractureEngineFracturing.h:235`).
- Определения `FIslandSplitSettings`, `FNoiseSettings` — не найдены/не читались.
- Конструирование `FDataflowTransformSelection` «выделить всё» напрямую.
- Type модуля FractureEngine в `.uplugin` (Runtime vs Editor) — не читался.
- Построение иерархии уровней внутри `VoronoiFracture` — реализация не читалась.
- Поведение `ApplyExternalStrain`/`CrumbleCluster` на построенной иерархии — прогонов не было (запрет спеки).
- Возвращаемое значение int32 у fracture-методов (число кусков? индекс?) — не подтверждено.

## 7. Дисциплина

- Пути движка — от `C:\Program Files\Epic Games\UE_5.8\Engine`; строки проверены по этой
  установке 5.8.4 на 2026-11-20. Перед применением сверять с текущими исходниками.
- Код модуля этой подсессией НЕ менялся; сборок, тестов, коммитов, запусков редактора и
  вызовов Monolith НЕ было (запрет спеки).
- Следующий шаг для D1: вариант A рецепта (§5) первым же прогоном; если иерархия не
  наблюдается — вариант B, затем C. Проверять число уровней/кусков по Transform-группе
  коллекции до и после фрактуринга.
