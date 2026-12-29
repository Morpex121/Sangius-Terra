# TERRALAB-VISUAL-TREE-1 — Trees & Foliage Readability

Дата: 2026-12-16. Bounded visual gate в существующей TerraLab (L_TerraLab), real D3D12 RHI, RTX 3060 Laptop 6 GB.
Художественная приёмка — владельцем; отчёт фиксирует технический результат.

## 1. Контекст и границы
- Initial HEAD: `b9e1895d` (TERRALAB-VISUAL-2). Final implementation HEAD: см. snapshot/Tests лог.
- Не трогались физика, SPF, SAR, terrain support, SPH, REST, governor, persistence, палитра MaterialId/CSV, collision/mass деревьев.
- Форма кроны изменена только в visual buffer (`SliceCanopy::FoldLeaves`), физический hull (`CompoundGeometry::MakeTreeCompound`) и все 50 вершин/6 кластеров/13 частей неизменны; CrownSilhouette проверяет budget 568 вершин / 124*3 тр. на кластер / top bound.

## 2. Что изменено
- Форма: `SliceCanopy::FoldLeaves` — 14 fold-вершин на кластер превращены в крупные асимметричные листовые лопасти (outward + tangential twist + vertical bias, random phase от центра кластера, Z clamped ≤ физического верха); нормали подняты к небу (`.80*Axis + .35*Out`) для cel-читаемости. Бюджет и counts не изменены.
- Материал листвы: `M_ST_GroveCanopy` переписан: природная палитра (тёмный cool-green → mid leaf green → тёплый sunlit lime, без кислотно-салатового), мягкая крупно-кластерная вариация + мелкие leaf-flecks вместо крупных camo-пятен; roughness 0.74; ambient fill 0.55. `MI_ST_Leafcrown` Tint (0.032,0.078,0.026), roughness 0.74. Деревья используют 3 существующих размера/фазы (H 445/535/670 + Yaw), единое семейство.
- Кора: `MI_ST_Acacia` Tint (0.048,0.031,0.021), roughness 0.62 — менее оранжевая, естественный коричневый.
- Ground cover возле дерева: не перерабатывался в этом гейте (сохранены 284 факт. инстанса в 3 батчах из VISUAL-2; шум чистый, травы не маркируются outline).
- Новый authoring-скрипт `tools/ue/terra_tree_style.py` (идемпотентно пересобирает M_ST_GroveCanopy + MI_ST_Leafcrown/MI_ST_Acacia).

## 3. Изменённые файлы/ассеты
- `Game/Source/Game/Levels/SliceCanopy.h`
- `Game/Content/SangiusTerra/Materials/Visuals/M_ST_GroveCanopy.uasset`
- `Game/Content/SangiusTerra/Materials/Visuals/MI_ST_Leafcrown.uasset`
- `Game/Content/SangiusTerra/Materials/Visuals/MI_ST_Acacia.uasset`
- `tools/ue/terra_tree_style.py`, `tools/ue/terra_tree1_capture.py`, `tools/ue/terra_tree1_perf.py`
- `Game/docs/TERRALAB-VISUAL-TREE-1.md`, `terralab-visual-gates.json`, `VISUAL-TECH-REGISTRY.json`

## 4. Скриншоты
Baseline: `Game/Saved/TerraVis/tree1_baseline/01_spawn.png ... 06_variants_wide.png`.
After: `Game/Saved/TerraVis/tree1_after/01_spawn.png ... 06_variants_wide.png`.
Камеры: crown close-up, tree mid, grove overview, forest, variants wide; look-at dot=1.0000.

## 5. Сборка / тесты / производительность
- Build: `C:/Temp/ue-runs/build-20261216-032245.log` Result: Succeeded.
- Tests: 31/31 Success RESULT=0 (`Game/Saved/Automation/run-20261216-032245/index.json`, `Game/Saved/Logs/Tests-20261216-032245.log`), includes CrownSilhouette (budget 568 / 124*3 per cluster / top bound) + 30 VISUAL-2 regressions; errors=0.
- Quick real-RHI perf (`tree1_perf_after.json`, 5 s warmup + 30 s per view, same harness as VISUAL-2): overview p50=18.13 / p95=22.58 ms (n=1577), grove p50=17.01 / p95=22.49 ms (n=1701). Baseline = VISUAL-2 after: overview 18.28/23.98, grove 17.05/21.90 — within noise; p95 ≤22.58 ms (<33.3 ms). Full 5-view profile not repeated (honest scope: overview+grove).
- Blender 5.2 обнаружен (`C:/Program Files/Blender Foundation/Blender 5.2/blender.exe`); в этом гейте Blender-authored mesh не импортировался — folded-lobe форма сделана в существующем visual buffer. Следующий опциональный шаг TREE-1B: Blender low-poly leaf-cluster/leaf-card mesh как visual-only ассет без изменения физического hull.
