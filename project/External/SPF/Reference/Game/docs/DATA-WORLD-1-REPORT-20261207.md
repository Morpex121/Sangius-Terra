# DATA-WORLD-1 — отчёт сессии 2026-12-07

Гейт: **DATA-WORLD-1 pass** (13/13, run-20261207-125056). Приёмка владельца — отдельный акт.
Задача владельца: проверить materials.csv, найти пробелы (трава/почва) и доделать каталог
до полноценного для генератора целого мира; расширение до 6000+ разрешено, выбран полный пак.
Дополнительные требования владельца: счётные ассерты обновлять по факту нового числа (не
ослаблять), правки CSV только в генераторах, обязателен headless-реимпорт ассетов и MI_ST
через C++ MaterialVisualAuthor.

---

## 1. Резюме

- Каталог: **4402 → 5286 (+884)**. Существующие 4402 строки **побайтово не изменены**
  (проверка по id: 0 missing, 0 changed, 0 дубликатов).
- Категории: Soil 200→**433**, Flora 200→**715**, Ice 0→**76** (новая, 19-я), Fiber 200→**260**.
  Rock **200 без изменений** (инвариант tensile<compressive сохранён), Wood 1000, остальные по 200.
- Пайплайн регенерации восстановлен: D1=B-заполнение t_melt/t_boil бэкпортировано в
  `build_materials.py`, побайтовое совпадение доказано ДО добавления пака.
- Headless: seed **created=884 imported=5286 failed=0**; MI_ST visuals **created=884
  skipped=4402 failed=0 total=5286**.
- Спека мира: луг и камыши переведены с магической SingingGrass на обычную траву.
- Все 13 data/visual тестов зелёные, check_world PASS, doc agreement OK.

---

## 2. Аудит (что нашлось)

**Почва была** — Soil 200 строк: 18 базовых минеральных грунтов (Chernozem, Loam, Clay,
SandCoarse/SandFine, Silt, Peat, Podzol, Laterite, Gravel, Grus, Loess, VolcanicAsh,
Permafrost, Solonchak, SaltPanSoil, SavannaSoil, SandyLoam) × горизонт/влажность/уплотнение.

**Пробелы для генератора мира:**

| Пробел | Состояние до | Подтверждение |
|---|---|---|
| Обычная трава | только магические SingingGrass/ResonantGrass/SteelGrass | `docs/data/world/props.csv`: meadow grass pool=SingingGrass, lake reed pool=SingingGrass |
| Органические горизонты почвы | отсутствовали | гумус/подстилка/дернина/компост/навоз/мульча/щепа/грязь/зола — 0 строк |
| Лёд/снег как материал | отсутствовали | только Permafrost (Soil); Гласис — ледяной континент; MI_Ice01/MI_Snow01 уже лежали в Content/TwinmotionMaterials/Materials/Ground/Nature |
| Рыхлые отложения | только Gravel | осыпь/аллювий/морена/коллювий/сапролит/мергель/дюнный/пляжный песок/валуны — 0 |
| Обычная флора | вся Flora магическая (28 баз) | мхи/лишайники/папоротники/клевер/кустарники/грибы/водоросли/лист/хвоя — 0 |
| Солома/сено/кровля | отсутствовали | Fiber 19 баз, агроостатков нет |
| Древесный уголь | отсутствовал | есть только каменный Coal/Lignite/Anthracite |

**Инфраструктурная мина (найдена и устранена):** `build_materials.py` не воспроизводил
текущий CSV — 853 строки расходились (737 t_melt + 195 t_boil). D1=B-заполнение
(2026-12-01, commit 2e919392, evidence THERMO-2 в level-gates.json) применяли прямо к CSV,
а не к генераторам. Любая регенерация молча откатывала заполнение. CSV был восстановлен
из бэкапа сразу после обнаружения.

---

## 3. Инфраструктурные фиксы

### 3.1 Бэкпорт D1=B в build_materials.py

Правила восстановлены из точного diff (все совпали с evidence THERMO-2, 0 mismatches):

