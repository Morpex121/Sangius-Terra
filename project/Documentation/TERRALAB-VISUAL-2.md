# TERRALAB-VISUAL-2 — Material transitions, selective contours, physical-state presentation & measured visual budget

Дата: 2026-12-16. Гейт: один визуальный вертикальный срез TerraLab в реальном D3D12 RHI (UE 5.8.4, RTX 3060 Laptop 6 GB, `L_TerraLab`).
Художественная приёмка VISUAL-1/2 — отдельно у владельца; этот отчёт фиксирует технический результат и evidence.

## 1. HEAD и границы

- Initial HEAD: `b41cc890` (TERRALAB-VISUAL-1 + SAR report).
- Final implementation HEAD: `b01308d0` (build/tests snapshot; финальный docs/artifacts commit идёт следом, см. `git log`).
- SPF и SAR: read-only, не подключались; вызовов SAR runtime нет.
- Не изменялись: физические решатели, SPH, REST, governor, SLICE, collision, terrain support, MaterialId/CSV, save format, payer/rune logic.
- Контактный лист VISUAL-1 before/after: `Game/Saved/TerraVis/vis1_contact_sheet.png` (вложен в итоговый архив).
- Контактные листы VISUAL-2: `Game/Saved/TerraVis/vis2_contact_sheet_anchors.png`, `Game/Saved/TerraVis/vis2_contact_sheet_closeups.png`.

## 2. Визуальные изменения

### 2.1 Material zone blend (visual-only, обратимо)
- `TerraVisual::ZoneEdgeBlendWidthM = 4.0 m`; веса считаются в `StTerrain::BuildZoneEdgeBlendColors` по каноническим `zones.csv` (расстояние до границы зоны + проба материалов по обе стороны). Пишутся в vertex color R (0..255) визуального PMC; вершины, треугольники, секции, материалы, chunk hash, collision и support не менялись.
- `M_ST_GroveMineral` / `M_ST_GroveMeadow` применяют общий border palette (`edgeW = saturate(VC.r) * step(900, SizeCm)`) только на terrain-примитивах; скалы/деревья/инстансы не затрагиваются. На границе обе секции сходятся к одному цвету, образуя почвенно-мшистую полосу вместо резкой треугольной пилы.
- Тест `Game.Terrain.VisualZoneBlendNonAuthoritative`: boundary=255, 1m=215 (при ширине 4m), far=0, inside/outside симметричны, chunk hash не меняется.

### 2.2 Selective outlines
- `M_ST_CelPostProcess` переписан на SceneDepth edge + селективный gate: `r.CustomDepth=3` (depth+stencil, добавлено в `Game/Config/DefaultEngine.ini`), stencil 200 на корнях целей TerraLab (3 дерева, Granite/Basalt/Copper) + preview-объектах; трава/вода/небо/unmarked props не пишут custom depth/stencil и не имеют контура.
- Дополнительный gate `visible = saturate(1 - |sd0 - cd0|/sd0 * 20)` отсекает случаи, когда marked-объект перекрыт немаркированной травой/водой.
- Stencil ownership: аудит Source/Game показал отсутствие production CustomDepth/Stencil consumers; диапазон 200..207 зарезервирован в `TerraVisualContract.h`. Fallback: PPV blendable/EdgeStrength=0, сцена остаётся корректной без контура. Terrain chunks намеренно не маркируются (не плодим лишний custom-depth проход).
- Luminance-bandening не возвращался (`BandStrength` отсутствует; глобальный PP больше не постеризует сцену). Normal-based crease не добавлен: корректный GBuffer normal path в AfterTonemapping не подтверждён, визуальной необходимости после depth-контура нет.

