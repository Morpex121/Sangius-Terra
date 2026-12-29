# Полигон ~2км с зонами — карта ассетов (2026-11-24)

Решение владельца: площадка ~2км, зоны лес/река/озеро/горы/лава/пропы, всё через материалы.
БИБЛИОТЕКА владельца = 123 items (проверено пролисткой до конца, All products).
ПОЧТИ ВСЁ для зон УЖЕ OWNED — покупать ничего не надо. Владелец добавляет к проекту вручную.

## Зоны → OWNED ассеты (библиотека Fab)

### Лес — земля + трава над полом
- Земля/terrain материал: **Landscape Pro 2.0 Auto-Generated Material** (owned) ИЛИ
  **Material Builder for Voxel Landscape** (owned) ИЛИ **Stylized Surface Lite – Vertex Paint
  Layered Material UE5** (owned). Реальный ground-материал над полом.
- Трава: **FREE Stylized Foliage | Grass, Flowers & Plants** (owned) + **Graminea 01 - Tall Grass**
  (owned) + **Fern 03** / **Begonia 02** / **Vegetation** (owned).
- Деревья: **European Hornbeam**, **European Beech**, **HighPoly Tree Model**, **Chinese Banyan 01**,
  **Ficus Elastica 07**, **Paper Mulberry 01/02**, **Brousso Papyrifera 02** (owned) +
  **Tree Bark Material Pack** / **Bark 04 PBR** / **Bark Willow** / **Birch Bark Textures** (owned).
  В проекте уже: StyleHex Birch/Broadleaf (FREE Stylized Forest Sample owned).

### Река + озеро
- **Water Materials** (M_Lake/M_PondScum, owned) + **Procedural Sea Waves** (owned, волны).
  Река = M_Lake на river-mesh + волны; озеро = M_Lake. Fluid-поведение — фича 9.

### Горная зона
- **Icelandic Cracked Rock** (owned, импортирован) + **Environment - Rock Collection 04** (owned) +
  **Free Pack - Rocks Stylized** (owned) + **Monument Valley Desert Rock Tower 01** (owned) +
  **Old Broken Pillar** (owned). Большие CliffTower УБРАТЬ (фича 7); горы = камни/скалы с материалами.

### Лава
- **Free Stylized Lava Rock** (SM_Lava_Rock_* + M_Lava_Rock, owned, в проекте).
- **OXIDE // Reactive Corrosion Materials** (owned) — реактивные материалы (бонус).

### Зона отдельных объектов / окружения
- **Stylized Harvest Farm Environment**, **Ready Map Vol 2 - Bridge/Nature**, **Asian Canal
  Environment**, **Stylized Fantasy Architecture Set**, **Free Fantasy Ruins**, **Fantasy Desert
  Ruins**, **Maridalen Ruins**, **Ancient Corinth**, **Ancient Egypt Temple**, **The village well**,
  **Underground Tunnel**, замки/дома (Modular Fantasy Castle/Nightfall/Desert/Van Laarne/Kosava/
  Medieval House/Wooden House) — owned.
- Пропы: UNITY Fantasy Weapons / GanzSe Accessories / Stylized Dark Sword / Samurai Sword (owned).

### VFX (owned, бонус)
- **[18] Free Spells Niagara**, **Free Magic Niagara**, **Mayu's Orb VFX**, **Easy Shockwaves**,
  **Niagara Slash**, **Free Arrow Trail**, **Simple Lightning FX**, **Zap VFX**, **FX Variety Pack**,
  **Free Torch Fire**, **Sparks Embers**, **Fire Effect VFX**, **Anime Stars VFX** (owned).

## НЕ брать (verdict memory)
- Stamina System (конфликт канон regen), Health/Shield/DBNO (свой HealthComponent),
  Interaction/Pathfinding (later), Omni NPC/Companion Drone (skip), NWIRO/StudioTwin/VibeUE
  (AI-дубли нашего MCP стека).

## Бесплатные материалы Fab — добавить и привязать к UMaterialData (VERIFIED free)
Поиск is_free=1, free проверен по кнопке листинга «Add to My Library» (= free; Add to cart/₺ = платный).
1. **Twinmotion Materials Pack** — a04e4f4e-f659-450a-8ec8-1d9cb234fe0a (Add to My Library, VERIFIED).
   Широкая библиотека поверхностей (ground/rock/wood/metal) — привязать ко многим профилям.
