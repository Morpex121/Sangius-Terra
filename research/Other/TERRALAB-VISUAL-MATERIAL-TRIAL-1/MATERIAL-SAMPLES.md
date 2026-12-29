# TERRALAB-VISUAL-MATERIAL-TRIAL-1 — MATERIAL SAMPLES

**Категории режимов не смешаны:**
- `REAL_UE_HEADLESS_ASSET_DUMP` — фактические параметры/родители/имена параметров загруженных UE 5.8.4 ассетов (не рендер).
- `BLENDER_APPROXIMATION` — все PNG-рендеры этой итерации; перенесённые параметры/формулы перечислены ниже и в `REPORT.md`.
- `PREVIEW_ONLY` — кадр `renders/states/05_copper_states_preview_baseline.png`; это визуальный fixture, не физическое runtime-состояние.
- `UE MATERIAL TRIAL (real PIE RHI render)` — **NOT RUN** (чужой UnrealEditor `Game-Playable` на общей GPU; Monolith порт 9316 занят; свой headless commandlet использован только для dump ассетов).

## Владелец: источники и привязка

| Семейство | Sample | MaterialId | Φ источник (CSV / DataAsset) | Render asset | Parent (REAL UE dump) | Binding | Mode |
|---|---|---|---|---|---|---|---|
| trees | Acacia tree (WoodId=Acacia, H=535 cm) | Acacia | `Game/docs/data/materials.csv` + `/Game/SangiusTerra/Data/Materials/Wood/Acacia` | `/Game/SangiusTerra/Materials/Visuals/MI_ST_Acacia` | `M_ST_GroveBark` | Production SpawnProceduralTree -> MakeTreeCompound(WoodId=Acacia, CrownId=Leafcrown) -> per-part UMaterialVisualResolver::GetVisualMaterial; trunk+limbs=MI_ST_Acacia (M_ST_GroveBark), crown sections hidden by TREE-1B overlay -> 6 rosette components using MI_ST_Leafcrown (M_ST_GroveCanopy) | BLENDER_APPROXIMATION |
| trees | Alder tree (WoodId=Alder, H=670 cm) | Alder | `Game/docs/data/materials.csv` + `/Game/SangiusTerra/Data/Materials/Wood/Alder` | `/Game/SangiusTerra/Materials/Visuals/MI_ST_Alder` | `M_ST_Master` | Same production path SpawnProceduralTree with catalog WoodId=Alder; CrownId still resolves to Leafcrown (hardcoded first candidate in SpawnProceduralTree) -> both crown sections and TREE-1B overlay use MI_ST_Leafcrown | BLENDER_APPROXIMATION |
| trees | Shared crown material (both trees) | Leafcrown | `Game/docs/data/materials.csv` + `/Game/SangiusTerra/Data/Materials/Wood/Leafcrown` | `/Game/SangiusTerra/Materials/Visuals/MI_ST_Leafcrown` | `M_ST_GroveCanopy` | CrownId chosen by SpawnProceduralTree (Leafcrown first, else Basaltpine); TREE-1B overlay uses MI_ST_Leafcrown | BLENDER_APPROXIMATION |
| metals | Mild steel plate (27x20x6.5 cm, beveled) | MildSteel | `Game/docs/data/materials.csv` + `/Game/SangiusTerra/Data/Materials/Metals/MildSteel` | `/Game/SangiusTerra/Materials/Visuals/MI_ST_MildSteel` | `M_ST_Master` | Catalog MI_ST_<Id> parent M_ST_Master (same contract as UMaterialVisualResolver and MaterialLabFixture SpawnBody); plate with actual MI parameters | BLENDER_APPROXIMATION |
| metals | Iron plate | Iron | `Game/docs/data/materials.csv` + `/Game/SangiusTerra/Data/Materials/Metals/Iron` | `/Game/SangiusTerra/Materials/Visuals/MI_ST_Iron` | `M_ST_Master` | Catalog MI_ST_<Id> parent M_ST_Master | BLENDER_APPROXIMATION |
| metals | Aluminium plate | Aluminium | `Game/docs/data/materials.csv` + `/Game/SangiusTerra/Data/Materials/Metals/Aluminium` | `/Game/SangiusTerra/Materials/Visuals/MI_ST_Aluminium` | `M_ST_Master` | Catalog MI_ST_<Id> parent M_ST_Master | BLENDER_APPROXIMATION |
| metals | Copper plate (TerraLab TT5_Copper uses same MaterialId Copper) | Copper | `Game/docs/data/materials.csv` + `/Game/SangiusTerra/Data/Materials/Metals/Copper` | `/Game/SangiusTerra/Materials/Visuals/MI_ST_Copper` | `M_ST_GroveMineral` | UMaterialVisualResolver::GetVisualMaterial(Copper) -> MI_ST_Copper; parent is M_ST_GroveMineral (VISUAL-2 specialization with procedural mineral shading + CutSurface/Damage/Oxidation params), NOT M_ST_Master | BLENDER_APPROXIMATION |