### 2.3 Physical-state presentation (facade) + PREVIEW_ONLY
- Фасад `UMaterialStatePresentationComponent` расширен методами `SetPresentationPreview` / `ClearPresentationPreview` / `IsPresentationPreviewActive` / `GetPresentationPreviewAlpha` (enum `EMaterialPresentationPreview`: None/CutSurface/Damage/Oxidation). Метод применяет MID поверх текущего материала с bounded 0..1 scalar параметрами; не читает/не пишет `MaterialStateComponent`, `FMaterialProfile`, transform, mass, collision, physics. Очищается на EndPlay.
- Мастер `M_ST_GroveMineral` получил Preview_ONLY параметры `CutSurface`, `Damage`, `Oxidation` (default 0, обычное состояние не затронуто). Авторизованы `MI_PREVIEW_Cut_Granite`, `MI_PREVIEW_Damage_Granite`, `MI_PREVIEW_Oxidation_Copper` — явные арт-preview ассеты, не выдаются за физические состояния.
- CutSurface: свежий внутренний тон (ярче/теплее); Damage: тёмные трещины; Oxidation: verdigris-патина (только explicit preview control; физический `OxidationLevel` не выдумывается — при будущем bridge caller передаст authoritative значение).
- Runtime-состояния (существующие, не переписаны): blackbody-накал/частичное плавление/жидкость/замерзание/горение — сохранены без изменения порогов и presentation-only scale. Actual runtime driven: обычные solid materials + существующие thermal/phase/fire paths; PREVIEW_ONLY: CutSurface/Damage/Oxidation preview и preview-фикстура в PIE (не сохраняется в карту); Unsupported/не реализовано: физический Damage-канал, cut-surface metadata от SLICE (cap использует тот же материал части — trustworthy источника нет, поэтому только preview).
- `MI_ST_*` и Material Visual Resolver parity не менялись: resolver по-прежнему возвращает `MI_ST_<Id>`; новые preview MI имеют префикс `MI_PREVIEW_` и не попадают в resolver.

### 2.4 Foliage diversity & profile
- 3 детерминированных варианта процедурного grass mesh: `StTerrainStyleGetOrBuildGrassVariant(0..2)` (seeds 1337/2027/3851, ≤30 verts, ≤18 tris); grass/flower/bush используют разные варианты, тот же shared material family `M_ST_GroveFoliage` (MI_ST_GroveGrass/Flower/Bush). Количество/размещение физических целей не изменено.
- Фактические counts base-профиля (verified test + PIE log): 3 батча, 284 инстанса (grass 216, flower 49, bush 19), 0 colliding; 336 — requested budget, не actual. (В отчёте VISUAL-1 было указано 336 как «инстансов»; уточнение: 336 — суммарный Count-параметр, фактически размещено 284.)
- Введён visual-only CVar `ST.TerraLab.FoliageProfile` (0=low 0.6x, 1=base, 2=high 1.35x), читается при `ActivateSpawnGrove`; default=1. Без SAR runtime; декларация в `Game/docs/VISUAL-QUALITY-KNOBS.json`.
- WPO wind не добавлялся (не обязателен; bounds/culling требования не проверялись).
- Старые warning'и `MI_Rock_01/MI_Rock_05` (missing InstancedStaticMeshes usage flag) принадлежат внешнему Rock_Collection_04 паку и вне visual scope; занесены в backlog, не чинились.

## 3. Изменённые исходники и ассеты

Исходники:
- `Game/Source/Game/Terrain/TerraVisualContract.h` (новый: stencil contract 200..207, blend width 4.0m, render-only helper).
- `Game/Source/Game/Terrain/StTerrainMaterial.h/.cpp` (vertex-color edge blend builder + optional vertex colors в ApplyZoneSections; geometry/hash untouched).
- `Game/Source/Game/Terrain/StTerrainWorld.cpp` (передача blend colors; terrain stencil не маркируется).
- `Game/Source/Game/Terrain/StTerrainStyleMeshAsset.h/.cpp` (grass variants).
- `Game/Source/Game/Terrain/StTerrainLabTargets.cpp` (variants, FoliageProfile CVar, `TerraGroveCover` tag, stencil 200 на целях).
- `Game/Source/Game/Terrain/TerraVisualTests.cpp` (новый: 5 тестов).
- `Game/Source/Game/Materials/MaterialStatePresentationComponent.h/.cpp` (PREVIEW_ONLY facade).
- `Game/Config/DefaultEngine.ini` (`r.CustomDepth=3`).
- `tools/ue/terra_visual2_materials.py`, `terra_visual2_outline.py`, `terra_visual2_capture.py`, `terra_visual2_perf.py`, `terra_visual2_preview_fixture.py`, `make_contact_sheet.ps1`, `focus_editor.ps1`.
- `Game/docs/VISUAL-QUALITY-KNOBS.json`, `Game/docs/TERRALAB-VISUAL-2.md`, обновлённые `VISUAL-TECH-REGISTRY.json` / `terralab-visual-gates.json`.

