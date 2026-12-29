# TERRALAB-BLENDER-RD-2 — ASSET HANDOFF

Информация для владельца и соседней ветки LOD. **Только информация, не контракт и не архитектурные решения.**
Все ассеты — оригинальные визуальные R&D-прототипы, созданные процедурно в Blender 5.2. Внешние/платные ассеты не использовались.

## Общие свойства
- Единицы: метры, масштаб 1.0. Blender axes: +Z up; GLB экспортирован стандартно (+Y up), объект в экспорте с identity transform.
- Pivot: локальный origin = центр основания на земле (XY по центру bounds, min Z = 0). В `assets/RD2_assets.blend` объекты разложены по display-сетке; для использования сбросить `location=(0,0,0)`.
- Материалы: Principled BSDF без текстур/UV-карт (0 images, 0 textures во всех GLB), плоские природные палитры. Все ассеты полностью **opaque**; листовые карточки — двусторонние (`doubleSided=true` в GLB, `two_sided=True` в материалах), замкнутые solid-меши (камни, кора, ветви) — односторонние (`doubleSided=false`).
- **Физическая семантика и коллизия не назначены**: это visual-only ассеты; нет collision/BodySetup/MaterialId/mass/physics, нет production-спавнеров, карты не менялись, в UE не импортировались (UE preview NOT RUN).
- Вершины/треугольники: указаны и Blender mesh (`blender_verts`/`blender_tris`), и рендер-данные GLB (`export_render_verts`/`export_tris`); последние больше из-за плоских нормалей (split corners на гранях/карточках).

## Ассеты (13)

| Asset | Family | Dims X×Y×Z, m | Blender v/t | GLB render v/t | Mat slots | Two-sided | Seed / generator |
|---|---|---|---:|---:|---:|---|---|
| `RD2_Fern_Sword` | Understory | 1.46 × 1.38 × 0.65 | 1716 / 1408 | 3476 / 1408 | 4 | yes (cards) | 101 / `build_fern(sword)` |
| `RD2_Fern_Lady` | Understory | 1.53 × 1.74 × 0.44 | 1968 / 1584 | 3936 / 1584 | 4 | yes (cards) | 203 / `build_fern(lady)` |
| `RD2_Broadleaf_Hosta` | Understory | 1.22 × 1.37 × 0.40 | 495 / 738 | 639 / 738 | 4 | yes (cards) | 301 / `build_hosta` |
| `RD2_Broadleaf_Dock` | Understory | 0.94 × 0.97 × 0.52 | 385 / 574 | 497 / 574 | 4 | yes (cards) | 402 / `build_dock` |
| `RD2_Shrub_Hazel` | Shrubs | 1.33 × 1.40 × 1.45 | 3384 / 3828 | 8150 / 3828 | 4 | yes (cards) | 501 / `build_hazel` |
| `RD2_Shrub_Buckthorn` | Shrubs | 0.88 × 0.99 × 1.48 | 4428 / 4544 | 10276 / 4544 | 4 | yes (cards) | 602 / `build_buckthorn` |
| `RD2_Shrub_Juniper` | Shrubs | 2.73 × 2.29 × 0.84 | 4216 / 2912 | 7608 / 2912 | 4 | yes (cards) | 703 / `build_juniper` |
| `RD2_Rock_Boulder` | Rocks | 1.27 × 1.11 × 0.81 | 109 / 214 | 472 / 214 | 3 | no (closed solid) | 801 / `build_boulder` |
| `RD2_Rock_Shale` | Rocks | 1.20 × 0.91 × 0.30 | 177 / 338 | 836 / 338 | 3 | no (closed solid) | 902 / `build_shale` |
| `RD2_Rock_Cobble` | Rocks | 0.30 × 0.30 × 0.17 | 90 / 176 | 402 / 176 | 2 | no (closed solid) | 1003 / `build_cobble` |
| `RD2_Rock_Chip` | Rocks | 0.18 × 0.17 × 0.11 | 57 / 110 | 250 / 110 | 2 | no (closed solid) | 1104 / `build_chip` |
| `RD2_Deadwood_Branch` | Deadwood | 1.90 × 0.89 × 0.36 | 212 / 360 | 212 / 360 | 3 | no (closed solid) | 1201 / `build_branch` |
| `RD2_Deadwood_Stump` | Deadwood | 1.44 × 1.44 × 0.63 | 179 / 323 | 212 / 323 | 4 | no (closed solid) | 1302 / `build_stump` |

Totals: 13 assets; Blender 17416 verts / 17109 tris; GLB render data 36966 verts / 17109 tris.

