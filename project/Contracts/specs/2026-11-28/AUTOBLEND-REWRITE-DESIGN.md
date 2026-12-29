# AUTO-BLEND REWRITE DESIGN (research → coder, каноничный Landscape под наши материалы)

Дата 2026-11-28. Оркестр → qwen-coder. Research декодировал .uasset + engine source. ТОЧНАЯ причина black
и полный дизайн переписи auto-blend под наши материалы. Реализуй вместо сломанного пак auto-material.

## ТОЧНАЯ ПРИЧИНА BLACK (декодировано)
MI_Adv_MM_Landscape_28_Island_MultiGrass saved-override «Use Landscape Painted Layers»=TRUE →
выбирает painted LayerBlend ветку (MaterialExpressionLandscapeLayerBlend_0, 5 слоёв: Material_A,
Material_B, Intermediate_Layer, Cliff_Painted_Layer, Base_Layer, все LB_HeightBlend).
Engine MaterialExpressionLandscapeLayerBlend.cpp:206-236: вес слоя = StaticTerrainLayerWeight(LayerName)
= ТОЛЬКО painted weightmap; height-маска лишь модулирует. Layer не аллоцирован → INDEX_NONE → вклад 0 →
zero-default = ЧЁРНЫЙ. Наш LandscapeAuthorHelper импортит с ПУСТЫМИ weightmaps + только target-layer
"Grass"/"Painted_Grass" — ни один из 5 имён не аллоцирован → black. Прошлые фиксы (Height Limit/Water Height)
били по auto-маскам которые НЕ участвуют при switch=true. Наши 13 texture-оверрайдов в auto-ветке, не painted.

## ДИЗАЙН: новый master M_Landscape_AutoBlend (texture-based PBR, БЕЗ пак LayerBlend/weightmaps/water)
Высотный/склоновый auto-blend НАШИХ текстур, рендерится надёжно (простой BaseColor chain):
- **Height mask (hMask):** WorldPosition → ComponentMask(B=Z) → Subtract(Z − ScalarParam HeightLimit def 0)
  → Divide(ScalarParam HeightFade def 300) → Saturate. (0=низины grass, 1=верх).
- **Slope mask (rockMask):** DotProduct(VertexNormalWS, Constant3Vector(0,0,1)) → Subtract(1 − dot)
  → Divide(ScalarParam SlopeFade) → Saturate. (0=плоско, 1=склон rock).
- **Dirt mask:** Multiply(hMask, OneMinus(rockMask)) — переходная полоса.
- **BaseColor:** LinearInterpolate(grassBC, rockBC, rockMask) → LinearInterpolate(рез, dirtBC, dirtMask)
  → ConnectMaterialProperty MP_BaseColor. Normal — те же Lerp (BlendAngleCorrectedNormals опц). Roughness — Lerp скаляров.
- **Текстуры:** TextureSampleParameter2D ×3 набора (BC/N/R): GrassBC=T_GrassPlain01_BC, RockBC=T_Rocks01_BC,
  DirtBC=T_DirtGrassy01_BC (+N/R). UV = LandscapeLayerCoords ИЛИ WorldPosition.xy × ScalarParam TilingScale.
  SamplerType Color/Normal. Texture=LoadObject<UTexture2D>.

## C++ AUTHORING (паттерн MaterialVisualAuthor.cpp:462-543 подтверждён)
CreatePackage/NewObject<UMaterial>; MaterialDomain=MD_Surface; **bUsedWithLandscape=true**;
UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionWorldPosition/VertexNormalWS/
ComponentMask/DotProduct/Subtract/Divide/Saturate/OneMinus/Multiply/LinearInterpolate/
TextureSampleParameter2D/ScalarParameter::StaticClass(), X, Y);
ConnectMaterialExpressions(From, "", To, "A"/"B"/"Alpha"/"UVs") — КОРОТКИЕ имена пинов (см. коммент :465);
выходы TextureSample "RGB"/"R"; ConnectMaterialProperty(Expr, "", MP_BaseColor/MP_Normal/MP_Roughness);
параметры ParameterName/DefaultValue/UpdateParameterGuid(true,true).
MI per-zone: SetParentEditorOnly + SetTextureParameterValueEditorOnly/SetScalarParameterValueEditorOnly,
один UpdateMaterialInstance в конце (:745-760). Назначение: Landscape->LandscapeMaterial=MI +
UpdateAllComponentMaterialInstances(TRUE) (force-invalidate combination, LandscapeAuthorHelper:47/102).

## ИНТЕГРАЦИЯ С КАТАЛОГОМ (канон §5 формула-функция/коэффициенты-данные)
UMaterialData (Data/MaterialData.h): MaterialId/Category. Зоны landscape → категории: низины→Soil/Ground-пул,
склоны→Rock-пул через UMaterialVisualResolver::GetCategoryPool (FNV-1a hash-pick, parity с MI_ST).
Коэффициенты HeightLimit/HeightFade/SlopeFade/TilingScale — ScalarParameters master'а, значения из данных зоны.
4402 MI_ST напрямую не используются (texture-free плоский цвет не для terrain), но Tint/Roughness-профили
могут питать коэффициенты слоёв.

## ПРИЁМКА
M_Landscape_AutoBlend создан (C++ authoring), назначен landscape, низины ЗЕЛЁНЫЕ grass / склоны rock /
dirt переходы (auto height/slope БЕЗ weightmaps), рендер надёжный не чёрный. Box-пол скрыт. 3D-трава HISM сверху.
PIE-verify скрин + регрессия 10/10. safe_replace >10КБ, snapshot, build_ue.ps1 мьютекс, ANTI-LOOP 2 неудачи.
НЕ трогать RuneMatrix/RuneFieldChaos/GC-backend/резонанс LOG-43/энергоучёт. Отчёт 4 строки.
Это каноничный Landscape=земля с auto-blend под наши материалы (вместо сломанного пак).