## Фактические параметры (REAL UE dump)

| Render asset | Parent | Tint linear | Roughness | Metallic | Scalar params / textures |
|---|---|---|---:|---:|---|
| `MI_ST_Acacia` | `M_ST_GroveBark` | [0.048, 0.031, 0.021] | 0.6200 | 0.00 | Tint=[0.048, 0.031, 0.021]; texture_params=[['BaseColorTexture', None], ['NormalTexture', None]]; parent_texture_names=[] |
| `MI_ST_Alder` | `M_ST_Master` | [0.42615, 0.27995, 0.2068] | 0.8024 | 0.00 | Tint=[0.42615, 0.27995, 0.2068]; texture_params=[['BaseColorTexture', None], ['NormalTexture', None]]; parent_texture_names=[] |
| `MI_ST_Leafcrown` | `M_ST_GroveCanopy` | [0.032, 0.078, 0.026] | 0.7400 | 0.00 | Tint=[0.032, 0.078, 0.026]; texture_params=[['BaseColorTexture', None], ['NormalTexture', None]]; parent_texture_names=[] |
| `MI_ST_MildSteel` | `M_ST_Master` | [0.74216, 0.77065, 0.78795] | 0.3485 | 1.00 | Tint=[0.74216, 0.77065, 0.78795]; texture_params=[['BaseColorTexture', None], ['NormalTexture', None]]; parent_texture_names=[] |
| `MI_ST_Iron` | `M_ST_Master` | [0.69014, 0.72292, 0.73838] | 0.3726 | 1.00 | Tint=[0.69014, 0.72292, 0.73838]; texture_params=[['BaseColorTexture', None], ['NormalTexture', None]]; parent_texture_names=[] |
| `MI_ST_Aluminium` | `M_ST_Master` | [0.64232, 0.66966, 0.68814] | 0.3756 | 1.00 | Tint=[0.64232, 0.66966, 0.68814]; texture_params=[['BaseColorTexture', None], ['NormalTexture', None]]; parent_texture_names=[] |
| `MI_ST_Copper` | `M_ST_GroveMineral` | [0.78, 0.32, 0.1] | 0.2600 | 0.70 | Tint=[0.78, 0.32, 0.1]; texture_params=[['BaseColorTexture', None], ['NormalTexture', None]]; parent_texture_names=[] |

## Preview states (PREVIEW_ONLY)

- Кадр: `renders/states/05_copper_states_preview_baseline.png`.
- Пластины слева направо: Base (MI_ST_Copper baseline), CutSurface=1.0 (MID-like over MI_ST_Copper, PREVIEW_ONLY), Damage=0.9 (MID-like over MI_ST_Copper, PREVIEW_ONLY), Oxidation=0.9 (MI_PREVIEW_Oxidation_Copper params: Roughness 0.38, Metallic 0.40, PREVIEW_ONLY).
- Механизм: `UMaterialStatePresentationComponent::SetPresentationPreview` выставляет `CutSurface/Damage/Oxidation` 0..1 на MID поверх текущего материала. Реальный dump подтверждает, что `MI_ST_Copper` (parent `M_ST_GroveMineral`) эти параметры экспонирует, а `MI_ST_Iron/MildSteel/Aluminium/Alder` (parent `M_ST_Master`) — нет.
- Это **не** физически рассчитанное окисление/коррозия/нагрев; нагревательный путь (`SetIncandescent` и т.п.) не рендерился (**NOT RUN**).

## Experiment overrides (только copy/instance, BLENDER_APPROXIMATION)