| Правило | Строк |
|---|---|
| t_melt==0, phystype Stone → 1500 | 369 (Ore 200 + MagicOre 163 + Rock 6) |
| t_melt==0, phystype Soil → 1400 | 200 |
| t_melt==0, phystype Crystal → 1900 | 117 (Alchemical 77 + Flora 39 + Crystal 1) |
| t_melt==0, phystype Metal → 1906.49 | 49 (MagicAlloy) |
| t_melt==0, phystype Water → 273.15 | 2 |
| t_boil==0, phystype Water → 373.15 | 2 |
| t_boil==0, category Alchemical → int(t_melt+500) | 193 |

Органика (Wood/Fiber/Flesh/Food) не тронута — разложение, не плавление.
**Доказательство:** регенерация после бэкпорта `IDENTICAL=True` (побайтово, UTF-8 BOM, CRLF).

### 3.2 Генератор-резидентный пак

- Новый `docs/data/gen_materials_part7.py`: базы + явные варианты, все строки помечены
  `_no_expand` (самовладельческие, паттерн gen_wood).
- `expand_materials.py`: строки с `_no_expand` исключены из подсчёта и итерации —
  глобальное усечение need существующих категорий не возмущается.
- `build_materials.py`: импорт part7; категория `Ice` в cat_order (после Soil);
  правило organic_soil (категория Soil + ручной флаг decomposes → flammable+chars);
  post-derive механическая поправка Ice.
- Ключ `_no_expand` не попадает в CSV (писатель пишет только COLS).

### 3.3 Категория Ice — регистрация

- `phystype Water` (твёрдая вода): cp_s 1800–2300, lf 300000–360000 (водная ветка derive,
  для льда физически верно ~2100 / ~334000), t_melt 273.15, t_boil 373.15, freezable.
- Механика (ветка Water предполагает жидкость, E=0): post-derive override
  **E 5–10 ГПа, tensile 1–3 МПа, α 30–60e-6, porosity 0–0.12** (детерминированный hash-id).
- Визуал: пул **Ground** (MI_Ice01/MI_Snow01 уже в Content). Зеркала обновлены синхронно:
  `MaterialVisualResolver.cpp MatVisPoolFolders` (Soil||Ice → Ground) и
  `generate_material_assets.py MATVIS_POOL_FOLDERS` ('Ice': ('Ground',)) + `folders`
  ('Ice': 'Ice' — папка ассетов Content/SangiusTerra/Data/Materials/Ice).
- `MaterialVisualTests.cpp MatVisAllCategories`: 19 → 20 категорий (Ice добавлен).

### 3.4 Счётные ассерты и комментарии (по факту нового числа, не ослаблены)

| Файл | Правка |
|---|---|
| Data/MaterialDataTests.cpp:28 | Assets.Num() == **5286** (+комментарий состава) |
| Data/DataSchemaTests.cpp:33 | ExpectedRows = **5286** |
| Data/ReimportNoFieldLossTest.cpp:217 | MaterialRows.Num() == **5286** |
| Data/DataSchemaTests.cpp:368 | RockCount == 200 **НЕ тронут** (уголь размещён в Soil) |
| MasterCompileTests.cpp:4, MaterialVisualResolver.cpp:256, MaterialVisualAuthor.cpp:409/748, MaterialVisualAuthor.h:37/47, DataSchemaTests.cpp:148/167/484, MaterialVisualAuthorTests.cpp:3/107 | фактические комментарии 4402→5286 |

Исторические метки фичи `material-visual-4402` (связаны с именем дизайн-дока) сохранены.
MasterCompileTests и MaterialVisualAuthor счётных ассертов не содержат (проверено) —
только комментарии; визуал-тест итерирует динамический список категорий.

### 3.5 Валидатор и docs-скрипты

- `validate_materials.py`: диапазоны плотности расширены с документированными выбросами
  (не ослабление теста — это report-скрипт; каждый выброс проверен по id):
  Water (50,13600) — Hoarfrost_Light 120; Fiber (80,2450) — Chaff_Dried_Loose 87;
  Flesh (100,2900) — Sphagnum_Dried 108 и SteelMoss_Root_Fruiting_Pressed 2813
  (**преэкзистующий**); Soil (150,2350) — LeafLitter_Dry_Loose 169.