### Заметки по семействам / силуэту
- **RD2_Fern_Sword** (Understory): Upright vase sword fern, cool deep-green pinnae, 11 arching fronds. Материалы: RD2_Fern_Stem, RD2_Fern_Deep, RD2_Fern_Green, RD2_Fern_Tip.
- **RD2_Fern_Lady** (Understory): Low spreading lady fern, brighter young tips, 12 arching fronds. Материалы: RD2_Fern_Stem, RD2_Fern_D_Light, RD2_Fern_D_Mid, RD2_Fern_D_Young.
- **RD2_Broadleaf_Hosta** (Understory): Blue-green hosta rosette, broad folded/wavy ovate leaves + light midrib. Материалы: RD2_Hosta_Green, RD2_Hosta_Blue, RD2_Hosta_Vein, RD2_Hosta_Deep, RD2_Hosta_Stem.
- **RD2_Broadleaf_Dock** (Understory): Upright wild dock rosette, crinkled olive leaves, reddish petioles. Материалы: RD2_Dock_Green, RD2_Dock_Deep, RD2_Dock_Vein, RD2_Dock_Stem.
- **RD2_Shrub_Hazel** (Shrubs): Multi-stem vase hazel, broad ovate leaves, 6 stems + arching twigs. Материалы: RD2_Hazel_Bark, RD2_Hazel_Leaf0, RD2_Hazel_Leaf1, RD2_Hazel_Leaf2.
- **RD2_Shrub_Buckthorn** (Shrubs): Upright twiggy buckthorn, narrow sage/silver leaves. Материалы: RD2_Buckthorn_Bark, RD2_Buckthorn_Leaf0, RD2_Buckthorn_Leaf1, RD2_Buckthorn_Leaf2.
- **RD2_Shrub_Juniper** (Shrubs): Low spreading juniper, blue-green needle sprays on 4 main stems. Материалы: RD2_Juniper_Bark, RD2_Juniper_Leaf0, RD2_Juniper_Leaf1, RD2_Juniper_Leaf2.
- **RD2_Rock_Boulder** (Rocks): Moss-backed broken boulder, chipped facets, ~1.3 m wide. Материалы: RD2_Rock_Grey, RD2_Rock_Warm, RD2_Rock_Moss.
- **RD2_Rock_Shale** (Rocks): Layered tilted shale outcrop, 4 overlapping fractured slabs. Материалы: RD2_Shale_Slate, RD2_Shale_Warm, RD2_Shale_Moss.
- **RD2_Rock_Cobble** (Rocks): Rounded river cobble, soft facets, warm/cool face variation. Материалы: RD2_Cobble_Grey, RD2_Cobble_Warm.
- **RD2_Rock_Chip** (Rocks): Small angular rock fragment / scree chip. Материалы: RD2_Chip_Pale, RD2_Chip_Dark.
- **RD2_Deadwood_Branch** (Deadwood): Fallen weathered branch with forks, snapped splintered ends. Материалы: RD2_Deadwood_Bark, RD2_Deadwood_BarkLight, RD2_Deadwood_Heart, RD2_Deadwood_Moss.
- **RD2_Deadwood_Stump** (Deadwood): Old broken stump with jagged heartwood top, buttress roots, moss. Материалы: RD2_Deadwood_Bark, RD2_Deadwood_BarkLight, RD2_Deadwood_Heart, RD2_Deadwood_Moss.

## Наблюдения TREE-1B (передаются как известные исходные данные, не исправлялись)
- 6 overlay-компонентов на дерево; +18 draw calls/components для трёх деревьев; 436 tris и 1308 render verts на один cluster; 1 слот материала на компонент.
- Это **не подтверждает масштабируемость на лес**; TREE-1B не переделывался, его fallback и интеграция не тронуты.
- Открытые вопросы TREE-1B (соответствие overlay после реального резания/отделения/загрузки и cooked build) остаются открытыми; данный Blender R&D их не закрывает.

## Предложения для соседней ветки LOD (только идеи, не контракт)
- Assets are delivered as single-object static GLBs with 1-6 material slots; adjacent LOD branch may decide merging/atlassing or per-distance representation without any contract change here.
- Leaf cards are opaque geometry (no alpha-mask textures); any LOD reduction can remove/simplify cards rather than rely on masked overdraw.
- Scattered shrubs/ferns are built as one mesh per asset; instancing decisions remain entirely with the LOD branch.
- Do not infer collision/physics semantics or budgets from these R&D prototypes; no LOD/HLOD/ISM/Nanite/culling work was performed in RD-2.

## Воспроизводимость и проверка экспорта
- Генераторы: `scripts/rd2_*.py`, `scripts/build_rd2_assets.py`; сид/параметры зашиты в вызовах и зафиксированы в `assets/manifest_assets.json`.
- Валидация: `scripts/validate_rd2.py` (открытие `.blend`, сверка имён/материалов/счётчиков, разбор GLB-заголовков/атрибутов). SHA-256 и размеры GLB — в `ASSET-HANDOFF.json`.
- Сцены/рендеры и контактные листы: `renders/scene/`, `renders/contact_sheets/`, `assets/RD2_scene.blend`.