| Asset | Baseline | Experiment copy override |
|---|---|---|
| `MI_ST_Alder` | Tint (0.426, 0.280, 0.207), Roughness 0.802 | Tint (0.052, 0.036, 0.026), Roughness 0.66 |
| `MI_ST_Leafcrown` | Tint (0.032, 0.078, 0.026), Roughness 0.74 | Tint (0.040, 0.092, 0.034), Roughness 0.70 |
| `MI_ST_Copper` | Tint (0.78, 0.32, 0.10), Roughness 0.26, Metallic 0.70 | Roughness 0.22, Metallic 0.85 (Tint тот же) |
| `MI_ST_Iron` | Tint (0.690, 0.723, 0.738), Roughness 0.373, Metallic 1.0 | Tint (0.290, 0.260, 0.240), Roughness 0.46, Metallic 1.0 |
| `MI_ST_MildSteel` | Tint (0.742, 0.771, 0.788), Roughness 0.349, Metallic 1.0 | Tint (0.560, 0.590, 0.630), Roughness 0.27, Metallic 1.0 |
| `MI_ST_Aluminium` | Tint (0.642, 0.670, 0.688), Roughness 0.376, Metallic 1.0 | Tint (0.740, 0.770, 0.800), Roughness 0.21, Metallic 1.0 |
| `MI_ST_GroveGrass` | Tint (0.016, 0.045, 0.012), Accent (0.040, 0.085, 0.020), Roughness 0.86 | Tint (0.034, 0.082, 0.025), Accent (0.095, 0.160, 0.045), Roughness 0.82 |
| `MI_ST_GroveFlower` | Tint (0.030, 0.045, 0.012), Accent (0.145, 0.085, 0.015), Roughness 0.80 | Tint (0.040, 0.068, 0.020), Accent (0.180, 0.118, 0.030), Roughness 0.78 |
| `MI_ST_GroveBush` | Tint (0.010, 0.030, 0.016), Accent (0.022, 0.060, 0.024), Roughness 0.90 | Tint (0.026, 0.064, 0.028), Accent (0.056, 0.112, 0.040), Roughness 0.86 |

## Изображения

- Baseline: `renders/baseline/01_trees_pair_baseline.png` … `10_scene_hero_baseline.png` (кроме 05).
- Experiment: `renders/experiment/01_trees_pair_experiment.png` … `10_scene_hero_experiment.png` (кроме 05).
- Preview states: `renders/states/05_copper_states_preview_baseline.png`.
- Контактный лист: `material_trial_contact_sheet.png`; локальный ZIP: `MT1_preview.zip`.

## Ограничения APPROXIMATION

- Blender Cycles AgX, not UE D3D12 SM6; UE cel post-process / selective outline / Lumen / GI from TerraLab not included.
- Grove family HLSL formulas evaluated into linear vertex colors with the exact hash/value-noise algebra (float64) and linear owner parameters; materials use Principled+additive Emission(fill) approximation.
- M_ST_Master family is flat linear Tint + Metallic + Roughness (texture-free verified in UE).
- Local coordinate frames for tree Wood parts are approximated in tree-base space instead of PMC mass-centroid space; background ground/plinth are scene-only.
- TREE-1B tree geometry uses approximated MakeTreeCompound wood shapes and exact TREE-1B VariantB rosette mesh overlay placement; not a production UE render.

## Пробелы/предложения

- Metadata/visual mismatch: Copper is on special M_ST_GroveMineral while Iron/MildSteel/Aluminium are generic M_ST_Master flat tint; derived tints are all pale blue-grey, so 3 of 4 metals are near-indistinguishable.
- MI_ST_Alder (and other non-Acacia Wood ids) stay on flat M_ST_Master; only Acacia was style-specialized to M_ST_GroveBark.
- SpawnProceduralTree hardcodes CrownId Leafcrown before Basaltpine; Basaltpine crown MI exists but is not selected by production path.
- MI_ST_* saved texture parameters are not sampled by M_ST_Master/M_ST_Grove masters (texture_names=[]) — apparent texture enrichment is inert for the rendered UE material.
- Grass/Flower/Bush parent M_ST_GroveFoliage has very dark linear Tint/Accent and fill 0.25; readability relies on lighting/post; experiment suggests modest copy lifts.
- MI_ST_Loam has no bare-soil tint parameter; bare ground renders green meadow so grass/soil boundary is carried mainly by blade silhouette/shadow.