Ассеты (`/Game/SangiusTerra/Materials/Visuals`):
- изменённые: `M_ST_CelPostProcess`, `M_ST_GroveMineral`, `M_ST_GroveMeadow`, `MI_ST_Granite`, `MI_ST_Basalt`, `MI_ST_Copper`, `MI_ST_Loam`;
- новые: `MI_PREVIEW_Cut_Granite`, `MI_PREVIEW_Damage_Granite`, `MI_PREVIEW_Oxidation_Copper`;
- карта `L_TerraLab.umap` (PPV ссылается на обновлённый `M_ST_CelPostProcess`).

## 4. Производительность и GPU/CPU/VRAM evidence

Метод: реальный D3D12 RHI, PIE in-viewport (editor), окно в фокусе, RTX 3060 Laptop 6 GB; 10 s warmup + 30 s measured на вид; overview ×3 повтора, grove/grass_closeup/shoreline/route_walk ×1; wall-clock Slate post-tick интервалы; VSync=0, t.MaxFPS=0, resolution 1510x924 (viewport), r.ScreenPercentage reported 0 via int getter (default/auto), Lumen GI/reflection CV=0 (project CV; GI method 0, reflection method 0), VSM=1, AA=None, editor in-viewport PIE (не standalone). CPU/renderer stats: `get_stat_group_values` после `stat gpu` — GPU-группа `STATGROUP_GPU` не зарегистрирована/пуста после включения; доступны SceneRendering/RHI счётчики (ниже), это stats-thread/CPU renderer cycle timings, НЕ изолированные GPU pass timings. VRAM: nvidia-smi adapter used; thermal/power sampled during run.

Baseline (VISUAL-1 code/assets, tag=baseline, `Game/Saved/TerraVis/vis2_perf_baseline.json`):
| view | reps | n | p50 avg ms | p95 avg ms | p95 max ms | max ms |
|---|---|---|---|---|---|---|
| overview | 3 | 4946 | 17.37 | 21.32 | 22.16 | 75.62 |
| grove | 1 | 1747 | 16.71 | 19.18 | 19.18 | 34.53 |
| grass_closeup | 1 | 1636 | 17.63 | 21.44 | 21.44 | 76.99 |
| shoreline | 1 | 1753 | 16.67 | 18.74 | 18.74 | 34.58 |
| route_walk | 1 | 1708 | 16.61 | 19.87 | 19.87 | 189.13 |

Baseline thermal: 51 samples, temp 83.8–87.1 °C, avg power 34.6 W, max adapter used 3401 MiB, avg SM clock 1241 MHz.

After (VISUAL-2 final, tag=after, `Game/Saved/TerraVis/vis2_perf_after.json`):
| view | reps | n | p50 avg ms | p95 avg ms | p95 max ms | max ms |
|---|---|---|---|---|---|---|
| overview | 3 | 4659 | 18.28 | 23.98 | 25.27 | 85.83 |
| grove | 1 | 1688 | 17.05 | 21.90 | 21.90 | 68.38 |
| grass_closeup | 1 | 1496 | 19.08 | 24.65 | 24.65 | 66.11 |
| shoreline | 1 | 1675 | 16.95 | 21.95 | 21.95 | 54.07 |
| route_walk | 1 | 1688 | 16.83 | 20.35 | 20.35 | 61.65 |

