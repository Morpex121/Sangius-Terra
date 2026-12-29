# Визуал всех 4402 материалов — дизайн (research 2026-11-24, владелец «Поехали»)

Data-driven визуал (канон §5: физика+визуал из данных). Усилие СРЕДНЕЕ. v1 БЕЗ изменения схемы.

## A. Архитектура
- 2 master-материала (editor/headless authoring):
  - `M_ST_Master` (opaque): BaseColor/Normal/ORM текстуры, параметры Tint/Metallic/Roughness/
    NormalStrength/UVScale/EmissiveColor/EmissiveStrength. ОБЯЗАН exposing Tint (обугливание).
  - `M_ST_Glass` (translucent): Liquid/Crystal/Gem/Ceramic/Alchemical (~1200 профилей).
- На каждый UMaterialData -> `UMaterialInstanceConstant` `MI_ST_<Id>` (4402, parent по категории).
- Генерация: второй проход в `Source/Game/Data/generate_material_assets.py` (UE Python,
  MaterialInstanceConstantFactory), тот же id-индекс/chunk-50 что DataAsset-сид.
  (material_pipeline.py только CSV-валидация, ассеты НЕ создаёт.)
- Runtime-резолвер: кэш TMap<FName,UMaterialInterface*> (subsystem или метод UMaterialData).
  PlayRoomMeshProp заменяет хардкод MaterialPath на визуал из Data.
- Накал/обугливание: MID ПОВЕРХ профильного MI (CreateDynamicMaterialInstance), НЕ поверх
  BasicShapeMaterial — текстура сохранится. Debris наследует slot 0 (SetDebrisAppearance).

## Derive из реальных полей (факты кода)
- Metallic = PhysicalType==Metal или category Metal/Alloy/MagicAlloy (флага metallic нет;
  fallback ElectricalConductivity). UMaterialData: Category:35, PhysicalType:38.
- Roughness = 0.35 + Porosity*0.6 (clamp; Crystal/Gem ~0.1). Porosity:102.
- BaseColor = палитра категории + детерминированный hash(id)->HSV-джиттер; руды tint по
  Gangue(:180)/доминирующей Affinity(:144) (цвета школ: RuneTokenTrace.cpp:14).
- Emissive: база 0; MagicOre/MagicAlloy слабое свечение цвета школы × MagicalConductivity;
  накал runtime через EmissiveStrength (blackbody 800->1800K уже реализован).
- Normal/текстуры из категорийного сета, UVScale-джиттер от hash.
- FMaterialProfile (MaterialProfile.h:26-132) только физика: Porosity:76, Temperature_K:61,
  Phase:63, SolidFraction:68, OxidationLevel:106, ElectricalConductivity:69, MagicalConductivity:103.
  Цвета/mohs/emissivity в профиле НЕТ. mohs в CSV но ImportFromRow не читает. v1 без схемы.

## B. Маппинг 19 категорий -> ~8 семейств (~40 сетов -> 4402 уникальных)
- Metal/Alloy/MagicAlloy (600) -> MM_MetallMat (10 сетов, В CONTENT).
- Ore/MagicOre (400) -> MM_Rocks + metallic-tint.
- Rock (200) -> Rock_Collection_04 (MM_Rocks 7 сетов ORM) / FreePack-RocksStylized.
- Wood (1000) -> M_MasterBase bark (Materials_TreeBark 9 MI, В CONTENT).
- Soil (200) -> StylizedSurface_Lite (7 MI) / Twinmotion ground (ждёт владельца).
- Fiber/Cloth (400) -> StylizedSurface / Twinmotion fabric.
- Liquid (200) -> M_Lake-семейство / translucent (M_Lake_Cheaper LOD).
- Crystal/Gem/Ceramic (600) -> M_ST_Glass.
- Food/Flora/Creature (600) -> органика (bark/rock normal + палитра).
- Alchemical (200) -> glass + emissive. Other (2) -> fallback.
- Вариации: hash(id) выбирает сет семейства + tint/roughness/UV.
- CSV: 4402 строки, Wood 1000, 17 категорий×200, Other 2.

## C0. Twinmotion — ОСНОВНОЙ источник (1522 PBR-поверхности, владелец «из натащенного взять»)
Content/TwinmotionMaterials/Materials: Metal 76, Wood 19+Parquet 75, Stones 13+Concrete 62+
Brick 119+Marble 162, Ground 306, Fabric 45+Leather 36, Glass 18, Tiles 128, Emissive 17, Plastic 43.
Маппинг категория -> ПУЛ Twinmotion (hash(id) выбирает конкретную поверхность, не generic):
Metal/Alloy->Metal(76); Wood->Wood+Parquet+TreeBark; Rock/Stone/Ore->Stones+Concrete+Brick+Marble+
Rock_Collection; Soil->Ground(306); Fiber/Cloth->Fabric+Leather; Crystal/Gem/Ceramic->Glass+Tiles;
MagicOre->Emissive. Даёт каждому из 4402 свою поверхность (богатое разнообразие). Наши паки — дополнение.

## C. Паки в Content (факты)
MetalMat (MM_MetallMat 10 MI), LavaMat (MM_LavaMat+Emissive 10 MI 32 текстуры),
Materials_TreeBark (M_MasterBase 9 MI), Rock_Collection_04 (MM_Rocks 7), StylizedSurface_Lite (7 MI),
WaterMaterials (M_Lake/M_Lake_Cheaper). Twinmotion Materials Pack ещё НЕ импортирован (владелец добавляет).

## Риски
1. 4402 MIC память/диск малы (текстуры общие, ~КБ/инстанс), shader-permutations 2-3 мастера не 4402.
2. Translucent-сортировка ~1200 жидкостей/кристаллов — perf на 2км, нужен M_Lake_Cheaper LOD.
3. ReimportNoFieldLossTest/ReimportParity краснеют при изменении схемы — v1 БЕЗ схемы.
4. Unity-blob: новые хелперы с префиксом файла.
5. Twinmotion ждать владельца; Soil/Fiber/Cloth до него -> StylizedSurface.

## Приёмка
Парити-тест «все 4402 имеют не-default визуал». Резолвер+wiring PlayRoomGameMode/presentation.
Накал MID поверх MI (текстура сохранена). Evidence run-id. Приёмка владелец.

## E. CC0 bulk-import (ambientCG/Poly Haven) — фаза 2, feasible
ZIP->headless UE Python import_asset_tasks (текстуры), ORM-паковка, +10-20 сетов/семейство.
Лицензия CC0 чистая. Не блокирует v1.