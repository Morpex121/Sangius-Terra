# WGS-TERRALAB-READONLY-ADAPTER-1 — MAPPING MATRIX

Основной план: `tools/wgs/golden/mixed_lab.plan.json`
(`canonical_hash = f2aa4dc763abda75d7279d05673feca17a0ee148e60ed2a13d1ca8d06144224d`,
15 features). Реализация: `tools/wgs/wgs_ref/terralab_projection.py`.
Статусы: **MAPPED** — реальные поля TerraLab-типа заполнены однозначно;
**DESCRIPTOR_ONLY** — только часть полей реального типа/дескриптора,
остальное явно помечено как unmapped; **UNSUPPORTED** — в TerraLab нет
честного типа/структуры, feature сохранён только как reference descriptor с
диагностикой (fail-closed для интеграционного PASS).

## 1. Features mixed_lab

| Тип feature (кол-во в mixed_lab) | Входные данные плана | Целевой реальный тип/структура TerraLab | Статус | Единицы / точность | Ограничения и явная диагностика |
|---|---|---|---|---|---|
| `surface` (1) | `region.bounds_mm`, `region.elevation_profile{kind:"flat",base_z_mm}`, `shape` box, `position_mm` | Нет регионального descriptor-типа: `StTerrain::FChunkParams` задаёт только chunk grid/Cells/CellSize/Amplitude/Coord, `FZoneHeightCtx`/`FHeightRule` — глобальные зоны CSV | **UNSUPPORTED** | bounds/profile/base_z → exact cm/m decimal strings (1/3 знака); chunk coord = floor_div(mm,32000) | `NO_NATIVE_REGION_DESCRIPTOR`; полные bounds/profile/chunk_coord_bounds сохранены в `reference_descriptor`; ничего не Apply |
| `terrain_step` (1) | `position_mm`, `shape` box (`size_mm`), `params.height_delta_mm` | Нет локального per-object terrain step в `FHeightRule`/`StTerrainZoneHeight`; `StTerrain::FChunkParams.AmplitudeCm` не эквивалент | **UNSUPPORTED** | `size_mm→size_cm`, `height_delta_mm→height_delta_cm` exact string; box min/max cm/m | `NO_NATIVE_TERRAIN_STEP_DESCRIPTOR`; reference descriptor сохраняет точные box/step |
| `water_body` (1) | `position_mm`, `shape` disc (`center`,`radius_mm`), `params{radius_mm,depth_mm,initial_temp_k}`, `material_ref Water`, `region` flat `base_z_mm` | **`StTerrain::FWaterVolumeDescriptor {FBox2D BoundsCm; float SurfaceZCm}`** (`StTerrainChunk.h:52-55`, `BuildWaterDescriptors`) | **DESCRIPTOR_ONLY** | disc bbox → `BoundsCm.min/max` exact cm strings (`250.0..550.0`), `SurfaceZCm` = flat base_z cm (`0.0`); radius/depth/center cm/m | `WATER_DESCRIPTOR_ONLY_BBOX`: disc аппроксимируется axis-aligned bbox (точный disc сохранён в `shape_cm`); `depth_mm`, `initial_temp_k`, `material_ref` не входят в `FWaterVolumeDescriptor`; **SPH/REST body не создаётся**; `FWaterBody`/`WaterSph::FVolume` не формируются |
| `platform` (2) | `position_mm`, `shape` box (`size_mm`), `material_ref Granite`, optional `asset_ref placeholder` | Нет фиксированного object-дескриптора; `FScatterInstance` — только визуальный scatter (PosM/Yaw/Scale/RuleIndex/ZoneIndex, без материала/формы/коллизии); `UMaterialData` — материал, не объект | **UNSUPPORTED** | pos/shape → exact cm/m strings; material → material projection; asset placeholder явно | `NO_NATIVE_FIXED_OBJECT_DESCRIPTOR`; `ASSET_PLACEHOLDERS_UNRESOLVED` (не разрешается, физические свойства не берутся из asset); reference descriptor сохраняет всё |
| `experiment_station` (1) | `position_mm`, `shape` disc (`radius_mm`), `params{radius_mm,max_temp_k}`, `material_ref Basalt` | Нет фиксированного station-дескриптора в TerraLab | **UNSUPPORTED** | radius/pos cm/m exact; `max_temp_k` K, `initial_temp_k` K | `NO_NATIVE_FIXED_OBJECT_DESCRIPTOR`; reference descriptor сохраняет disc/params/material |
| `resource_object` (7) | `position_mm`, `shape` box/disc (`size_mm`/`radius_mm`), `material_ref Copper/Quartz`, provenance rule (`rule_id`,`seed_key`) | Нет фиксированного resource-object дескриптора; `FScatterInstance` не эквивалентен (не несёт материал/форму/начальные параметры) | **UNSUPPORTED** | pos/shape cm/m exact; material properties exact raw decimal strings | `NO_NATIVE_FIXED_OBJECT_DESCRIPTOR`; ID/provenance/material/rule seed_key сохранены 1:1 |
| `obstacle` (1) | `position_mm`, `shape` disc (`radius_mm`), `params{radius_mm}`, `material_ref Basalt` | Нет obstacle/collision-дескриптора в TerraLab вне chunk collision/LOD; `FScatterInstance` не подходит | **UNSUPPORTED** | pos/radius cm/m exact | `NO_NATIVE_FIXED_OBJECT_DESCRIPTOR`; эффект на маршрут сохранён в route waypoints/clearance; reference descriptor сохраняет всё |
| `route` (1) | `shape` route (`bounds_mm`, `waypoints_mm` 24 точки), `params{from_anchor,to_anchor,width_mm,clearance_mm,cell_size_mm,manhattan_length_mm}` | Нет route/path структуры в TerraLab | **UNSUPPORTED** | `waypoints_cm/m`, `bounds_cm/m`, `width_cm`, `clearance_cm`, `cell_size_cm`, `manhattan_length_cm` — все exact strings; 24 waypoints | `NO_NATIVE_ROUTE_DESCRIPTOR`; геометрия не теряется; obstacle/exclusion effects только через уже вычисленные waypoints/clearance |

