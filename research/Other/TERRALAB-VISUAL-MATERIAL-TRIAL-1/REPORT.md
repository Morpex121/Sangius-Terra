# TERRALAB-VISUAL-MATERIAL-TRIAL-1 — проба существующих материалов владельца

Дата: 2026-12-16. Ветка `terralab/visual-material-trial-1` в изолированном worktree `C:/Users/Hasee/Desktop/projekt/Game-Tree1B` (pin `e461ea12` = TERRALAB-BLENDER-RD-2; история TREE-1B/RD-2 сохранена). Общий checkout `Game`, `master`, LOD-ветки и чужие процессы не трогались; merge/push не выполнялись. Изменения — только в `Game/docs/TERRALAB-VISUAL-MATERIAL-TRIAL-1/`.

## Статусы

- **BLENDER R&D: PASS**
- **OWNER MATERIAL SOURCE VERIFICATION: PASS** (реальный UE 5.8.4 headless asset dump, 20 ассетов)
- **UE MATERIAL TRIAL: PARTIAL** — реальные UE-материалы и их параметры проверены в собственном headless `UnrealEditor-Cmd`; **real-RHI PIE render: NOT RUN**, все визуальные кадры — помеченная **BLENDER_APPROXIMATION**
- **PHYSICAL CONTRACT REGRESSION: NOT RUN / NOT APPLICABLE** — UE-код, ассеты, MaterialId, физика, коллизия, hull'ы, массы и карты не менялись
- **PERF: NOT RUN** — собственной real-RHI PIE сессии не было; FPS/GPU timestamps не заявляются
- **HANDOFF: READY** (`MATERIAL-SAMPLES.md/.json`, предложения ниже — не архитектурные решения)
- **OWNER ART REVIEW: PENDING**

## 1. Почему UE-визуал — APPROXIMATION, а не REAL_UE PIE

На старте обнаружен **чужой** `UnrealEditor.exe` (pid 7988) с проектом `Game-Playable` и логом `GamePlayable-P2-2.log`; он держит Monolith MCP порт 9316 и GPU (2558/6144 MiB занято). Останавливать/переиспользовать его нельзя. Поэтому:

- Monolith MCP не вызывался (он адресовал бы чужой редактор).
- Собственный **headless** `UnrealEditor-Cmd.exe` из worktree `Game-Tree1B` безопасно запущен с `-run=pythonscript -nullrhi -unattended -nosplash` только для read-only dump реальных UE-ассетов; это не PIE и не рендер.
- Визуальная проба собрана в Blender 5.2 CLI (Cycles CPU) как **BLENDER_APPROXIMATION**: реальные owner-параметры (Tint/Roughness/Metallic/Emissive/fill/Accent), реальные parent-цепочки и реальные HLSL-формулы `M_ST_Grove*` перенесены в линейные vertex-colors + Principled/Emission приближение. Это не проверка UE SM6-шейдера, не cooked build и не замена PIE-приёмке.
- Blender MCP проверен: TCP 127.0.0.1:9876 закрыт (как и раньше), использован локальный CLI.

## 2. Что найдено в реальных материалах владельца (REAL_UE dump)

`material_ue_dump.json` / `ue_dump.log` (UE 5.8.4-58902052, загрузка `/Game/SangiusTerra/Materials/Visuals/*`):