Delta vs baseline: overview p50 +0.91 ms / p95 +2.66 ms; grove +0.34/+2.72; grass_closeup +1.45/+3.21; shoreline +0.28/+3.21; route_walk +0.22/+0.48. Все p95 ≤ 25.27 ms (< 33.3 ms; резерв ≥ 8.0 ms). Хич >33.3 ms: overview 51 из 4659 (1.1%, max 85.8), route 33 из 1688 (2.0%, max 61.7).

Toggles/ablation: `outline_off` (r.CustomDepth=0, stencil gate off; `Game/Saved/TerraVis/vis2_perf_outline_off.json`): 30 s overview n=1562 p50=18.44 ms p95=22.63 ms p99=26.30 ms max=58.13 ms over33_3=5. Разница с full overview within run noise (~между повторами 21.9–25.3 ms p95): отдельного значимого вклада outline/custom-depth в p95 не выделено; custom-depth pass маркирует только 6 целей. Material zone blend и foliage profile runtime-toggle не имеют (profile применяется при следующем ActivateSpawnGrove); отдельный A/B не измерен.

After thermal: 51 sample, temp 83.4–87.2 °C, avg power 35.2 W, max adapter used 3399 MiB, avg SM clock 1311 MHz. CPU/RAM sample: UnrealEditor working set ≈ 4991 MiB, private ≈ 8162 MiB; system RAM 32.6 GB total / 17.7 GB free (editor+PIE sample).
SceneRendering/RHI stats (settled 14 frames, latest frame 20346, stats thread/CPU renderer cycles): TotalSceneRenderingTime avg 14.49 ms (max 16.90); MeshDrawCalls 1277; BasePassDrawTime avg 0.126 ms; ProjectedShadowDrawTime 0.164 ms; LightingDrawTime 0.261 ms; TranslucencyDrawTime 0.096 ms; InitViews 0.215 ms; RenderFinish 0.211 ms. RHI: RHIDraws 1576, RHIPrimitives 36644, RHIVertices 42543, RenderTargetMemory2D 172,163,072 B, TextureMemory2D 156,422,144 B, UAVTextureMemory 355,086,336 B. GPU per-pass timings (PP outline / custom depth / base / shadows / foliage) через доступный stats API не получены — см. ограничения.

Hardware/limits: 6144 MiB — общий объём GPU, не гарантированный доступный DXGI budget; nvidia-smi adapter-scope включает редактор и рабочий стол. p95 ≤ 33.3 ms — ориентир; результаты одного окна не гарантируют всю сцену. Frame Generation не использовался. NullRHI/Shader Preview не использовались как visual proof.

## 5. Сборка и тесты

- Build: `C:/Temp/ue-runs/build-20261216-031815.log` Result: Succeeded.
- Tests: **30/30 Success, RESULT=0**, `Game/Saved/Automation/run-20261216-031815/index.json`, `Game/Saved/Logs/Tests-20261216-031815.log` (25 scoped + 5 existing material-state regression: MoltenMetalGradual, WaterNotMolten, MetalIncandescence, FluidBehaviorAllLiquids, MaterialLabMoltenPresentation). Warnings предсуществующие (3–14/тест; MaterialLabMoltenPresentation 301 — existing Niagara/log noise), errors=0.
- 20 scoped Visual-1 tests сохранены; добавлены 5 тестов Visual-2:
  - `Game.Terrain.VisualZoneBlendNonAuthoritative`
  - `Game.Terrain.VisualSelectiveOutlineStencil`
  - `Game.Terrain.VisualFoliageVariantsDeterministic`
  - `Game.Terrain.VisualFoliageBudget`
  - `Game.Materials.PresentationPreviewIsolation`