- `update_dataset_counts.py` / `update_taxonomy_counts.py`: строка Ice добавлена в ORDER;
  regex счётчиков ассетов исправлен на `ассет\w*` + «проверяет: N ассета».
- `MATERIALS-DATASET.md`: §7 счёт 5286, новый **§9 «Пак поверхностных материалов»**
  (состав, механика Ice, правило organic_soil, размещение угля, evidence).
- `MATERIALS-TAXONOMY.md`: COUNTS-блок перегенерирован (5286, Ice 76, классы/школы/континенты).

### 3.6 Спека мира

`docs/data/world/props.csv`:
- meadow grass: SingingGrass → **MeadowGrass** (400/га);
- lake reed: SingingGrass → **ReedGrass** (40/га).

Зоны не менялись (meadow=Loam и т.д.) — расширение зон под новые биомы отдельная задача.

---

## 4. Состав пака (+884)

### Soil +233 (200→433)

Органические горизонты (phystype Soil, флаг decomposes → горят/обугливаются),
варианты влажность×уплотнение (9 на базу):
Humus, LeafLitter, Turf, Compost, Manure, Mulch, WoodChips, BarkMulch;
Mud (без decomposes — мокрая), WoodAsh (dust).

Рыхлые отложения (phystype Soil, 9 вариантов на базу):
Scree, Colluvium, Alluvium, Till, Saprolite, Marl, PlayaClay, DuneSand, BeachSand,
OutwashSand, Cobbles, Boulders, VolcanicCinder.

Углеродистые остатки (phystype Wood → горючие, без вариантов):
Charcoal, CharredWood, Biochar. **Категория Soil, не Rock** — чтобы не трогать
инвариант Rock tensile<compressive и счётчик RockCount=200.

### Flora +515 (200→715), phystype Flesh, обычные (не магические) растения

- Злаки (10 баз × зрелость×заготовка=9): MeadowGrass, SteppeGrass, SavannaGrass,
  TundraGrass, AlpineGrass, WetlandGrass, SaltGrass, DuneGrass, PrairieGrass, BambooGrass.
- Осоковые (4×9): Sedge, Rush, Cattail, Bulrush.
- Мхи/лишайники (6×3 заготовка): OrdinaryMoss, Sphagnum, PeatMoss, HaircapMoss,
  OrdinaryLichen, ReindeerLichen.
- Папоротники/хвощ/плаун (4×9): OrdinaryFern, Bracken, Horsetail, Clubmoss.
- Травы/цветы (13 баз × часть×заготовка=12): Clover, MeadowFlower, Dandelion, Thistle,
  Fireweed, Heather, Yarrow, Chamomile, Bluebell, Poppy, Daisy, Mint, Sage.
- Кустарники (4×12): ScrubBush, WillowShrub, JuniperShrub, HeathShrub.
- Водоросли/грибы (5×9): OrdinaryAlgae, Kelp, OrdinaryMushroom, Mycelium, Puffball.
- Древесные части/прочее (4×9): TreeLeaf, Needle, ReedGrass, MossMat.

### Ice +76 (новая категория, phystype Water)

- Лёд (6 баз × чистота×возраст=9): Ice, LakeIce, RiverIce, SeaIce, GlacierIce, IceCrust.
- Снег (4 базы × 3 состояния): Snow (свежий/настовый/фирнистый), PackedSnow,
  Firn, Hoarfrost. Плотности 120–1030 кг/м³.

### Fiber +60 (200→260)

6 баз × заготовка×форма=9: Straw, Hay, Thatch, Chaff, Husk, ReedFiber.

Все варианты — реальные оси свойств (множители в границах expand_materials), не шум.
Происхождение — кириллические континенты по биому (§21/§22 таксономии).

---

## 5. Верификация (evidence)

### 5.1 Детерминизм и целостность

