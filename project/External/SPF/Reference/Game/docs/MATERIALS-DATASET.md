# SANGIUS TERRA — Датасет материалов

Обновлён: 2026-11-23 (аудит владельца)
Статус: 5286 материалов, валидация пройдена
Файл данных: `docs/data/materials.csv` (UTF-8 с BOM, разделитель — запятая)
Генератор: `docs/data/build_materials.py` (собирает part1–part4)
Валидатор: `docs/data/validate_materials.py`, `docs/data/check_bugs.py`

Этот документ — вход для PCG, крафта и физики. `MATERIALS-CANON.md` и
`MATERIALS-TAXONOMY.md` описывают замысел, здесь — машиночитаемая реализация.

---

## 1. Состав

| Категория | Кол-во | Назначение |
|---|---|---|
| Ore | 200 | руды: добыча, обогащение |
| MagicOre | 200 | магические руды |
| Metal | 200 | чистые металлы |
| MagicAlloy | 200 | лорные сплавы |
| Alloy | 200 | обычные сплавы |
| Rock | 200 | породы по генезису |
| Soil | 433 | грунты |
| Ice | 76 | криосфера: лёд и снег |
| Wood | 1000 | древесина |
| Fiber | 260 | волокна |
| Cloth | 200 | ткани |
| Food | 200 | пища |
| Liquid | 200 | жидкости и растворы |
| Crystal | 200 | кристаллы |
| Gem | 200 | самоцветы |
| Ceramic | 200 | стекло и керамика |
| Alchemical | 200 | алхимические субстанции |
| Flora | 715 | растительное сырьё |
| Creature | 200 | материалы существ |
| Other | 2 |  |
| **Итого** | **5286** | |

Дубликатов `id` нет.

---

## 2. Схема CSV

| Колонка | Тип | Смысл |
|---|---|---|
| `id` | FName | ключ, соответствует `MaterialId` в `UMaterialData` |
| `name` | string | отображаемое имя (русский) |
| `category` | enum | одна из 18 категорий выше |
| `phystype` | enum | `EMaterialType`: Stone, Wood, Metal, Water, Flesh, Crystal, Air, Soil, Fiber, Food |
| `density` | float | кг/м³ |
| `t_melt` | float | K, 0 = не применимо |
| `t_boil` | float | K, 0 = не применимо |
| `strength` | float | предел прочности, МПа |
| `mohs` | float | твёрдость по Моосу |
| `kth` | float | теплопроводность, Вт/(м·К) |
| `elec` | float | электропроводность, % от меди |
| `aff1` / `aff1v` | enum/float | основная школа магии и коэффициент |
| `aff2` / `aff2v` | enum/float | вторая школа |
| `lifedrain` | float | пассивное выкачивание LifeForce, 0..1 |
| `memory` | float | ёмкость хранения воспоминаний, 0..1 |
| `timeres` | float | аккумулятор временной магии, 0..1 |
| `proc` | enum | `EProcessingConstraint` |
| `flags` | pipe-list | `inert corrosive edible toxic dust paramagnetic` |
| `origin` | string | континент или регион добычи |
| `yield_pct` | float | только руды: содержание металла |
| `gangue` | FName | только руды: пустая порода |
| `flammable` | float | горючесть 0..1; генератор из phystype/category/flags |
| `magic_cond` | float | MagicalConductivity 0..2 (совместимость; авторитет — Affinity, F4) |
| `brittle_response` | enum | `Constant` / `IncreasesWhenHeated` / `DecreasesWhenHeated` |
| `specific_heat_solid` | float | LOG-15: cp твёрдого, Дж/(кг·К) |
| `specific_heat_liquid` | float | LOG-15: cp жидкого, Дж/(кг·К) |
| `specific_heat_gas` | float | LOG-15: cp газа, Дж/(кг·К) |
| `latent_fusion` | float | LOG-15: теплота плавления, Дж/кг |
| `latent_vaporization` | float | LOG-15: теплота парообразования, Дж/кг |
| `young_modulus` | float | LOG-15: модуль Юнга, ГПа |
| `thermal_expansion` | float | LOG-15: коэф. теплового расширения, 1/К |
| `dielectric_strength` | float | LOG-15: электрическая прочность, МВ/м |
| `emissivity` | float | LOG-15: излучательная способность, 0..1 |
| `porosity` | float | LOG-15: пористость, 0..1 |
| `tensile_strength` | float | LOG-15: предел на РАСТЯЖЕНИЕ, МПа (strength = на СЖАТИЕ; термошок считается против tensile) |
| `activation_energy` | float | F2: энергия активации Аррениуса, Дж/моль |

