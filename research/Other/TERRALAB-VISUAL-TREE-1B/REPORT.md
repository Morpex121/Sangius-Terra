# TERRALAB-VISUAL-TREE-1B — Blender R&D / visual-only UE integration

Дата: 2026-12-16. Ветка/изолированный worktree: `terralab/visual-tree-1b` в `C:/Users/Hasee/Desktop/projekt/Game-Tree1B`, начальный HEAD `9058f15d` (TERRALAB-VISUAL-TREE-1). Коммиты ветки: `c8853c4e` (source + Blender lab), `8348a684` (asset/materials/renders/perf/screenshots), `ca2cbfff` (report/evidence/gates); финальное состояние — HEAD ветки. Общий checkout `C:/Users/Hasee/Desktop/projekt/Game` не переключался и не изменялся; shared project settings не трогались.

**Итог:** **BLENDER R&D PASS** · **UE INTEGRATION PASS** (технически; художественная приёмка остаётся за владельцем).

## 1. Проверка инструментов и изоляция

- Blender MCP: не найден/недоступен (TCP 127.0.0.1:9876 false, MCP-инструмента Blender в сессии нет); использован локальный Blender CLI `C:/Program Files/Blender Foundation/Blender 5.2/blender.exe` (фактически запущен).
- Monolith MCP: доступен (editor HTTP 127.0.0.1:9316, v0.24.0, UE 5.8); использован для импорта ассета, material script, PIE-снимков/замера и statistics API. Работа велась в отдельном worktree, чтобы не занимать общий checkout; build/test — worktree-локальным раннером `tools/ue/build_ue_tree1b.ps1` (те же параметры, что `build_ue.ps1`).
- Исходный `.blend`, экспорт, скрипты, рендеры и снимки лежат в `Game/docs/TERRALAB-VISUAL-TREE-1B/` этой ветки. Внешние/платные ассеты не использовались.

## 2. Blender R&D (2–3 варианта, одинаковый свет/камеры)

Воспроизводимый скрипт: `blender/scripts/build_render_tree1b.py` (Cycles CPU 32 samples, 640×400, AgX). Артефакты: `blender/TREE1B_leafclusters.blend`, `blender/exports/*.glb`, `blender/renders/*.png`, контактный лист `blender/renders/tree1b_variants_contact_sheet.png`.

| Вариант | Что это | Tris | Решение |
|---|---|---:|---|
| `A_LobedVolume` | 10 деформированных ico-лобастов | 200 | отклонён: на mid/far читается как куча зелёных low-poly камней |
| `B_LeafRosettes` | 7 суб-кластеров + crown-cap (12 up + 36 lid) = 218 diamond leaf cards | 436 | **выбран**: рваный листовой силуэт, читаемость на close/mid/far, природная палитра без acid/camo |
| `C_Hybrid` | 6 деформированных ico-ядер + 96 внешних leaf cards | 312 | отклонён: «каменные» ядра проглядывают на mid-плане, rosettes цельнее |

`B_LeafRosettes`: 872 исходных verts / 436 tris; GLB (flat normals) = 1308 render verts / 436 tris / один primitive; габариты 2.16×2.23×0.883 м; в `.blend` 5 природных тонов (deep/mid/leaf/sun/olive), в GLB один материал `Leaf_mid` (в UE всё bind к существующему `MI_ST_Leafcrown`). Bounds не выходят за габариты прототипа после добавления crown-cap.

## 3. UE-интеграция (visual-only, проверяемый fallback)