| Render asset | Parent | Ключевые фактические параметры |
|---|---|---|
| `M_ST_Master` | — | opaque, texture-free (`texture_names=[]`), scalars `Metallic/Roughness/EmissiveStrength`, vectors `Tint/EmissiveColor` |
| `M_ST_GroveBark` | — | opaque, texture-free; `Tint/Roughness/Metallic/Emissive*` |
| `M_ST_GroveCanopy` | — | opaque, **two-sided**, texture-free; `Tint/Roughness/Metallic/Emissive*` |
| `M_ST_GroveFoliage` | — | opaque, **two-sided**, texture-free; `Tint/Accent/Roughness/Metallic/Emissive*` |
| `M_ST_GroveMeadow` | — | opaque, texture-free; `Tint/Roughness/Metallic/Emissive*` |
| `M_ST_GroveMineral` | — | opaque, texture-free; дополнительные scalars **`CutSurface`, `Damage`, `Oxidation`** |
| `MI_ST_Copper` | **`M_ST_GroveMineral`** | Tint (0.78, 0.32, 0.10), Roughness 0.26, Metallic 0.70; texture params `[BaseColorTexture=None, NormalTexture=None]` |
| `MI_ST_Iron` | `M_ST_Master` | Tint (0.690, 0.723, 0.738), Roughness 0.373, Metallic 1.0; textures None |
| `MI_ST_MildSteel` | `M_ST_Master` | Tint (0.742, 0.771, 0.788), Roughness 0.349, Metallic 1.0; textures None |
| `MI_ST_Aluminium` | `M_ST_Master` | Tint (0.642, 0.670, 0.688), Roughness 0.376, Metallic 1.0; textures None |
| `MI_ST_Acacia` | `M_ST_GroveBark` | Tint (0.048, 0.031, 0.021), Roughness 0.62, Metallic 0.0 |
| `MI_ST_Alder` | `M_ST_Master` | Tint (0.426, 0.280, 0.207), Roughness 0.802, Metallic 0.0 |
| `MI_ST_Leafcrown` | `M_ST_GroveCanopy` | Tint (0.032, 0.078, 0.026), Roughness 0.74, Metallic 0.0, two-sided parent |
| `MI_ST_Loam` | `M_ST_GroveMeadow` | Tint (0.049, 0.082, 0.021), Roughness 0.611, Metallic 0.0 |
| `MI_ST_GroveGrass` | `M_ST_GroveFoliage` | Tint (0.016, 0.045, 0.012), Accent (0.040, 0.085, 0.020), Roughness 0.86 |
| `MI_ST_GroveFlower` | `M_ST_GroveFoliage` | Tint (0.030, 0.045, 0.012), Accent (0.145, 0.085, 0.015), Roughness 0.80 |
| `MI_ST_GroveBush` | `M_ST_GroveFoliage` | Tint (0.010, 0.030, 0.016), Accent (0.022, 0.060, 0.024), Roughness 0.90 |
| `MI_PREVIEW_Cut_Granite` | `M_ST_GroveMineral` | CutSurface 1.0, Roughness 0.68, Tint granite (saved PREVIEW_ONLY) |
| `MI_PREVIEW_Damage_Granite` | `M_ST_GroveMineral` | Damage 0.9, Roughness 0.64, Tint granite (saved PREVIEW_ONLY) |
| `MI_PREVIEW_Oxidation_Copper` | `M_ST_GroveMineral` | Oxidation 0.9, Roughness 0.38, Metallic 0.40, Tint copper (saved PREVIEW_ONLY) |

Физические источники: `Game/docs/data/materials.csv` и DataAssets `/Game/SangiusTerra/Data/Materials/{Metals,Wood,Soils}/<Id>.uasset`; выборка — Copper (медь, rho 8960, t_melt 1358), Iron (7874, 1811), MildSteel (7850, 1780), Aluminium (2700, 933), Acacia (850, 595), Alder (441, 540), Leafcrown (597, 565), Loam (1350, 1400). У металлов в CSV `t_boil=0`; `MaterialLabFixture::SpawnBody` применяет runtime fallback boiling point для металлов (`MakeIronProfile`), визуальный слой это не затрагивает.

**Ключевые наблюдения источников:**
1. Мастера `M_ST_Master` и `M_ST_Grove*` **texture-free** (`texture_names=[]`): texture-параметры `BaseColorTexture/NormalTexture/ORMTexture` в `MI_ST_*` не сэмплируются шейдером (в dump они либо None, либо инертны). Красивые «текстуры» в MI — не то, что реально рисует материал.
2. **Copper — особый**: единственный металл на `M_ST_GroveMineral` с тёплым медным тоном и процедурным минеральным шейдингом; Iron/MildSteel/Aluminium — на плоском `M_ST_Master` и по производным тонам почти неразличимы (все бледно-серо-голубые, Metallic=1, Roughness≈0.35–0.38).
3. **Acacia — особый** (`M_ST_GroveBark`), Alder (и остальные Wood, кроме стилизованного Acacia) сидит на `M_ST_Master` — плоский светло-коричневый цвет, нет коры/полос.
4. `SpawnProceduralTree` выбирает CrownId `Leafcrown` первым кандидатом, если DataAsset существует; `Basaltpine` (и его MI) в обычном пути недостижим, пока Leafcrown существует.
5. **Preview-параметры `CutSurface/Damage/Oxidation` есть только у `M_ST_GroveMineral`**. `SetPresentationPreview` на `MI_ST_Copper` (и Granite/Basalt) может работать, но на `MI_ST_Iron/MildSteel/Aluminium/Alder` (parent `M_ST_Master`) эти MID-параметры не меняют картинку.
6. `MI_ST_Loam` использует `M_ST_GroveMeadow` (турф-шейдер); отдельного «бурого грунта» параметра нет — голая земля визуально тоже зелёная поляна.

