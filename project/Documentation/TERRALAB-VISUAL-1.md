# TERRALAB-VISUAL-1 — Material Presentation & Artistic Identity

Дата: 2026-12-16. Гейт: один визуальный вертикальный срез TerraLab, реальный RHI (UE 5.8.4, RTX 3060 Laptop 6 GB, L_TerraLab).
Фокус среза: стартовая площадка/роща, материальная читаемость объектов, согласованное освещение и стилизация.

## 1. Результат

Существующая TerraLab (L_TerraLab) приведена к единому полуреалистичному аниме-стилю без новой карты и без изменения физики:
- добавлен контролируемый post-process контур/тональная стилизация (M_ST_CelPostProcess + unbound PPV);
- освещение получило тёплый ключевой и холодный заполняющий свет, цветокоррекцию и смягчённый туман;
- земля лесной зоны перестала рисоваться растянутой корой (M_ST_GroveBark: terrain ground mode);
- наземный покров рощи переведён с шумных alpha-card StyleHex на процедурные low-poly blades + двухстороннее cel-семейство M_ST_GroveFoliage (MI_ST_GroveGrass/Flower/Bush), 3 ISM-батча, без коллизии;
- минералы семейства M_ST_GroveMineral получили читаемое различие: Granite — светлый холодный камень, Basalt — тёмный угольный, Copper — тёплый металл с более острым бликом;
- пост-процесс и шейдеры не зависят от SPF/SPH/SLICE/governor; физические решатели, контракты, коллизии и terrain support не изменялись.

## 2. Baseline: зафиксированные недостатки

Скриншоты до: `Game/Saved/TerraVis/vis1_baseline/01_spawn.png` … `07_overview.png` (тот же набор камер, look-at dot = 1.0000).
Фактические дефекты:
1. Лесная/береговая земля использовала Acacia (M_ST_GroveBark) как terrain material → на плоскости читалась растянутая древесная текстура («доски») вместо лесной подстилки.
2. Ground cover StyleHex (masked atlas) рассыпался чёрным/жёлтым dither-шумом; цветы выглядели плоскими жёлтыми пятнами.
3. Granite и Basalt визуально почти не различались (оба светло-серые), Copper — матовый оранжевый; отсутствовала металлическая читаемость.
4. Не было контурной обводки и целостного cel-тона; объекты сливались с фоном, горизонт и рельеф плохо читались.
5. Освещение плоское: белый ключевой свет без цветового разделения, увеличенный туман (density 0.02), нет post-process объёма/цветокоррекции.
6. Материальный переход Granite/Loam остаётся треугольным (секции по доминирующей зоне, GEN-2j) — известное ограничение, геометрия/коллизии не менялись.

## 3. Художественные решения

- Полуреалистичная аниме-стилизация: дискретные цветовые рампы уже существующих Grove-мастеров (Bark/Canopy/Mineral/Meadow) + экранный контур, без фотореализма и без generic fantasy.
- Контур: post-process Sobel-lite по SceneDepth (силуэты/разрывы) и яркости (складки), цвет тёмный индиго `OutlineColor`, сила 0.55/0.16; глобальная luminance-бандинг-полоса отключена (`BandStrength=0`), т.к. на небе/рельефе давала грязные полосы — cel-читаемость даёт материал, а не глобальная постеризация.
- Свет: солнце тёплое (255,244,224, intensity 8.2), холодный fill (180,200,255, 1.4, без теней), SkyLight 0.9, fog density 0.009 / height falloff 0.28 / max opacity 0.85.
- Цветокоррекция PPV: saturation 1.10, contrast 1.06, тени в холод (0.97,0.995,1.035), света в тепло (1.025,1.005,0.975), bloom 0.28, vignette 0.22, AO 0.65/120, motion blur/grain/lens flare = 0.
- Материалы: параметрические семейства + MI; никаких 5286 ручных материалов. Granite Tint (0.082,0.095,0.115) R0.58; Basalt (0.013,0.019,0.030) R0.52; Copper (0.78,0.32,0.10) R0.26 M0.70.
- Растительность: один параметрический мастер M_ST_GroveFoliage (two-sided, opaque, InstancedStaticMeshes usage flag) + 3 MI; процедурный меш травы из существующего StTerrain style builder (общий с world scatter), ширина/высота/плотность подобраны под масштаб рощи; StyleHex оставлен fallback без рендера.