- Изолированное визуальное пространство: один ассет `Game/Content/SangiusTerra/VisualTreeLab/SM_ST_LeafRosettes_B.uasset` (static mesh, collision удалена, Nanite disabled, 1 слот материала → 1 секция; auto-created helper-материалы импорта удалены). Импорт: `tools/ue/terra_tree1b_import.py`.
- Материал: существующий `MI_ST_Leafcrown`/`M_ST_GroveCanopy` (пересобран с `two_sided=True` для односторонних leaf cards; новые материалы/семантика MaterialId не вводились). Кора `MI_ST_Acacia` не менялась по смыслу (пересохранена стиль-скриптом).
- Runtime: `TreeCanopyOverlay::TryAttach` вызывается в `SpawnProceduralTree`; создаёт 6 `UStaticMeshComponent` детей у root PMC, каждый — `NoCollision`, `bGenerateOverlapEvents=false`, `CanEverAffectNavigation=false`, `SimulatePhysics=false`, `EnableGravity=false`, `bUseAsOccluder=false`, attach к root, материал `MI_ST_Leafcrown`. Компоненты вписываются в AABB соответствующих физических crown-частей (не выходят за габариты актёра). Скрываются только 6 визуальных crown-секций PMC (`SetMeshSectionVisible(false)`); hull'ы, масса, 13 частей, регистрация `SliceRouter`, срезы не менялись.
- Fallback: CVar `ST.Tree1B.CrownOverlay=0` (или отсутствие asset/material) → overlay не создаётся, 6 секций TREE-1 folded-lobe остаются видимыми. Selective outline stencil переносится и на overlay-компоненты в `StTerrainLabTargets.cpp`.
- Затронутые исходники: `Game/Source/Game/Levels/TreeCanopyOverlay.h/.cpp`, `TreeCanopyOverlayTests.cpp`, `Levels/MaterialLabSliceBody.cpp` (include + вызов), `Terrain/StTerrainLabTargets.cpp` (stencil child); `Levels/SliceCanopy.h` и `Runes/CompoundGeometry.*` не менялись относительно TREE-1.
- SPF/SAR/physics/SPH/REST/governor/collision/save/payer/rune/terrain support не затронуты.

## 4. Before / after (реальный D3D12 RHI, одинаковые камеры)

- Before (TREE-1 final): `screenshots/before/01_spawn.png … 06_variants_wide.png` (копия `Game/Saved/TerraVis/tree1_after` из общего checkout).
- After (TREE-1B): `screenshots/after/01_spawn.png … 06_variants_wide.png` (PIE в worktree, `HighResShot`, `look-at dot=1.0000` во всех 6 кадрах, лог `Game/Saved/Logs/Game.log`).
- Контактный лист: `screenshots/tree1b_before_after_contact_sheet.png` (baseline слева / after справа; 6 пар: spawn, tree_mid, crown_close, grove_overview, forest_trees, variants_wide).
- Кадры не ретушировались. Визуально: крона стала листовой (рваный силуэт, читаемые leaf cards, природные зелёные тона), камуфляжные «зелёные камни» ушли; на части ракурсов у самой верхушки может оставаться минимальный кончик ствола — зафиксировано как ограничение low-poly card-подхода.

## 5. Тесты и физическая неизменность

- Build: `Game/Saved/TerraVis/logs/build-20261216-041846.log` → `Result: Succeeded` (копия `build_20261216-041846.log`).
- Tests: **41/41 Success, RESULT=0** (`Game/Saved/Automation/run-20261216-041846/index.json`, `Game/Saved/Logs/Tests-20261216-041846.log`; копии `tests_index_20261216-041846.json`, `tests_20261216-041846.log`).
  - Новый `Game.Levels.TreeCanopyOverlayVisualOnly`: fallback CVar 0 → 0 overlay, 6 видимых crown-секций; CVar 1 → 6 overlay-компонентов, hiddenCrown=6, trunk+limbs 7 секций видимы, все NoCollision/no overlaps/no physics/no nav, asset в `/Game/SangiusTerra/VisualTreeLab/`, материал `MI_ST_Leafcrown`, `SliceRouter::IsCompound=true`, масса 414.343 кг совпадает с fallback, actor extent `(175.2,182.0,269.5)` совпадает с fallback.
  - TREE-1/VISUAL-2 регрессии (32) + физические compound-тесты: `CrownSilhouette` (568 вершин, top bound; 4 высоты), `CompoundMassSum`, `CrownMassCalibrated`, `CutAtBaseKeepsCrown`, `CutThroughCrownOnly`, `CompoundLedger`, `VertexBudget`, `CrownIsClustered`, `SliceContinuation`, `MaterialLabTreeVisibleAndHittableAtSpawn` — все Success, errors=0.
  - Примечание окружения: свежий worktree не содержал untracked/ignored внешние content-паки; для двух существующих terrain-тестов (`InstancesIsmCounts`, `StyleWireFallback`) созданы read-only directory junctions на `HighPoly_Tree_Model`, `Advanced_Auto_Material`, `Rock_Collection_04` из основного checkout (не копировались в ветку и не изменялись). После этого оба теста Success.