## 3. Три семейства: что проверено и что видно

### A. Два дерева
- **Acacia** (H=5.35 м, существующий вид TerraLab) vs **Alder** (H=6.70 м, существующий Wood MaterialId из каталога, тот же production-путь `SpawnProceduralTree`/`MakeTreeCompound`, CrownId=Leafcrown). Геометрия в Blender — APPROXIMATION: ствол+6 ветвей по формулам `MakeTreeCompound` (13 частей в физике не менялись) + 6 rosette-компонентов TREE-1B `VariantB_LeafRosettes` по раскладке `TreeCanopyOverlay::TryAttach`.
- **Baseline:** Acacia — тёмный шоколадный ствол с выразительными продольными полосами (`M_ST_GroveBark`, Tint 0.048/0.031/0.021, Roughness 0.62) + тёмно-зелёная листва (`M_ST_GroveCanopy`, двухсторонняя). Alder — **светлый гладкий бежево-розовый ствол** (плоский `M_ST_Master` Tint 0.426/0.280/0.207, Roughness 0.802): читается как пластик/глина и выпадает из стиля Acacia; крона у обоих одинаковая и довольно тёмная.
- **Experiment (copy overrides):** Alder Tint → (0.052, 0.036, 0.026), Roughness → 0.66; Leafcrown Tint → (0.040, 0.092, 0.034), Roughness → 0.70. Результат: стволы Acacia/Alder визуально становятся одной семьёй, крона чуть живее/теплее. **Но** parameter-only override не добавляет Alder процедурной коры — для этого нужна стилевая специализация MI (предложение, не изменение).
- Кадры: `01_trees_pair_*` (силуэты), `02_acacia_close_*`, `03_alder_close_*` (крупно ствол/крона).

### B. Металлы
- Одинаковые фаски-пластины 27×20×6.5 см на тёмном стенде; слева направо: **Copper, Iron, MildSteel, Aluminium** (все — существующие MaterialId/визуальные ассеты).
- **Baseline:** Copper — тёплый оранжево-медный металл с процедурной вариацией (`MI_ST_Copper`, Metallic 0.70, Roughness 0.26) — читается отлично. Iron/MildSteel/Aluminium — три почти одинаковые бледно-серые матовые пластины (отличия в 4-м знаке Tint не читаются).
- **Experiment (copy overrides):** Copper Roughness 0.22 / Metallic 0.85 (Tint тот же); Iron Tint (0.290, 0.260, 0.240), Roughness 0.46; MildSteel (0.560, 0.590, 0.630), Roughness 0.27; Aluminium (0.740, 0.770, 0.800), Roughness 0.21. Появляется различимый характер: тёплое тёмное железо, холодная сталь, светлый алюминий.
- **PREVIEW_ONLY состояния меди** (`05_copper_states_preview_baseline.png`): 4 пластины слева направо — Base (`MI_ST_Copper`), CutSurface=1.0 (MID-like копия над `M_ST_GroveMineral`, светлее/теплее — «свежий срез»), Damage=0.9 (MID-like, тёмные трещины), Oxidation=0.9 (параметры существующего `MI_PREVIEW_Oxidation_Copper`: Roughness 0.38, Metallic 0.40 — сине-зелёная патина). Это **не** физически рассчитанное состояние; нагревательный путь не рендерился.