2. **Metal Material Pack PBR** — ec4b0dc8-37f4-41b9-913b-8cc84b4664bf (Add to My Library, 5.0★).
   Metal-визуал (накал/плавление).
3. **Lava Material** — 5e33497a-2af8-40d0-8e0e-bc3186954344 (Add to My Library). Течение лавы/molten.
4. **Grass Material Pack** — d42c8d0d-a8f0-48b7-93d8-eff2bc266446 (is_free). Ground-трава (лес).
5. **Stylize Material V4** — c95535e6-441f-45bf-9bfd-95e31d38806a (is_free). Стилизация под арт.
6. **029_Cracked-Concrete** — 57b5df82-c693-4f01-8ca6-8dba182a87f3 (is_free). Stone/concrete.
Привязка: визуальный материал -> UMaterialData профиль (Wood/Metal/Stone/Water/Ice/Lava),
физика из профиля (канон §5), материал = внешний вид. Владелец добавляет, агент привязывает.

## Advanced Landscape Auto Material (владелец добавляет, система, 5.0★, УЖЕ в библиотеке)
Procedural Systems. Для фичи 10 (2km полигон terrain) + фича 9 (вода):
- 4 процедурных слоя Base/Intermediate/Cliff/Top — авто-текстурирование по SLOPE/HEIGHT
  (реалистичное распределение: трава плоско/камень склоны/снег вершины) -> ландшафт зон.
- Water material (animated foam/waves/displacement) -> река/озеро.
- PCG spawner (кусты/камни/деревья) -> лес/горы.
- Mesh blending triplanar + procedural snow/moss -> камни вписаны в ландшафт.
- Realistic blending (height/normal/noise), triplanar cliff (без stretching), clean commented graph.
Изучить граф, интегрировать для реалистичного распределения материалов на terrain.

## Добавлено владельцем (кроме забракованных)
Advanced Landscape Auto Material + Substance Materials Wood (e43ac011) + Advanced Realistic Glass
(da1e2508) + Grass Material Pack (d42c8d0d) + Megascans (фотореализм по категориям).
ЗАБРАКОВАНЫ (low-poly, НЕ использовать): Ultimate Rocks Collection (ee920b66), Stylize Material V4
(c95535e6). Планка качества: high-poly/реализм.

## Реализация
- Layout ~2км (новая карта L_Polygon или расширенный L_TestRoom): зоны разнесены, terrain/grass
  над полом, river/lake water+волны, mountain rocks, lava, props-zone. ВСЁ UMaterialData-профили.
- Ассеты добавляет владелец вручную (Add to Project); агент подключает когда появятся.
- Координация: сессия 63e01f47 (PlayRoomGameMode) после GC/фич 6-9.
- ДОБАВЛЯТЬ извне НЕ требуется — всё в библиотеке. (Forest Terrain 8a8981c4 free опционально,
  но Landscape Pro 2.0 / Voxel Landscape уже owned.)

## НОВЫЕ АССЕТЫ владельца 2026-11-24 (планка high-poly/реализм)
- **Advanced Landscape Auto Material** (система, owned, владелец добавит): 4 процедурных слоя
  Base/Intermediate/Cliff/Top — авто-текстурирование terrain по SLOPE/HEIGHT (трава плоско /
  камень склоны / снег вершины). ИСПОЛЬЗОВАТЬ для ландшафта зон полигона (лес/земля/горы).
  Water material animated foam/waves/displacement -> река/озеро (визуал фичи 9). PCG spawner
  кусты/камни/деревья -> лес/горы. Mesh blending triplanar + procedural snow/moss. Изучить граф
  (commented/clean), интегрировать реалистичное распределение материалов на terrain.
- **Паки для пулов фичи 11 (4402)**: Substance Materials Wood (Wood->), Advanced Realistic Glass
  (Crystal/Gem->), Grass Material Pack (Soil->), Megascans (фотореализм). Обогатить Twinmotion-пулы.
- **НЕ ИСПОЛЬЗОВАТЬ (забракованы low-poly)**: Ultimate Rocks Collection, Stylize Material V4.
- Приоритет: после волны 2 (fluid+4402). Фича 10 2km полигон с landscape auto-material.