## 6. Производительность (реальный RHI, RTX 3060 Laptop 6 GB)

Harness: `tools/ue/terra_tree1_perf.py`, 5 s warmup + 30 s на вид, overview+grove, те же anchors/настройки/железо, что TREE-1. Baseline — TREE-1 final (`perf_tree1_baseline.json`), after — `perf_tree1b_after.json`:

| View | Baseline TREE-1 p50 / p95 (ms) | TREE-1B p50 / p95 (ms) | n | p99 / max | >33.3 ms |
|---|---|---|---:|---|---:|
| overview | 18.13 / 22.58 | **16.66 / 18.18** | 1760 | 19.15 / 61.82 | 1 |
| grove | 17.01 / 22.49 | **16.66 / 18.42** | 1750 | 21.79 / 37.96 | 2 |

Цель p95 < 33.3 ms выполнена с запасом; значимой деградации относительно TREE-1 нет. Промежуточный импорт с 5 материал-слотами давал overview p95 27.13 ms; консолидация GLB в один primitive/один слот сняла лишние draw-секции, финальные цифры выше. Это 2-view быстрый замер, не полный 5-view профиль VISUAL-2.

Геометрия/стоимость:
- На один crown-компонент: **1308 render verts, 436 tris** (плоские нормали разбивают 218 leaf cards). 6 компонентов на дерево = 7848 verts / 2616 tris; 3 дерева в сцене = **23 544 verts / 7 848 tris**, **+18 StaticMeshComponents/draw calls** (по 1 секции на компонент).
- Материал — opaque two-sided cel (`M_ST_GroveCanopy`), opacity mask отсутствует → **masked overdraw cost = 0 / N/A**; leaf cards дают обычный opaque overdraw, отдельного GPU-замера нет.
- Settled single-frame SceneRendering/RHI (Monolith `get_stat_group_values`, grove anchor, не усреднено по кадрам): TotalSceneRenderingTime 11.08 ms, MeshDrawCalls 830, BasePassDrawTime 0.051 ms, ProjectedShadowDrawTime 0.189 ms, LightingDrawTime 0.316 ms, TranslucencyDrawTime 0.087 ms, InitViews 0.300 ms, RenderFinish 0.302 ms; RHI: RHIDraws 1349, RHIPrimitives 69584, RHIVertices 125072. GPU per-pass timestamps недоступны (`STATGROUP_GPU` пуст) — не выдумывались; frame-time/thermal выводы ограничены этими счётчиками.

## 7. Ограничения

- Художественная приёмка владельцем не выполнялась; PASS по интеграции — технический.
- Крона — low-poly leaf cards без текстур/alpha и без WPO-ветра; на отдельных ракурсах у верхушки виден минимальный торец ствола.
- Проверка только в PIE (editor in-viewport), не в cooked build; полный 5-view perf не повторялся.
- Fallback-путь проверен CVar-переключателем; отсутствие ассета покрыто кодом (Warning + сохранение TREE-1 секций), но не ломалось намеренно в финальном прогоне.
- Ветка не мержилась в master; следующий шаг/расширение на весь лес не выполнялось.

## 8. Реальные пути артефактов

Все пути относительно `C:/Users/Hasee/Desktop/projekt/Game-Tree1B/`:
`Game/docs/TERRALAB-VISUAL-TREE-1B/REPORT.md` (этот файл), `blender/`, `screenshots/`, `perf_tree1_baseline.json`, `perf_tree1b_after.json`, `build_20261216-041846.log`, `tests_20261216-041846.log`, `tests_index_20261216-041846.json`; исходники/ассеты — см. §3; CVar/метаданные — `Game/docs/terralab-visual-gates.json`, `VISUAL-QUALITY-KNOBS.json`, `VISUAL-TECH-REGISTRY.json`.