Колонки LOG-15 добавлены генератором 21.11 (D5), activation_energy — F2 (23.11);
единицы заданы в build_materials.py. Реимпорт 4402 cp/Ea — run-20261122-221442.

Соглашение: коэффициент `aff` = 1.0 нейтрально, 2.0 отличный проводник,
0.0 полный блок, отрицательное — поглощение в обратную сторону.

---

## 3. Школы магии (`EElement`)

`EElement` = 17 значений (Data/RuneData.h, сверено 2026-11-23): Fire, Ice, Motion,
Life, Death, Gravity, Knowledge, Space, Time, Chaos, Order, Illusion, Blood,
Nature, Memory, Wind, None.

`Memory` и `Wind` — полноценные школы в enum (материалы, хранящие воспоминания,
и лёсс). Канон §5 соответствует; расширение не требуется.

---

## 4. Магические материалы

18 руд, 6 сплавов, 20 алхимических субстанций.

### Руды

| ID | Школа | Коэф. | Обработка |
|---|---|---|---|
| `StarIron` | Space | 1.6 | — |
| `MoonlitIlmenite` | Illusion | 1.5 | — |
| `VoidCobalt` | Chaos | 1.3 | — |
| `BloodMagnetite` | Blood | 1.6 | — |
| `SolarQuartz` | Fire | 1.4 | — |
| `TearOre` | Death | 1.4 | RequiresIsa |
| `Chronosite` | Time | 2.0 | TimeMagicOnly |
| `AetherSalt` | Space | 1.9 | — |
| `Necrolite` | Death | 2.0 | BloodMagicOnly |
| `IchorOre` | Life | 1.8 | — |
| `GeboOre` | Gravity | 2.0 | — |
| `ResonanceMagnetite` | Knowledge | 1.5 | — |
| `SpectralTourmaline` | Illusion | 2.0 | — |
| `FrostCorundum` | Ice | 2.1 | ColdForge |
| `PyroOre` | Fire | 2.2 | MagmaOnly |
| `DragonChrysolite` | Fire | 1.7 | — |
| `VoidseedVein` | Life −1.4 | — | поглощает |
| `Anchorite` | Order | 2.2 | WillOnly |

### Сплавы

| ID | Школа | Коэф. | Обработка |
|---|---|---|---|
| `SolarSteel` | Life | 1.5 | DaylightOnly |
| `TearfulSilver` | Death | 1.5 | RequiresIsa |
| `VolcanicIridium` | Fire | 2.0 | MagmaOnly |
| `AetherObsidian` | Space | 2.5 | WillOnly |
| `VoidSteel` | Chaos | 1.6 | — |
| `DragonAlloy` | Fire | 1.9 | — |

### Материалы с поглощением (`aff` < 0)

- `Lead` — Life −0.3 (свинец глушит жизненную силу)
- `TearfulSilver` — Life −0.5
- `VoidseedCore` — Life −1.0, плюс `lifedrain` 0.8
- `VoidBloom` — Life −0.8, `lifedrain` 0.6
- `TearBlossom` — Life −0.4

### Материал, полностью блокирующий магию

- `GildedWillow` — все `aff` = 0, флаг `inert`. Любая магия разрушает предмет.

---

## 5. Руда → металл

Каждая руда несёт `yield_pct` (содержание) и `gangue` (пустая порода). Цепочка:
`Руда` → `Концентрат` → `Слиток` → `Сплав`.

Пример:
- `Hematite` (70% Fe, gangue Quartz) → железо
- `Chalcopyrite` (34.6% Cu) → медь
- `Cassiterite` (78.8% Sn) → олово
- `Pyrite` (0%, ловушка) — железо есть, но выплавка даёт сернистый газ

Нерудное сырьё (`Barite`, `Borax`, `Fluorspar`, `Magnesite`) имеет
`yield_pct = 0`, но получает пустую породу для экономики добычи.

---

## 6. Проверки, которые проходит датасет

1. Уникальность `id` — 0 дубликатов
2. Все категории непустые
3. `density` > 0 во всех строках
4. Все Food имеют флаг `edible`
5. Все руды имеют `gangue`
6. Нет смещённых позиционных аргументов (`proc` = "0" и подобное)
7. Плотность в разумных пределах класса (металлы до 21450, дерево до 2400)

