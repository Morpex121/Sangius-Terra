# Скилл: создание Geometry Collection из статик-меша в UE 5.8.4 (automation, transient)

Продукт RESEARCH-подсессии по спеке `Game/docs/specs/2026-11-20/RESEARCH-gc-authoring.md`.
Все факты проверены чтением исходников `C:\Program Files\Epic Games\UE_5.8\Engine` (далее — `Engine`).
Формат ссылки: `путь:строка`. Что не проверено — помечено «не подтверждено».
Бюджет: 10/10 вызовов; неудачных поисков не было (ANTI-LOOP не сработал).

---

## 1. Главный вывод

Надёжный программный C++-путь ЕСТЬ и он повторяет то, что делает сам движок в фабрике:
`NewObject<UGeometryCollection>` + `FGeometryCollectionEngineConversion::AppendStaticMesh`
+ `InitializeMaterials` + `GeometryCollectionAlgo::PrepareForSimulation`.
Всё это — модуль `GeometryCollectionEngine` (Runtime/Experimental), вызывается прямо из
automation-теста в EditorContext, ассет transient, на диск не пишется.
Python-фабрику (`GeometryCollectionFactory.create_asset`) НЕ использовать (см. §5).

Ограничение: конвертация меша требует `WITH_EDITORONLY_DATA` (editor-сборка) — для
EditorContext-фикстуры это выполняется; в чистой runtime-сборке путь не работает (см. §3).

## 2. Проверенные API (факты с доказательными строками)

### Конвертация статик-меша → GC
Заголовок: `Engine/Source/Runtime/Experimental/GeometryCollectionEngine/Public/GeometryCollection/GeometryCollectionEngineConversion.h`
(класс `FGeometryCollectionEngineConversion`, все методы static, `GEOMETRYCOLLECTIONENGINE_API`):

- `AppendStaticMesh(const UStaticMesh*, const TArray<UMaterialInterface*>& Materials, const FTransform&, UGeometryCollection*, bool bReindexMaterials=true, bool bAddInternalMaterials=true, bool bSplitComponents=false, bool bSetInternalFromMaterialIndex=false)` — строки 79–80.
- `AppendStaticMesh(const UStaticMesh*, int32 StartMaterialIndex, const FTransform&, FGeometryCollection*, ...)` — строка 96.
- `AppendStaticMesh(const UStaticMesh*, const UStaticMeshComponent*, const FTransform&, UGeometryCollection*, bool bReindexMaterials=true, ...)` — строки 105–106. Компонент может быть `nullptr`: фабрика движка передаёт null для ассетов из Content Browser (`GeometryCollectionFactory.cpp:122` — `DummyValue(NULL)`, вызов на `:159`).
- `ConvertStaticMeshToGeometryCollection(const TObjectPtr<UStaticMesh>, FManagedArrayCollection& OutCollection, TArray<TObjectPtr<UMaterialInterface>>& OutMaterialInstances, TArray<FGeometryCollectionAutoInstanceMesh>& OutInstancedMeshes, bool bSetInternalFromMaterialIndex=true, bool bSplitComponents=false)` — строка 194 (перегрузки: 193, 195).
- `GetMaxResMeshDescriptionWithNormalsAndTangents(const UStaticMesh*)` — строка 68.

### UObject-обёртка UGeometryCollection
Заголовок: `Engine/Source/Runtime/Experimental/GeometryCollectionEngine/Public/GeometryCollection/GeometryCollectionObject.h`:

- Конструктор `UGeometryCollection(const FObjectInitializer& = FObjectInitializer::Get())` — строка 397. Создаётся обычным `NewObject`, фабрика делает именно так (`GeometryCollectionFactory.cpp:35–38`).
- `TSharedPtr<FGeometryCollection, ESPMode::ThreadSafe> GetGeometryCollection()` — строки 421–422.
- `void ResetFrom(const FManagedArrayCollection&, const TArray<UMaterial*>&, bool bHasInternalMaterials)` — строка 431.
- `void ResetFrom(const FManagedArrayCollection&, const TArray<UMaterialInterface*>&, bool bHasInternalMaterials)` — строка 432.
- `InitializeMaterials(false)` и `GeometryCollectionAlgo::PrepareForSimulation(...)` — вызываются фабрикой в конце создания (`GeometryCollectionFactory.cpp:173–174`, строки приблизительные ±1). Строки объявления этих методов в заголовках — не подтверждено (не grep'ились); имена и порядок вызова доказаны кодом фабрики.

### Компонент и RestCollection
Заголовок: `Engine/Source/Runtime/Experimental/GeometryCollectionEngine/Public/GeometryCollection/GeometryCollectionComponent.h`:

- `void SetRestCollection(const UGeometryCollection* RestCollectionIn, bool bApplyAssetDefaults = true)` — строка 867. Это и есть способ назначить RestCollection.
- Свойство `TObjectPtr<const UGeometryCollection> RestCollection` — строка 958.
- `const UGeometryCollection* GetRestCollection() const` — строка 877; не-const версия — строка 212.
- `FGeometryCollectionEdit EditRestCollection(...)` — строка 879 (для правки коллекции на живом компоненте).

### Разрушение GC в 5.8 (точный метод/сигнатура)
Тот же `GeometryCollectionComponent.h`:

- `void ApplyExternalStrain(int32 ItemIndex, const FVector& Location, float Radius = 0, int32 PropagationDepth = 0, float PropagationFactor = 1, float Strain = 0)` — строка 714. Основной программный способ «сломать» strain-моделью.
- `void CrumbleCluster(int32 ItemIndex)` — строка 733 (раскрошить кластер, индекс из HitResult).
- `void CrumbleActiveClusters()` — строка 740.
- `void ApplyBreakingLinearVelocity(int32 ItemIndex, const FVector& LinearVelocity)` — строка 773; `ApplyBreakingAngularVelocity` — строка 782.
- `ApplyLinearVelocity` / `ApplyAngularVelocity` — строки 790 / 798.
- `ApplyDamage` в публичном заголовке компонента НЕ найден (grep по `ApplyDamage|ApplyExternalStrain|ApplyBreaking|Crumble|...` дал 10 совпадений, ни одного `ApplyDamage`). Считаем отсутствующим в 5.8; альтернативные пути урона через Chaos — не подтверждено.

## 3. Editor-only или runtime?

Реализация: `Engine/Source/Runtime/Experimental/GeometryCollectionEngine/Private/GeometryCollection/GeometryCollectionEngineConversion.cpp`:

- `GetMaxResMeshDescriptionWithNormalsAndTangents` — строка 513; внутри блок `#if WITH_EDITORONLY_DATA` (строки 522–536): берёт `StaticMesh->GetHiResSourceModel()` (527) или `StaticMesh->GetMeshDescription(0)` (531).
- Путь `AppendStaticMesh` для меша лежит в блоке `#if WITH_EDITORONLY_DATA` (строки 621–774, вызов GetMaxRes… на 627).

Вывод: конвертация читает editor-only source-данные меша → работает в editor-сборке
(GameEditor, automation EditorContext), НЕ работает в пакованной runtime-сборке.
Для D1-фикстуры (EditorContext, transient world) пригодно. Transient-ассет без диска:
`NewObject<UGeometryCollection>(GetTransientPackage(), NAME_None, RF_Transient)` —
доказательство возможности `NewObject`-создания: `GeometryCollectionFactory.cpp:37`
(там флаги `RF_Transactional|RF_Public|RF_Standalone`, для теста достаточно `RF_Transient`).

## 4. Минимальный рецепт для D1-теста (псевдокод, реальные имена API)

```cpp
// EditorContext automation, transient world. Куб: /Engine/BasicShapes/Cube.Cube
UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
UGeometryCollection* GC = NewObject<UGeometryCollection>(GetTransientPackage(), NAME_None, RF_Transient);
// null-компонент допустим — так делает фабрика (GeometryCollectionFactory.cpp:159)
FGeometryCollectionEngineConversion::AppendStaticMesh(Cube, nullptr, FTransform::Identity, GC, /*bReindexMaterials=*/false);
GC->InitializeMaterials(false);                                   // как в фабрике, cpp:173
GeometryCollectionAlgo::PrepareForSimulation(GC->GetGeometryCollection().Get()); // cpp:174
// компонент на акторе transient-мира (NewObject + RegisterComponent):
Comp->SetRestCollection(GC);                                      // Component.h:867
// разрушение (после тика физики):
Comp->ApplyExternalStrain(0, HitLocation, 50.f, 1, 1.f, 1.f);     // Component.h:714
// либо: Comp->CrumbleCluster(0);                                // Component.h:733
```

Альтернативный путь (если нужен именно `FManagedArrayCollection`):
`ConvertStaticMeshToGeometryCollection(Cube, Collection, Materials, InstancedMeshes)`
(Conversion.h:194) → `GC->ResetFrom(Collection, Materials, bHasInternalMaterials)`
(GeometryCollectionObject.h:432). Совместимость `TArray<TObjectPtr<UMaterialInterface>>`
с `const TArray<UMaterialInterface*>&` в ResetFrom — не подтверждено (компиляция не
проверялась, запрет спеки); при проблеме использовать основной рецепт через AppendStaticMesh.

Важные оговорки к рецепту:
1. Конвертация даёт ОДИН целый кластер куба. Иерархия разбиения (fracture/clustering)
   этим путём НЕ строится. Поведение `ApplyExternalStrain`/`CrumbleCluster` на
   единственном кластере без дочерних — не подтверждено; для наблюдаемого разрушения
   может понадобиться dataflow-граф фрактуринга или ручная иерархия кластеров.
   Это главный остаточный риск D1 — проверить первым же прогоном.
2. Физика должна тикать в transient-мире фикстуры (Chaos). Детали инициализации
   физики после `SetRestCollection` в automation-мире — не подтверждено.
3. Заголовки для `GeometryCollectionAlgo::PrepareForSimulation` и `InitializeMaterials`
   нужно взять из include-ов фабрики (`GeometryCollectionFactory.cpp`, строки 1–25 не читались) — не подтверждено.

## 5. Почему НЕ использовать GeometryCollectionFactory.create_asset

Файл: `Engine/Plugins/Experimental/GeometryCollectionPlugin/Source/GeometryCollectionEditor/Private/GeometryCollection/GeometryCollectionFactory.cpp`:

- Конструктор (строки 27–33): `bCreateNew = true`, **`bEditAfterNew = true`** (строка 31) — после создания редактор открывает ассет-эдитор (в 5.8 GC это dataflow-эдитор). Вероятный источник зависания в headless/automation-окружении.
- `FactoryCreateNew` (строка 108) зависит от UI-состояния редактора: `GEditor->GetContentBrowserSelections(...)` (строка 116) и `GEditor->GetSelectedActors()` (далее). В automation без выделения создастся пустой GC.
- Сам `StaticFactoryCreateNew` (строки 35–38, публичный static, объявление `GeometryCollectionFactory.h:34`) — чистый `NewObject`, не висит; но навешивает `RF_Public|RF_Standalone|RF_Transactional`. Для transient-теста проще прямой `NewObject` (§4).
- Точный механизм зависания (>120s) по коду НЕ доказан: хвост `FactoryCreateNew` (строки 176–212) не читался, открытие эдитора через `bEditAfterNew` происходит вне этой функции. Факты выше — видимые факторы риска, не доказанная причина. Пометка: частично подтверждено.

Python/dataflow-путь (ноды MakeGeometryCollection, GeometryCollectionLibrary) не
исследовался — бюджет ушёл на подтверждённый C++-путь; не подтверждено.

## 6. Что НЕ найдено / не подтверждено (честный список)

- `ApplyDamage` на `UGeometryCollectionComponent` — не найден в публичном заголовке 5.8.
- Строки объявления `InitializeMaterials` / `GeometryCollectionAlgo::PrepareForSimulation` и их заголовки — не подтверждено (доказано только использование фабрикой).
- Поведение разрушения на единственном кластере без фрактуринга — не подтверждено (риск D1).
- Точная причина зависания Python-фабрики — не подтверждена (только факторы риска, §5).
- Dataflow/Python-альтернативы — не исследованы.
- Совместимость массивов `TObjectPtr`/raw в `ResetFrom` — не подтверждено.
- Инициализация Chaos-физики в transient automation-мире — не подтверждено.

## 7. Дисциплина

- Пути движка в скилле — от `C:\Program Files\Epic Games\UE_5.8\Engine`.
- Перед применением рецепта в коде модуля — сверить строки с текущей 5.8.4 (скилл написан 2026-11-20 по исходникам этой установки).
- Код модуля этой подсессией НЕ менялся, сборок/тестов/коммитов НЕ было (запрет спеки).