### C. Трава
- Участок: слева **разреженная** (16 clump-ов) и справа **плотная** (58 clump-ов) эллиптические куртины, между ними и вокруг — голая земля `MI_ST_Loam`; 3 существующих материала травы (`MI_ST_GroveGrass/Flower/Bush`, parent `M_ST_GroveFoliage`, two-sided) на приближённых процедурных blade-clump мешах (3 варианта: узкая трава, цветущий, высокий куст); рядом 2 соседних RD2-растения (`RD2_Fern_Sword`, `RD2_Broadleaf_Hosta`, собственные RD2-материалы). Плотности — **layout study** (не рантайм-замер `ST.TerraLab.FoliageProfile`; реальные 260/56/20 запроса и placed counts из TERRALAB-VISUAL-2 не воспроизводились).
- **Baseline:** трава читается по силуэту и тёмно-/средне-зелёным тонам с тёплыми кончиками у Flower-варианта; на общем плане плотная куртина заметно богаче разреженной. Но базовые Tint/Accent очень тёмные линейно (0.016/0.045/0.012), поэтому на фоне светло-пастбищного Loam трава выглядит темноватой; граница «трава/голая земля» читается в основном по силуэту, не по цвету — голая земля того же зелёного турфа.
- **Experiment (copy overrides):** GroveGrass Tint (0.034, 0.082, 0.025), Accent (0.095, 0.160, 0.045), Roughness 0.82; Flower (0.040, 0.068, 0.020)/(0.180, 0.118, 0.030), 0.78; Bush (0.026, 0.064, 0.028)/(0.056, 0.112, 0.040), 0.86. Трава светлее и «сочнее», лучше отделяется от земли, сохраняя природную палитру. Ground Tint не менялся.
- Кадры: `06_grass_close_*` (крупно, граница грунта), `07_grass_player_*` (высота игрока), `08_grass_overview_*` (общий план).

### D. Общая сцена
- `09_scene_neutral_*` — нейтральный свет: два дерева, стенд с 4 металлами, травяной участок sparse/dense + голая земля, RD2 fern/hosta как соседи; `10_scene_hero_*` — тёплый низкий свет слева-сзади, холодный fill, тот же кадр/экспозиция внутри пары baseline/experiment. Эксперимент заметно собирает сцену: Alder перестаёт «светиться» пластиком, металлы дифференцируются, трава оживает.

## 4. Что понравилось / что предлагаю (только предложения)

**Работает уже сейчас:** процедурный `M_ST_GroveBark` на Acacia (характер коры, тёмный тон, Roughness 0.62); `M_ST_GroveCanopy` (двухсторонняя листва с природной вариацией, хорошо села на TREE-1B rosette); `MI_ST_Copper` на `M_ST_GroveMineral` (тёплый металл + рабочая база для preview Cut/Damage/Oxidation); сама идея texture-free `M_ST_Master` (нет missing-texture/sampler-ошибок); разреженная/плотная куртины травы по силуэту.

**Предложения (не реализовывать без решения владельца):**
1. Расширить стилевую специализацию Wood: дать `MI_ST_Alder`/другим Wood-видам стилевой parent (`M_ST_GroveBark` или отдельный bark-вариант) либо явно documented fallback «generic flat wood»; parameter-only Tint/Roughness в MID улучшает цвет, но не даёт коры.
2. Металлы: развести Iron/MildSteel/Aluminium по индивидуальным Tint/Roughness (пример в experiment) на уровне генератора/каталога, сохранив `M_ST_Master` fallback; Copper оставить на `M_ST_GroveMineral`.
3. Либо подключить texture-параметры `MI_ST_*` к мастерам, либо перестать писать инертные `BaseColorTexture/NormalTexture` overrides в MI — сейчас они создают ложное впечатление текстурного обогащения.
4. Preview-состояния: добавить bounded-параметры `CutSurface/Damage/Oxidation` (или явную документированную поддержку) в `M_ST_Master`/`M_ST_GroveBark`/`M_ST_GroveCanopy`, либо явно ограничить `SetPresentationPreview` минералами/Copper; сейчас для Iron/стали/алюминия/дерева вызов не даёт визуального эффекта.
5. Явный выбор CrownId по виду (`Basaltpine` vs `Leafcrown`) вместо жёсткого приоритета Leafcrown — иначе `MI_ST_Basaltpine` и его крона не участвуют в production-пути.
6. Трава: немного поднять Tint/Accent/Roughness (пример в experiment) и, при желании, ввести отдельный soil/bare-ground вариант или использовать vertex-color border (`VC.r`) для видимой границы грунта; сейчас `MI_ST_Loam` везде зелёный турф.
7. Не проектировать LOD/HLOD/ISM/Nanite здесь; передать наблюдения в LOD-ветку как информацию (см. `MATERIAL-SAMPLES.json`).