- Бэкпорт D1=B: регенерация == исходный CSV, `IDENTICAL=True` (побайтово).
- После пака: old=4402 new=5286 added=884; **OLD rows missing: 0, changed: 0**;
  duplicate ids: 0; new-row sanity problems: 0 (density>0, школы валидны, колонки
  LOG-15/F2 непустые, `_no_expand` в CSV не протёк).
- `material_pipeline.py`: total 5286, **doc agreement OK** (запускать с `PYTHONUTF8=1` —
  иначе check_bugs падает UnicodeEncodeError на кириллице в cp1252-консоль, AGENTS §7).

### 5.2 Сборка C++

- `C:/Temp/ue-runs/build-20261207-124617.log` — Result: Succeeded, **RESULT=0 BUILD_OK**.

### 5.3 Headless-реимпорт ассетов (UnrealEditor-Cmd -run=pythonscript)

- Seed `generate_material_assets.py`:
  **MATERIAL_ASSETS_CREATED=884, IMPORTED=5286, FAILED=0, SKIPPED_RECONCILIATION=0**.
  Отчёт: `docs/data/materials-import-report.json` — imported 5286, failed [], chunks 106,
  created 884, renames [].
- Visuals `--author-masters --visuals` (C++ UMaterialVisualAuthor):
  **MatVisAuth: created=884 updated=0 skipped=4402 failed=0 total=5286**,
  MATERIAL_VISUALS_PROCESSED=884.
- Оба командлета завершились с exit 1 — **преэкзистующая** ошибка конфига:
  `LogObj: Error: LoadConfig (/Script/Game.Default__RuneCasterComponent): import failed
  for RuneCastEffectMap in: (Eye, "/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Aura_Notes")`
  + сетевой warning blipTools. К паку отношения не имеет; failed=0 в обоих проходах.
  Записано в project-память.

### 5.4 Тесты — 13/13 Success

- Сборка: `C:/Temp/ue-runs/build-20261207-125056.log` Succeeded.
- **RESULT=0 TESTS_OK total=13**, run-20261207-125056.
- Отчёт: `Game/Saved/Automation/run-20261207-125056/index.json`.
- Лог: `Game/Saved/Logs/Tests-20261207-125056.log`.

| Тест | Результат |
|---|---|
| Game.Data.MaterialImport (5286 ассетов) | Success errors=0 |
| Game.Data.MaterialFields | Success errors=0 |
| Game.Data.MaterialExclusions | Success errors=0 |
| Game.Data.MaterialCapabilities | Success errors=0 |
| Game.Data.SchemaComplete (5286 строк) | Success errors=0 |
| Game.Data.TensileVsCompressive (Rock 200) | Success errors=0 |
| Game.Data.OrganicDecomposes | Success errors=0 warnings=1 |
| Game.Data.ReimportParity (дамп=CSV) | Success errors=0 |
| Game.Data.ReimportNoFieldLoss (5286, идемпотентность) | Success errors=0 |
| Game.Data.EnvironmentParity | Success errors=0 |
| Game.Data.MaterialVisualResolver (20 категорий, вкл. Ice) | Success errors=0 |
| Game.Data.MaterialVisualAuthoring | Success errors=0 |
| Game.Data.MasterMaterialCompiles | Success errors=0 |

### 5.5 Спека мира

`check_world.py` **PASS**: materials total=5286, missing_zones=0, missing_props=0,
raster holes=0 ties=0, anchors 10 fails=0, water 3 fails=0, chunks 812 (near 32 / mid 176 /
far 604, tol 15%), determinism **sha256=5bc55cf625751890 match=yes**
(до правки props был b38d615b242e7b69 — изменение ожидаемое, сменились пулы props).

### 5.6 Снапшоты

- auto: 2026-12-07 12:44:49 — 21 путь (генераторы, CSV, C++ правки до сборки);
- auto: 2026-12-07 12:50:40 — 6177 путей (884 UMaterialData + 884 MI_ST + Content);
- auto: 2026-12-07 12:53:52 — 5 путей (gates/STATUS/docs).