Итог mixed_lab: `feature_count=15`, `DESCRIPTOR_ONLY=1`, `UNSUPPORTED=14`,
`MAPPED=0`; `all_feature_ids_accounted=true`, `all_provenance_accounted=true`,
`native_feature_mapping_complete=false`, `native_apply_performed=false`.

## 2. Что не является feature, но важно

| Объект | Статус отображения | Диагностика / примечание |
|---|---|---|
| Author exclusions (recipe) | **не присутствуют в `wgs.plan/1`** | `AUTHOR_EXCLUSIONS_NOT_IN_PLAN` (warning): план хранит только эффект ограничений (размещение объектов/waypoints/clearance); геометрия exclusions не проецируется, не выдумывается |
| Provenance / plan hash / pins | Сохранены полностью | `source_plan`, `provenance` каждого feature копируется 1:1, `source_feature_sha256`, `projection_hash` |
| `asset_ref` placeholders | Не разрешаются | `ASSET_PLACEHOLDERS_UNRESOLVED` (warning); в mixed_lab 1 placeholder (`metal_zone`); физика берётся только из `material_ref` |
| Материалы (`material_ref`) | Field-level read-only mapping | `materials` map: `material_id`, `catalog_source`, `catalog_sha256`, `row_sha256`, `properties{value,unit}`, `terralab_umaterialdata_fields`, `spf_row_equivalence`; см. CONTRACT.md |
| Native apply | Запрещён в гейте | `NO_NATIVE_APPLY_PERFORMED` (info); ни один feature не имеет `native_apply_performed=true` |

## 3. Materials mapping matrix