- Physics isolation: hash/diff контроль ключевых физических файлов без изменений (WaterSphCore.cpp 61B66E5811EB150A, WaterSphNeighbors.h 03554149A3E1A27C, WaterSphCoarsen.cpp 7F7E0E2031201776, WaterIceMotion.cpp 8C8E2D26C1E5B2AC, SimLoadGovernor.cpp A542D06593BCBB64, StTerrainZoneHeight.cpp 2D9494747DC9D19B, StTerrainChunk.cpp 71F75C2FD52B36EB, RuneShallowWaterSubsystem.cpp 3D7AE481FB0D0E94, StTerrainLakeVolume.cpp F787B22C1A23DD2E); `git status` clean по ним. Preview isolation test проверяет неизменность transform/mass/temperature/oxidation/collision/simulation при preview; LabRuneTargets/LabRuneLake регрессия зелёная (production SPH не включался).

## 6. Скриншоты и артефакты

- Baseline (VISUAL-1 state): `Game/Saved/TerraVis/vis2_baseline/01_spawn.png … 11_foliage_closeup.png`.
- After (VISUAL-2): `Game/Saved/TerraVis/vis2_after/01_spawn.png … 11_foliage_closeup.png`.
- 7 anchors идентичны VISUAL-1; 4 close-up: zone transition, outline shore, materials/cut preview (explicit PREVIEW_ONLY фикстура), foliage.
- Все look-at dot = 1.0000 в `Game/Saved/Logs/Game.log`.
- Архив `TERRALAB-VISUAL-2-screenshots.zip` содержит baseline/, after/, contact sheets (VIS1 + VIS2), отчёт txt, registry/knobs/gate JSON.

## 7. Ограничения

- Граница Granite/Loam softened полосой 4м, но форма плато всё ещё определяется треугольной сеткой 2м (vertex color маска; topology/collision не менялись). Визуально пила смягчена, но не устранена в геометрическом смысле — дальнейшее улучшение требует clip/декали/бордюр в отдельном гейте.
- Selective outline — только scene-depth silhouette по stencil-marked targets; нет normal-based crease, нет контура у terrain/воды/травы/неба. Preview sphere/цели имеют 1px контур; на дальних объектах толщина 1px фиксирована.
- `r.CustomDepth=3` — глобальная настройка проекта (stencil включён); стоимость custom-depth pass для 6 целей измерена; других stencil consumers в Source/Game нет.
- Curved silhouette могут давать лёгкий stair-step на 1510×924 (1px, без AA); при включении TSR/AA в другом профиле поведение не проверялось.
- Preview CutSurface/Damage/Oxidation — explicit PREVIEW_ONLY art controls; не подключены к физическим полям (кроме явного caller-значения Oxidation); SLICE cap не имеет trustworthy surface metadata → cut surface остаётся preview.
- Foliage profile меняется только при следующем ActivateSpawnGrove/respawn; runtime mid-session rebuild не реализован. WPO wind не добавлялся.
- `MI_Rock_01/05` warning (внешний пак) остаётся в backlog.
- GPU pass timings через UE profiler/Insights не получены: `stat gpu` + `get_stat_group_values("GPU")` вернул «no registered stats» для STATGROUP_GPU; доступные SceneRendering/RHI stats — это CPU renderer/stats-thread cycle timings и счётчики, не GPU timestamps. Предоставлены реальные frame-time, thermal/VRAM, SceneRendering/RHI counters; это ограничение evidence, не подмена nullrhi.

## 8. Следующий bounded gate (предложение)

TERRALAB-VISUAL-3: (1) геометрически мягкий переход Granite/Loam через visual trim/decal strip или mesh clip без изменения collision/physics identity; (2) normal-based crease/anti-aliased outline опционально через тонкий stencil/quality knob с A/B измерением; (3) подключение authoritative SPF/SAR state adapter к preview-параметрам (CutSurface/Damage/Oxidation) после появления источника; (4) foliage low/base/high профили с A/B замером и, при необходимости, WPO wind experiment; (5) полноценный UE Insights/GPU profiler профиль pass-стоимости на 30-секундных окнах. Массовый PCG, visual governor integration и physical fixes — вне scope.
