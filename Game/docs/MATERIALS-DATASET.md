# SANGIUS TERRA — Датасет материалов

Обновлён: 2026-11-16
Статус: 4402 материалов, валидация пройдена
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
| Soil | 200 | грунты |
| Wood | 1000 | древесина |
| Fiber | 200 | волокна |
| Cloth | 200 | ткани |
| Food | 200 | пища |
| Liquid | 200 | жидкости и растворы |
| Crystal | 200 | кристаллы |
| Gem | 200 | самоцветы |
| Ceramic | 200 | стекло и керамика |
| Alchemical | 200 | алхимические субстанции |
| Flora | 200 | растительное сырьё |
| Creature | 200 | материалы существ |
| **Итого** | **4402** | |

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

Соглашение: коэффициент `aff` = 1.0 нейтрально, 2.0 отличный проводник,
0.0 полный блок, отрицательное — поглощение в обратную сторону.

---

## 3. Школы магии (`EElement`)

`Fire, Ice, Motion, Life, Death, Gravity, Knowledge, Space, Time, Chaos, Order,
Illusion, Blood, Nature, None`

Плюс `Memory` и `Wind` встречаются в данных как вспомогательные школы для
материалов, хранящих воспоминания и для лёсса. Расширять `EElement` до 17.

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

Не руками. 487 ассетов создаются импортом из CSV:

1. `UMaterialData` дополняется `static bool ImportFromRow(const TMap<FString,FString>&)` —
   парсит одну строку CSV в поля ассета.
2. Кодер пишет редакторную утилиту или использует Monolith `seed_data_asset`
   пачками по 50, читая CSV построчно.
3. После импорта `Game.Data.MaterialAsset` проверяет: 454 ассета, нет дубликатов,
   значения в диапазонах, у 4 сущностей из раздела 7 канона ассетов нет.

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