Валидатор запускается командой:
```
python docs/data/build_materials.py && python docs/data/check_bugs.py
```

---

## 7. Как это попадает в игру

Не руками. 5286 ассетов создаются импортом из CSV (актуальный count):

1. `UMaterialData` дополняется `static bool ImportFromRow(const TMap<FString,FString>&)` —
   парсит одну строку CSV в поля ассета.
2. Кодер пишет редакторную утилиту или использует Monolith `seed_data_asset`
   пачками по 50, читая CSV построчно.
3. После импорта `Game.Data.MaterialAsset` проверяет: 5286 ассета, нет дубликатов,
   значения в диапазонах, у 4 сущностей из раздела 7 канона ассетов нет.
   ReimportParity закрыт 21.11 (run-20261121-175213): дамп = CSV точно; реимпорт
   cp/Ea 4402 — 23.11 (run-20261122-221442). Правила генераторов (merge-never-overwrite,
   modify()+save only_if_is_dirty=False) — Game/.qwen/skills/ue-data-reimport-58.md.

Рецепт c7 обновлён под этот путь.

---

## 8. Регенерировать датасет

Правки вносятся в `gen_materials_part*.py`, затем:
```
cd docs/data
python build_materials.py
python check_bugs.py
```

Генератор использует именованные аргументы в part3 и part4, чтобы добавление
нового поля не сдвигало остальные. Это исправление бага, который однажды
сломал всю ветку Food.

---

## 9. Пак поверхностных материалов (DATA-WORLD-1, 2026-12-07)

Каталог расширен 4402 → **5286** (+884) для генератора целого мира. До пака
спека мира (`docs/data/world/props.csv`) была вынуждена использовать магическую
`SingingGrass` для луга и камышей, потому что обычной травы в каталоге не было.

Генератор: `docs/data/gen_materials_part7.py`. Строки пака **самовладельческие**
(`_no_expand`): базы и явные варианты пишутся в part7, `expand_materials.py` их
пропускает — существующие 4402 строки воспроизводятся побайтово. D1=B-заполнение
`t_melt`/`t_boil` бэкпортировано в `build_materials.py` (регенерация доказана
побайтовым совпадением), чтобы правки жили в генераторах, а не в CSV.

| Категория | Было → стало | Содержание пака |
|---|---|---|
| Soil | 200 → 433 | органические горизонты (гумус, подстилка, дернина, компост, навоз, мульча, щепа, грязь, зола), рыхлые отложения (осыпь, аллювий, морена, коллювий, сапролит, мергель, такыр, дюнный/пляжный/зандровый песок, булыжник, валуны, шлак), уголь/обугленная древесина/биоуголь |
| Flora | 200 → 715 | обычные злаки (луговая/степная/саванная/тундровая/альпийская…), осока/ситник/рогоз/камыш, мхи/сфагнум/лишайники/ягель, папоротники/хвощ/плаун, клевер/луговые цветы/вереск/кустарники, водоросли/грибы/мицелий, лист/хвоя |
| Ice | 0 → 76 | **новая категория**: лёд озёрный/речной/морской/ледниковый/корка, снег/уплотнённый/фирн/иней |
| Fiber | 200 → 260 | солома, сено, соломенная кровля, мякина, шелуха, тростниковое волокно |

**Категория Ice** — твёрдая вода (`phystype Water`): cp/теплота плавления
водные (лёд ~2100 Дж/кг·К, ~334 кДж/кг), `t_melt` 273.15. Механика льда
(E 5–10 ГПа, tensile 1–3 МПа, α 30–60e-6) задаётся post-derive поправкой в
`build_materials.py` — ветка Water предполагает жидкость (E=0). Визуал — пул
Ground (`MI_Ice01`/`MI_Snow01` уже в Content); зеркала `MatVisPoolFolders`
(C++) и `MATVIS_POOL_FOLDERS`/`folders` (Python) обновлены.

**Органические горизонты Soil** несут ручной флаг `decomposes`; правило derive
превращает его в `flammable`+`chars` (сухая подстилка/торф горят). Уголь/биоуголь
размещены в Soil (не Rock), чтобы не трогать инвариант Rock tensile<compressive.

Счётные ассерты обновлены по факту нового числа (5286), не ослаблены.
Диапазоны плотности в `validate_materials.py` расширены с документированными
выбросами (снег 120, мякина 87, сфагнум 108, подстилка 169 кг/м³).

Evidence: `data-gates.json` DATA-WORLD-1, run-20261207-125056 (13/13 green).
