# Рабочий план LOG-44 плейтест-фичи (2026-11-24, оркестр)

Сессия-исполнитель 63e01f47. Субагенты волнами по 2 (disjoint files), сборки сериализованы
(unity-блоб), snapshot pathspec (1.25с). Приёмка — владелец. ANTI-LOOP 2-3 ошибки→стоп.
Quota 429 → backoff/self-execute (не логический стоп-лосс).

## ЗАКРЫТО (verified, не переделывать)
- 5 продакшен-багов: debris-наследование+меш, вода-лёд M_Snow, гора origin-fix, каст socket→chain,
  UI C++. EditorContext 76/76 run-20261124-125146 + ClientContext 18/18.
- Фичи 1-3: площадка ×1.5 (RoomScale 15), V-дэш √R, Shift-дэш фикс 1200. 80/80 run-20261124-130706.
- Фича 4: инертные кубы убраны, бассейн M_Lake.
- Фича 5 box-path: RuneHybridSliceCut 4/4 run-20261124-132254 (fallback нарезка).
- Фича 6: star/BH heat+gravity поля R-scaled (GravityWellActor). Волна 1 green.
- Фича 7: горы CliffTower удалены (NoBigMountains). Волна 1 green.
- Фича 8: материалы пропов (PlayRoomApplyClassVisual, InteractPropsHaveMaterials). Волна 1 green.
- Фича 13: git-whitelist + pathspec-snapshot (Fab untracked-on-disk).
- Фича 12 canal: Singapore_Canal удалён, Prop_WoodCrate перевешен (ReworkProductionFire green).

## ОСТАЛОСЬ (приоритет + зависимости)

### P0 — GC вариант 2 PoC (КРИТИЧЕСКИЙ ПУТЬ, блокирует fracture + фичу 14)
- Статус: PlaneCutter INDEX_NONE (transforms=1). Корень: raw NewGeometryCollection Parent[0]=0
  не INDEX_NONE → GetRootBones не находит root → selection пуст. Parent-fix не помог → ANTI-LOOP
  (3 попытки) → субагент сравнивает рабочий D6 source vs raw cube.
- Файлы: Materials/FractureGC.cpp (RuneGcBuildClusteredCollection:652), FractureGCRuntimeTests.cpp.
- Acceptance: GCRuntimeClusterBreaks (IsRootBroken=1, NumClusters>0) + GCRuntimeCutFragments green.
- FALLBACK: box-path RuneHybridSliceCut (готов) + source-mesh voxel debris. Если GC не выходит —
  fracture на box-path, фича 14 поверх него. Вынести блокер владельцу если engine-limitation.

### P1 — волна 2 (параллельно, disjoint)
- **Фича 9 universal fluid** (Phase==Liquid все материалы): MaterialStatePresentationComponent.*
  + water/lava код. Сессия САМА (субагент 429 оставил broken edit, восстановлено). Зависит: фазы
  (есть). Acceptance: материал нагрет до Liquid → течение/растекание (не только материал).
- **Фича 11 4402 визуал** (дизайн material-visual-4402-design.md): Data/generate_material_assets.py
  + Data/MaterialData.* + master-материалы M_ST_Master/M_ST_Glass (headless/monolith material_query)
  + резолвер. Субагент (disjoint от fluid). Acceptance: парити-тест «все 4402 не-default визуал»,
  ReimportParity green (v1 без схемы).
- **Фича 12 downscale** (asset-only параллельно): Twinmotion 8.5ГБ/LavaMat/etc → 1-2K MaxTextureSize.
  Headless когда сборка не идёт. Acceptance: размер до/после, no broken refs.

### P2 — волна 3
- **Фича 10 2km полигон**: Levels/PlayRoomGameMode.cpp (ОДИН писатель, координировать с 11-wiring).
  Зоны лес/река/озеро/горы/лава/пропы, terrain/grass над полом. Зависит: материалы (8 done),
  ассеты (владелец добавляет из библиотеки, карта polygon-2km-assets.md). Вероятно новая карта
  L_Polygon. Acceptance: зоны разнесены, всё UMaterialData, паркур досягаем.

### P3 — волна 4 (поверх fracture)
- **Фича 14 проникающий энергетический каст ВСЕ школы**: CastPipeline/RuneCasterComponent +
  propagator эффекта школы вдоль пути. Зависит: GC (P0) или box-path fallback + school-исходы
  (есть) + Resonance. Энергия=f(R), per-hit cost из материала, multi-target пока энергия>0.
  Резонанс задаёт энергию но не тратится (LOG-43). Acceptance: каст пробивает несколько объектов
  вдоль пути, энергия масштабируется от R. CANON §7 gameplay loop.

## FILE OWNERSHIP (один писатель на файл)
- PlayRoomGameMode.cpp: фичи 10 + 11-wiring (P2, последовательно).
- MaterialStatePresentationComponent.*: фича 9 (P1) + 11 MID-over-MI (координировать).
- FractureGC.cpp: фича 5b (P0).
- Data/generate_material_assets.py + MaterialData.*: фича 11 (P1).
- CastPipeline/RuneCasterComponent: фича 14 (P3).
- GravityWellActor.*: фича 6 done; 14 gravity-propagation (P3 координировать).

## РИСКИ
- GC engine-limitation (PlaneCutter raw source) → fallback box-path, блокер владельцу.
- Quota 429 касуалти (фича 9 субагент) → self-execute, проверять diff после субагента.
- 4402 MIC perf/translucent sorting → M_Lake_Cheaper LOD, 2-3 мастера не 4402 shader.
- 2km полигон ассеты → владелец добавляет вручную; cube-fallback пока нет.

## ПРИЁМКА
Плейтест владельца после фаз (L_TestRoom / L_Polygon). Агент не self-accept. Evidence run-id
в спеку/STATUS/NEXT. Регрессия verified не сломать (LOG-44/43, D6 core).