## 4. Изменённые исходники и ассеты

Исходники:
- `tools/ue/terra_visual_style.py` (новый) — идемпотентно авторит `M_ST_CelPostProcess`, `M_ST_GroveFoliage`, `MI_ST_GroveGrass/Flower/Bush`, обновляет `M_ST_GroveBark` (ground mode).
- `tools/ue/terra_visual_scene.py` (новый) — параметры MI mineral, свет/туман/PPV в `L_TerraLab`, сохранение карты.
- `tools/ue/terra_visual_capture.py` (новый) — сопоставимые RHI PIE кадры (7 якорей, проверка look-at) и замер frame time.
- `Game/Source/Game/Terrain/StTerrainLabTargets.cpp` — ground cover рощи: процедурные blades + MI-материалы, ширина/плотность, fallback StyleHex; физика/коллизии не тронуты.
- `Game/Source/Game/Terrain/StTerrainStyleMeshAsset.cpp` — grass style mesh получает `MI_ST_GroveGrass` (world scatter и роща используют один cel-материал).
- `Game/docs/VISUAL-TECH-REGISTRY.json` (новый), этот отчёт.

Ассеты (`/Game/SangiusTerra/Materials/Visuals`):
- новые: `M_ST_CelPostProcess.uasset`, `M_ST_GroveFoliage.uasset`, `MI_ST_GroveGrass.uasset`, `MI_ST_GroveFlower.uasset`, `MI_ST_GroveBush.uasset`;
- изменённые: `M_ST_GroveBark.uasset`, `MI_ST_Granite.uasset`, `MI_ST_Basalt.uasset`, `MI_ST_Copper.uasset`;
- карта: `Game/Content/SangiusTerra/L_TerraLab.umap` (DirectionalLight, TerraFillLight, SkyLight, ExponentialHeightFog, TerraCelPostProcess; GameMode override сохранён).

## 5. Физические визуальные состояния — направление

Визуальный слой читает только существующий фасад состояния (`UMaterialStateComponent` / `FMaterialProfile`, `MaterialId` через `UMaterialVisualResolver`) и никогда не пишет физические поля.

| Состояние | Авторитетные данные | Визуальный драйвер | Статус в срезе |
|---|---|---|---|
| Обычное твёрдое | MaterialId, Composition | MI_ST_* / Grove-семейство + cel PP | реализовано визуально |
| Нагретое | Temperature_K | blackbody ramp 800–1800 K (MatPresBlackbody), эмиссия без смены формы | существующий путь MaterialStatePresentationComponent |
| Накалённое | Temperature_K | EmissiveColor/Strength по T, тот же контур/PP | существующий путь |
| Частичное плавление | Phase, SolidFraction | SetMolten(fraction): lava skin >0.5, presentation-only slump; для SLICE carrier объём сохраняется | существующий путь |
| Жидкое | Phase==Liquid, Density | SetFluid: spread/sag + flow Niagara по вязкости | существующий путь |
| Замерзание | freezable, T, SolidFraction | SetFrozen: frost scale + ice override >0.5 | существующий путь |
| Горение | bIsBurning, RemainingFuelSeconds | fire Niagara по bounds + char tint; burnout collapse | существующий путь |
| Разрушение | SLICE composition/identity | куски наследуют MaterialId/MI; направление: damage/cut параметры на том же мастере | направление, не реализовано |
| Поверхность среза | состав части, cap-секция | направление: параметр CutSurface (свежий внутренний тон/roughness) через MI/MID; preview-only, не физика | направление, следующий гейт |
| Oxidation/combustion state | OxidationLevel (поле профиля) | направление: маппинг в roughness/tint/char параметры; без выдуманных значений | направление, preview-only |

Независимость от SPF: новые материалы и пост-процесс не включают SPH/SLICE/governor и не зависят от их структур; C++-правка только в визуальном спавне наземного покрова. Будущий SPF-адаптер сможет писать те же поля профиля/фасада без переработки шейдеров.

## 6. Производительность (реальный RHI, RTX 3060 Laptop)