| Материал (где используется) | Game CSV строка (проверено по pin `cc40118c...`) | Status | Target fields (`UMaterialData::ImportFromRow`) | Units / precision |
|---|---|---|---|---|
| Water (mixed, water) | Liqu/Water, density 1000, cp_s 2217, t_melt 273, t_boil 373 | reference field projection (`FIELDS_MAPPED_READONLY_NO_ASSET`) | MaterialId, Category, PhysicalType, Density, HeatCapacity, SpecificHeatSolid, MeltingPoint, BoilingPoint | density `kg/m^3` `"1000"`; cp `J/(kg*K)` `"2217"`; T `K` `"273"/"373"`; exact raw decimal strings |
| Granite (mixed, water, metal) | Rock/Stone, 2700/769/1500/0 | same | same | `"2700"`, `"769"`, `"1500"`, `"0"` (t_boil 0 → absent) |
| Basalt (mixed, water, metal) | Rock/Stone, 2950/852/1573/0 | same | same | `"2950"`, `"852"`, `"1573"`, `"0"` |
| Copper (mixed, metal) | Metal/Metal, 8960/889/1358/0 | same | same | `"8960"`, `"889"`, `"1358"`, `"0"` |
| Quartz (mixed, metal) | Crystal/Crystal, 2650/479/1983/0 | same | same | `"2650"`, `"479"`, `"1983"`, `"0"` |
| Loam (water only) | Soil/Soil, 1350/1177/1400/0 | same | same | `"1350"`, `"1177"`, `"1400"`, `"0"` |

- `WGS_MATERIAL_MAPPING = PARTIAL`: reference field projection + source audit
  выполнены; native `UMaterialData` asset не создавался, compiled type check
  NOT RUN; `WGS_CATALOG_AUTHORITY_RESOLVED = NOT RESOLVED` (пины файлов Game
  `cc40118c...` и SPF `4d1e1bbb...` различаются; 6 строк семантически
  совпали — evidence only этих строк, не ратификация каталога).
- Тестовый fail-closed набор A06: unknown ID, tampered row hash, incompatible
  catalog pin, local fixture catalog, missing row, category/phystype mismatch,
  unit/type mismatch (raw density `"1000 kg/m^3"`) — все отвергнуты без
  fallback и без частичной проекции.

## 4. Regression-рецепты (не расширение production scope)

| План | Features | Status counts | Material ids |
|---|---|---|---|
| `water_lab` | 10 | DESCRIPTOR_ONLY 1, UNSUPPORTED 9, MAPPED 0 | Basalt, Granite, Loam, Water |
| `metal_lab` | 10 | DESCRIPTOR_ONLY 0, UNSUPPORTED 10, MAPPED 0 | Basalt, Copper, Granite, Quartz |
| `boundary region_a` | 4 | DESCRIPTOR_ONLY 0, UNSUPPORTED 4, MAPPED 0 | Granite, Loam |
| `boundary region_b` | 5 | DESCRIPTOR_ONLY 1, UNSUPPORTED 4, MAPPED 0 | Granite, Loam, Water |

## 5. Проекция координат и владения (кратко)

| Правило | Значение | Проверка |
|---|---|---|
| mm → cm | exact decimal string `mm/10`, 1 знак после точки; без округления/truncation; знак сохраняется (`-1 mm → "-0.1" cm`) | A03 hand-authored cases |
| mm → m | exact decimal string `mm/1000`, 3 знака (`-1 mm → "-0.001" m`) | A03 |
| chunk coord | `floor_div(mm, 32000)` (floor к −∞; `-1 mm → chunk -1`) | A03, статический аудит `StTerrainWorld`/`StTerrainLod` |
| half-open ownership | `min_x <= x < max_x` и `min_y <= y < max_y`; владелец определяется anchor point; footprint может пересекать границу, но ownership не дублируется | A04 (`shared_spring` владелец `region_b`, bbox `[5200..6800] mm` пересекает `region_a`) |
| spanning feature | `shared_spring` disc r=800 mm центр `[6000,3000]` mm; bbox пересекает A, но feature только в B-проекции | A04 combine order invariance + duplicate rejection |
| order invariance | combine сортирует проекции по `region_id`, проверяет уникальность владельца и hash | A02/A04 |