## 5. Проверки, обратимость, ограничения

- **REAL_UE source verification:** `UnrealEditor-Cmd.exe 5.8.4-58902052` (свой worktree) успешно загрузил 20 ассетов и записал `material_ue_dump.json`, лог `ue_dump.log`; missing=0; parent-цепочки/параметры/имена параметров подтверждены. Texture-free мастера подтверждены `texture_names=[]`.
- **Blender:** `scripts/mt_render_trial.py` строит сцену, сохраняет `assets/MaterialTrial_baseline.blend` и `assets/MaterialTrial_experiment.blend`; эксперимент включается только копиями материалов/override-словарём `EXPERIMENT` и рендерится в отдельную папку; мастер-ассеты/UE-файлы не менялись. `py_compile` скриптов — OK.
- **Валидация артефактов:** `scripts/validate_mt.py` → `validate_mt.log`: оба `.blend` открываются (33 объекта, 28 mesh, 16 MT_* материалов, 0 images, 0 external libs), baseline/experiment слоты различаются корректно, 20 UE-ассетов в dump без missing, все 6 master-материалов texture-free — **`MT_VALIDATE_RESULT PASS`**. Шаблон/рендеры не ретушировались; контактный лист и ZIP собраны скриптом `make_mt_sheet.py`.
- **Обратимость:** baseline- и experiment-blend разделены; в UE-ассетах ничего не сохранено; experiment — только параметры на копиях, откат = использовать baseline blend/скрипт без override.
- **Физика/контракт:** не менялись MaterialId, CSV, DataAssets, массы, коллизия, hull'ы, срезы, SPF/SAR, карты; физическая регрессия не требовалась и не запускалась.
- **PERF:** не запускался (нет собственной real-RHI PIE сессии; чужой редактор не трогали). Никаких FPS/GPU timestamps не заявляется.
- **Ограничения APPROXIMATION:** Cycles vs UE SM6; нет UE cel-postprocess/outline/Lumen/GI; процедурные формулы Grove* вычислены в vertex colors (float64) вместо per-pixel HLSL; локальные координаты Wood-частей приближены (tree-base вместо PMC centroid); геометрия ствола/ветвей и травы — приближённая; rosette-крона — реальный TREE-1B VariantB mesh, но материал воспроизведён; фон/стенд — scene-only; RD2-растения — соседи со своими RD2-материалами; pre-view состояние — не физика. Арт-приёмка владельца — PENDING.

## 6. Артефакты

Каталог `Game/docs/TERRALAB-VISUAL-MATERIAL-TRIAL-1/`:
- `REPORT.md`, `MATERIAL-SAMPLES.md`, `MATERIAL-SAMPLES.json`
- `material_ue_dump.json`, `ue_dump.log` — REAL UE headless dump
- `material_trial_contact_sheet.png` — контактный лист (baseline/experiment пары + preview states + пояснения)
- `renders/baseline/01…10` и `renders/experiment/01…10` (кроме 05), `renders/states/05_copper_states_preview_baseline.png`
- `assets/MaterialTrial_baseline.blend`, `assets/MaterialTrial_experiment.blend`, `assets/scene_meta.json`
- `scripts/dump_material_trial_assets.py`, `mt_owner_materials.py`, `mt_tree_geometry.py`, `mt_scene_builder.py`, `mt_render_trial.py`, `make_mt_sheet.py`, `make_mt_samples.py`, `validate_mt.py`; `validate_mt.log`, `renders/render_trial.log`, `renders/render_states.log`
- `MT1_preview.zip` — компактный JPEG ZIP для телефона (лежит локально в этом каталоге; `*.zip` в `.gitignore`, в Git не входит).