Метод: реальные интервалы Slate post-tick (`time.perf_counter`), PIE окно в фокусе, Lumen GI/reflection выключены проектными CV (0/0), сцена L_TerraLab, камера overview; nvidia-smi для VRAM.

| Прогон | n | p50 ms | p95 ms | max ms |
|---|---|---|---|---|
| baseline 1 (vis1_baseline) | 456 | 17.23 | 20.66 | 55.23 |
| baseline 2 (vis1_baseline) | 409 | 18.59 | 24.32 | 65.02 |
| after draft (PP+outline first) | 466 | 16.86 | 19.99 | 52.77 |
| after final (vis1_after) | 446 | 17.67 | 20.75 | 56.53 |

p95 ≤ 33.3 ms выполнен с запасом; итог в пределах шума baseline. VRAM в PIE after: 3508 MiB занято GPU (nvidia-smi, 20 сэмплов, includes editor), лимит 6144 MiB. NullRHI/preview не использовались как визуальное доказательство.

Сборка C++: `C:/Temp/ue-runs/build-20261215-230428.log` Result: Succeeded; финальная сборка+тесты `C:/Temp/ue-runs/build-20261216-000531.log` Result: Succeeded.
Regression tests: 20/20 Success, RESULT=0 (`Game/Saved/Automation/run-20261216-000531/index.json`, `Game/Saved/Logs/Tests-20261216-000531.log`):
MaterialZonesResolve, MaterialSectionsPerZone, InstancesIsmCounts, InstancesNoCollision, InstancesBudget, StyleMeshBudgets, StyleMeshDeterminism, StyleMeshValid, StyleMeshBounds, StyleWireGrassTris, StyleWireTreeTris, StyleWireBudget, StyleWireNoCollision, StyleWireFallback, LabRuneTargets, LabRuneLake, ChunkDeterminism, GroveVisualContract, MaterialVisualResolver, MasterMaterialCompiles. Warnings в Instances*/Lab*/StyleWire* — предсуществующие (3–14 на тест), новых ошибок нет.

## 7. Скриншоты

Baseline: `Game/Saved/TerraVis/vis1_baseline/01_spawn.png` … `07_overview.png`.
After: `Game/Saved/TerraVis/vis1_after/01_spawn.png` … `07_overview.png`.
Камеры идентичны (скрипт `tools/ue/terra_visual_capture.py`), все look-at dot = 1.0000 в логе `Game/Saved/Logs/Game.log`.

## 8. Известные ограничения

- Граница зон Granite/Loam остаётся треугольно-пилообразной: секции и коллизии GEN-2j не менялись; визуальный blend между двумя материалами требует отдельного решения (vertex blend/декаль/бордюр) без изменения collision-контракта.
- Глобальный post-process luminance-бандинг отключён; cel-эффект обеспечивается материал-рампами + контуром. Нет normal-based crease outline и объектно-селективного CustomDepth/Stencil.
- Тонкие blade-меши получают 1px контур, из-за чего вблизи трава выглядит графичной; нет ветра/анимации.
- Мировые scatter-камни (`MI_Rock_01/MI_Rock_05`) всё ещё пишут warning об отсутствии InstancedStaticMeshes usage flag — предсуществующая проблема вне среза; далёкие точки на горизонте частично от неё.
- Существующие физические visual states (нагрев/плавление/заморозка/горение) не перерабатывались; cut/oxidation preview не создавались.
- Замер frame time — одно 8-секундное окно; без GPU-профайлера по pass-стоимости пост-процесса.
- Изменения пост-процесса/света применены к карте L_TerraLab, а не к другим картам.

## 9. Следующий визуальный гейт (предложение)

TERRALAB-VISUAL-2: (1) мягкий переход материала плато Granite→Loam без изменения геометрии/коллизий; (2) селективный контур через Custom Depth/Stencil + нормальные рёбра, исключение тонкой травы/воды; (3) preview-состояния CutSurface/Damage/Oxidation на parametrized MI и подключение через существующий MaterialStatePresentationComponent; (4) 2–3 варианта foliage-сида и цветовые акценты цветов; (5) замер стоимости pass'ов GPU-профайлером и 30-секундные окна на целевом ноутбуке.