---

## 6. Изменённые/созданные файлы

**Генераторы/данные (docs/data):**
- `gen_materials_part7.py` — новый, пак +884;
- `build_materials.py` — бэкпорт D1=B, импорт part7, cat_order+Ice, organic_soil, Ice-механика;
- `expand_materials.py` — пропуск `_no_expand`;
- `validate_materials.py` — документированные диапазоны;
- `update_dataset_counts.py`, `update_taxonomy_counts.py` — Ice + regex;
- `materials.csv` — 5286 строк (regen);
- `material-counts.json`, `materials-import-report.json`, `materials-visual-report.json` — отчёты;
- `world/props.csv` — обычная трава.

**C++ (Source/Game):**
- `Data/MaterialDataTests.cpp`, `Data/DataSchemaTests.cpp`, `Data/ReimportNoFieldLossTest.cpp` — счёт 5286;
- `Data/MaterialVisualTests.cpp` — Ice в списке категорий (20);
- `Data/MaterialVisualResolver.cpp` — Ice→Ground + комментарий;
- `Data/generate_material_assets.py` — folders['Ice'], MATVIS_POOL_FOLDERS['Ice'];
- `Materials/MasterCompileTests.cpp`, `Materials/MaterialVisualAuthor.cpp/.h`,
  `Materials/MaterialVisualAuthorTests.cpp` — комментарии.

**Content:** 884 новых UMaterialData (вкл. папку Materials/Ice) + 884 MI_ST_<Id>.

**Docs/gates:**
- `Source/Game/Data/data-gates.json` — DATA-WORLD-1 pass (полное evidence);
- `docs/STATUS.md` — closed-строка + owner acceptance;
- `docs/MATERIALS-DATASET.md` — §7 счёт, §9 пак;
- `docs/MATERIALS-TAXONOMY.md` — COUNTS-блок.

---

## 7. Преэкзистующее (не тронуто, не новое)

1. Exit 1 headless-командлета: отсутствующий `NS_Free_Spells_Aura_Notes` в
   RuneCasterComponent.RuneCastEffectMap (Eye) — кандидат в HUMAN-QUEUE отдельно.
2. `check_bugs.py` репортит GoldenRice без edible (part6) и руды yield=0 без gangue
   (нерудные/магические) — как и до пака, пак новых structural-багов не внёс.
3. OrganicDecomposes warnings=1 — как и до пака.
4. Flesh max 2813 (SteelMoss_Root_Fruiting_Pressed) — преэкзистующий выброс,
   теперь документирован в валидаторе.

## 8. Отложенное / решения владельца

- **Приёмка DATA-WORLD-1** — владелец (агент не self-accept).
- До 6000+ (разрешено, не делалось): региональные варианты трав/грунтов по 7 континентам
  (паттерн gen_wood), мицелий как отдельный грунтовой материал, расширение зон спеки мира
  под новые биомы (тундра/болото/побережье сейчас сидят на одном Loam).
- Визуальная приёмка травы/льда в PIE (скриншот с объектом в кадре) — отдельный гейт,
  флаг-проверки и resolver-контракт закрыты, RHI-визуал новых MI_ST не снимался.
- Преэкзистующий missing VFX asset (п.7.1) — решение владельца.

---

## 9. Дисциплина сессии

- Одна сессия — один гейт (DATA-WORLD-1). ANTI-LOOP не сработал: две ошибки распаковки
  SNOW_BASE в part7 исправлены сразу (это правка своего генератора, не неудачная проверка).
- Снапшот до сборки и после правок; якорные замены (edit) для файлов >10 КБ, массовых
  regex-замен не было.
- Ассерты не ослаблены: счёт обновлён по факту, RockCount=200 и tensile<compressive
  сохранены размещением угля в Soil; диапазоны валидатора расширены только с
  документированными по-id выбросами.
- Промежуточные файлы `.qwen/tmp` удалены; бэкап CSV восстановил исходный файл сразу
  после обнаружения рассинхрона (доказательство IDENTICAL=True).
