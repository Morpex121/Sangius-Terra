# -*- coding: utf-8 -*-
"""Gate A: fill every empty `origin` in materials.csv + normalize continent names.

SUPERSEDED (Gate A refined, 2026-11-27): the durable fix now lives in the
generation path — root_origins.py consumed by add() in gen_materials_part1.py.
Do not re-run this post-hoc CSV patch; rebuild via material_pipeline.py instead.
Kept for rule provenance only.

Rules source: docs/MATERIALS-TAXONOMY.md §21 (continent material lists) and §22
(PCG generation rules: depth bands, biome->materials, continental rarity — a
resource not listed for a continent is not generated there). Canonical continent
names are the Russian §21 headings; Latin duplicates are folded into them.
`метеориты` is a non-continent origin and is preserved as-is.

Fill order per row:
  1. existing origin -> normalize script duplicates only;
  2. empty origin, base name (name before " (") already has a filled row in the
     same category -> inherit the majority origin of that base (variant parity);
  3. otherwise -> BASE_ORIGIN below: §21 list membership first (first continent
     in §21 order wins), else §22 biome affinity (forest->Аэрида/Сильвана,
     steppe->Саваннарос, volcano/mountains->Терания, tundra->Гласис,
     coast->Аквария, anomalies->Инсугния).

CSV handling follows build_materials.py: utf-8-sig BOM, CRLF, csv.DictReader /
csv.DictWriter with QUOTE_MINIMAL (names contain commas inside quotes — never
split(',') manually). All columns except `origin` are preserved byte-identical
in value; a .bak byte copy is kept before rewrite.

Usage:
  python fill_origins.py --dry   # report planned changes, write nothing
  python fill_origins.py         # backup materials.csv.bak, rewrite in place
"""
import collections
import csv
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
CSV_PATH = os.path.join(HERE, 'materials.csv')
BAK_PATH = CSV_PATH + '.bak'

# Latin -> canonical Russian (§21 headings). 7 duplicate pairs.
CANON = {
    'Aerida': 'Аэрида',
    'Glacis': 'Гласис',
    'Terania': 'Терания',
    'Silvana': 'Сильвана',
    'Savannaros': 'Саваннарос',
    'Aquaria': 'Аквария',
    'Insugnia': 'Инсугния',
}
CONTINENTS = ['Аэрида', 'Гласис', 'Терания', 'Сильвана',
              'Саваннарос', 'Аквария', 'Инсугния']
SPECIAL_ORIGINS = {'метеориты'}  # kept untouched (MagicOre star iron)


def norm(origin):
    o = origin.strip()
    return CANON.get(o, o)


def base_name(name):
    return name.split(' (')[0].strip()


# (category, base name) -> continent. See module docstring for rule derivation.
BASE_ORIGIN = {}


def _add(cat, mapping):
    for b, c in mapping.items():
        assert c in CONTINENTS, (cat, b, c)
        BASE_ORIGIN[(cat, b)] = c


_add('Metal', {
    # §21 lists: Аэрида Gold/Silver/Copper; Гласис Lead/Iron/SilverSteel;
    # Терания Titanium/Tungsten/QuicksilverSteel; Саваннарос Tin;
    # Аквария (via Copper); Инсугния Platinum/Bismuth.
    'Золото': 'Аэрида', 'Серебро': 'Аэрида', 'Медь': 'Аэрида',
    'Свинец': 'Гласис', 'Железо': 'Гласис', 'Сталь-серебрянка': 'Гласис',
    'Титан': 'Терания', 'Вольфрам': 'Терания', 'Ртуть': 'Терания',
    'Олово': 'Саваннарос', 'Платина': 'Инсугния', 'Висмут': 'Инсугния',
    # §22 depth bands: Cu/Sn/Pb/Zn 100-400, Fe/Ni 400-1200 -> mountain/volcanic.
    'Цинк': 'Терания', 'Никель': 'Терания', 'Кобальт': 'Терания',
    'Хром': 'Терания', 'Ванадий': 'Терания', 'Молибден': 'Терания',
    'Тантал': 'Терания', 'Марганец': 'Терания', 'Мышьяк': 'Терания',
    'Сурьма': 'Терания', 'Кремний метал.': 'Терания',
    # Aluminium from laterite (§21 Саваннарос Laterite).
    'Алюминий': 'Саваннарос',
    # Ferrous plain -> Гласис (Iron); W/Cr tool steels -> Терания.
    'Чугун': 'Гласис', 'Ковкое железо': 'Гласис', 'Мягкая сталь': 'Гласис',
    'Углеродистая сталь': 'Гласис', 'Дамасская сталь': 'Терания',
    'Инструментальная сталь': 'Терания', 'Нержавеющая сталь': 'Терания',
})

_add('Alloy', {
    'Бронза оловянная': 'Аэрида',      # §21 BronzeTin
    'Колокольная бронза': 'Аэрида',    # Cu-Sn bell bronze
    'Электрон': 'Аэрида',              # §21 Electrum
    'Бронза мышьяковистая': 'Саваннарос',  # §21 BronzeArsenic
    'Латунь': 'Аквария',               # §21 Brass
    'Пьютер': 'Аквария',               # §21 Pewter
    'Мунц-металл': 'Аквария',          # naval brass
    'Мельхиор': 'Аквария',             # marine cupronickel
    'Пушечная бронза': 'Терания',      # gun/fire bronze
    'Быстрая сталь': 'Терания',        # W high-speed steel
    'Карбид титана': 'Терания',
    'Ферромарганец': 'Терания', 'Феррохром': 'Терания',
    'Альнико': 'Терания',              # Al-Ni-Co magnet, mountain ores
    'Дюралюминий': 'Саваннарос',       # follows Aluminium/laterite
    'Припой': 'Гласис',                # Sn-Pb solder, Lead=Гласис
    'Серый чугун': 'Гласис',
    'Сталь-серебрянка': 'Гласис',      # §21 SilverSteel
})

_add('Soil', {
    # §22 biome table: Лес Chernozem, Степь Loam, Пустыня SandCoarse,
    # Болото Peat, Горы Grus, Вулкан VolcanicAsh, Тундра Loess, Побережье SandFine.
    'Чернозём': 'Аэрида',              # granary (§21 Аэрида житница)
    'Глина': 'Аэрида', 'Суглинок': 'Саваннарос', 'Супесь': 'Саваннарос',
    'Песок крупный': 'Саваннарос', 'Песок мелкий': 'Аквария',
    'Торф': 'Сильвана',                # forest bog
    'Вулканический пепел': 'Терания', 'Гравий': 'Терания', 'Дресва': 'Терания',
    'Ил': 'Аквария', 'Латерит': 'Саваннарос',  # §21 Laterite
    'Лёсс': 'Гласис', 'Подзол': 'Гласис',      # taiga/tundra
    'Солончак': 'Саваннарос',          # matches filled Соровый Солончак
})

_add('Rock', {
    # §21 rocks, first-listed continent wins.
    'Известняк': 'Аэрида', 'Мрамор': 'Аэрида', 'Мел': 'Аэрида',
    'Песчаник': 'Аэрида',
    'Габбро': 'Гласис', 'Гнейс': 'Гласис', 'Сланец глинистый': 'Гласис',
    'Базальт': 'Терания', 'Андезит': 'Терания', 'Пемза': 'Терания',
    'Туф': 'Терания',
    'Шист': 'Сильвана', 'Сланец кровельный': 'Сильвана',
    'Кварцит': 'Сильвана', 'Конгломерат': 'Сильвана',
    'Доломит': 'Саваннарос',
    'Оникс метаморфический': 'Инсугния',  # §21 OnyxMeta
    'Кремний': 'Инсугния',                # §21 Chert
    # §22 sedimentary band 0-100 m -> lowland Аэрида (coal filled=Аэрида).
    'Алевролит': 'Аэрида', 'Гипс': 'Аэрида', 'Травертин': 'Аэрида',
    'Антрацит': 'Аэрида', 'Бурый уголь': 'Аэрида',
    'Каменная соль': 'Аквария', 'Сильвин': 'Аквария',  # §21 salt currency
    'Диатомит': 'Аквария', 'Фосфорит': 'Аквария',      # marine sediments
    'Аргиллит': 'Сильвана',            # §22 swamp Mudstone
    'Торф плотный': 'Сильвана', 'Тальковый камень': 'Сильвана',
    'Амфиболит': 'Гласис',             # §22 400-1200 m Gabbro/Amphibolite
    'Мигматит': 'Гласис',
    # Igneous/contact/deep-fault rocks -> volcanic Терания.
    'Анортозит': 'Терания', 'Гранодиорит': 'Терания', 'Диорит': 'Терания',
    'Сиенит': 'Терания', 'Нефелин-сиенит': 'Терания', 'Риолит': 'Терания',
    'Пирокласт': 'Терания', 'Катаклазит': 'Терания', 'Эклогит': 'Терания',
    'Серпентинит': 'Терания', 'Карбонатит': 'Терания', 'Роговик': 'Терания',
    'Брекчия': 'Терания',
    'Пегматит': 'Инсугния',            # §22 1200-3000 m rare crystals
    'Битум': 'Саваннарос',             # continental basin (with Нефть)
})

_add('Gem', {
    'Аквамарин': 'Гласис',             # §21 first list (Гласис)
    'Сапфир': 'Гласис', 'Камень Слёз': 'Гласис', 'Гагат': 'Гласис',
    'Алмаз': 'Инсугния', 'Лазурит': 'Инсугния',  # §21 Diamond/Lapis
    'Лунный камень': 'Инсугния',       # matches filled Лунный Сплав
    'Бирюза': 'Саваннарос',            # §21 Turquoise
    'Кровавый камень': 'Саваннарос',   # matches filled Кровавая Соль
    'Коралл': 'Аквария',               # §21 Coral
    'Изумруд': 'Сильвана', 'Нефрит': 'Сильвана',  # §21 Emerald/Jade
    'Опал': 'Аэрида',                  # §21 Opal
    'Солнечный камень': 'Аэрида',      # matches filled Солнечный Кварц
    'Рубин': 'Терания',                # §21 Ruby
    'Обсидиан-самоцвет': 'Терания', 'Аметист': 'Терания',
    'Топаз самоцвет': 'Терания',
})

_add('Crystal', {
    'Гранат': 'Терания',               # §21 Garnet
    'Пирит кристалл': 'Терания',       # §21 Pyrite (ловушка)
    'Селенит': 'Гласис',               # §21 Selenite
    'Турмалин': 'Сильвана',            # §21 Tourmaline
    'Циркон': 'Инсугния',              # §21 Zircon (время)
    'Резонансный Кристалл': 'Инсугния', 'Кристалл чистый': 'Инсугния',
    'Галит кристалл': 'Аквария',       # salt (§21 Аквария)
    'Апатит': 'Аквария',               # marine phosphorite
    'Кальцит': 'Аэрида', 'Кварц': 'Аэрида',  # limestone/silica lowlands
    'Берилл': 'Сильвана',              # emerald family
    'Корунд': 'Терания', 'Топаз': 'Терания', 'Сфалерит кристалл': 'Терания',
    'Магнетит кристалл': 'Гласис',     # matches filled Кровавый Магнетит
    'Полевой шпат': 'Гласис', 'Слюда': 'Гласис',  # granite mineral suite
    'Флюорит': 'Гласис',               # Pb hydrothermal veins
})

_add('Liquid', {
    'Вода морская': 'Аквария', 'Рассол насыщенный': 'Аквария',
    'Расплав соли': 'Аквария',
    'Вода пресная': 'Аэрида', 'Вода святая': 'Аэрида',
    'Кислота уксусная': 'Аэрида', 'Спирт этиловый': 'Аэрида',
    'Магма': 'Терания',                # §21/§22 Magma
    'Кислота серная': 'Терания',       # §21 Sulfur
    'Ртуть жидкая': 'Терания',
    'Кровь': 'Саваннарос',             # livestock (§21 Meat/Milk)
    'Молоко жидкое': 'Саваннарос', 'Глицерин': 'Саваннарос',
    'Нефть': 'Саваннарос', 'Масло': 'Саваннарос',
    'Дёготь': 'Гласис',                # conifer tar
    'Смола': 'Сильвана', 'Щёлочь': 'Сильвана',  # forest resin/potash
    'Слизь': 'Сильвана', 'Яд': 'Сильвана',
    'Жидкий азот': 'Инсугния',
})

_add('Food', {
    # §21: Аэрида Wheat/Barley/Fruit/Honey (житница); Гласис SaltedFish/
    # Jerky/Hardtack; Терания RootCrop/Nuts/Mushroom; Саваннарос Millet/
    # Maize/Meat/Milk/Cheese; Аквария Fish/SaltedFish/Rice/Fruit.
    'Пшеница': 'Аэрида', 'Ячмень': 'Аэрида', 'Овёс': 'Аэрида',
    'Рожь': 'Аэрида', 'Гречиха': 'Аэрида', 'Фрукты': 'Аэрида',
    'Мёд': 'Аэрида', 'Варенье': 'Аэрида', 'Медовик': 'Аэрида',
    'Вино': 'Аэрида', 'Пиво': 'Аэрида', 'Эль': 'Аэрида',
    'Солод': 'Аэрида', 'Спирт': 'Аэрида', 'Уксус': 'Аэрида',
    'Мука': 'Аэрида', 'Хлеб': 'Аэрида', 'Макароны': 'Аэрида',
    'Овощи': 'Аэрида',
    'Вяленое мясо': 'Гласис', 'Солёная рыба': 'Гласис',
    'Галета': 'Гласис', 'Паёк': 'Гласис',
    'Грибы': 'Терания', 'Орехи': 'Терания', 'Коренья': 'Терания',
    'Просо': 'Саваннарос', 'Кукуруза': 'Саваннарос', 'Сорго': 'Саваннарос',
    'Киноа': 'Саваннарос', 'Крупа': 'Саваннарос', 'Каша': 'Саваннарос',
    'Мясо сырое': 'Саваннарос', 'Дичь': 'Саваннарос', 'Птица': 'Саваннарос',
    'Копчёное мясо': 'Саваннарос', 'Колбаса': 'Саваннарос',
    'Бульон': 'Саваннарос', 'Жир': 'Саваннарос', 'Яйцо': 'Саваннарос',
    'Молоко': 'Саваннарос', 'Сыр': 'Саваннарос', 'Творог': 'Саваннарос',
    'Масло сливочное': 'Саваннарос', 'Масло растительное': 'Саваннарос',
    'Рыба': 'Аквария', 'Рис': 'Аквария', 'Водоросли': 'Аквария',
    'Соль': 'Аквария', 'Сахар': 'Аквария',
    'Ягоды': 'Сильвана',               # forest berries
})

_add('Fiber', {
    'Лён': 'Аэрида', 'Пенька': 'Аэрида',
    'Хлопок': 'Саваннарос', 'Сизаль': 'Саваннарос',
    'Шерсть': 'Саваннарос', 'Жила': 'Саваннарос',  # matches Жила Буйвола
    'Кокос': 'Аквария',                # §21 Coir
    'Джут': 'Аквария', 'Рами': 'Аквария', 'Тростник': 'Аквария',
    'Крапива': 'Сильвана', 'Лыко': 'Сильвана', 'Кора': 'Сильвана',
    'Шёлк': 'Сильвана', 'Паутина': 'Сильвана',  # §21 SpiderSilk
    'Пух': 'Гласис',                   # cold-climate down
})

_add('Cloth', {
    'Полотно': 'Аэрида',               # linen
    'Бязь': 'Саваннарос', 'Деним': 'Саваннарос',  # cotton
    'Сукно': 'Саваннарос', 'Войлок': 'Саваннарос',  # wool
    'Мешковина': 'Аквария', 'Парусина': 'Аквария', 'Клеёнка': 'Аквария',
    'Парча': 'Сильвана', 'Бархат': 'Сильвана', 'Шёлковая ткань': 'Сильвана',
    'Паутинная ткань': 'Сильвана',     # matches filled Ткань Шёпота
    'Асбестовая ткань': 'Терания',     # fireproof mineral
    'Кольчужное плетение': 'Гласис',   # iron mail (Iron=Гласис)
})

_add('Ceramic', {
    'Кирпич': 'Аэрида', 'Терракота': 'Аэрида', 'Глазурованная плитка': 'Аэрида',
    'Боросиликат': 'Терания', 'Огнеупор': 'Терания',
    'Шамотный кирпич': 'Терания', 'Обсидиан-стекло': 'Терания',  # §21 ObsidianGlass
    'Кварцевое стекло': 'Терания',
    'Каменная керамика': 'Саваннарос',
    'Стекло содовое': 'Аквария',       # sea-salt soda
    'Стекло калиевое': 'Сильвана',     # forest potash
    'Стекло свинцовое': 'Гласис',      # Lead=Гласис
    'Костный фарфор': 'Гласис',        # bone theme (Костяная Сталь=Гласис)
    'Фарфор': 'Инсугния',              # rare fine craft
})

_add('Creature', {
    # §21 Саваннарос: кость и рог — основной материал оружия.
    'Кость': 'Саваннарос', 'Рог': 'Саваннарос', 'Кератин': 'Саваннарос',
    'Слоновая кость': 'Саваннарос', 'Кожа выделанная': 'Саваннарос',
    'Шкура': 'Саваннарос', 'Перо': 'Саваннарос', 'Сухожилие': 'Саваннарос',
    'Тендон': 'Саваннарос', 'Кровь живая': 'Саваннарос',
    'Мех зверя': 'Гласис',             # tundra fur
    'Рога оленьи': 'Сильвана',         # forest deer
    'Хитин': 'Аквария', 'Китовый жир': 'Аквария',
    'Сердце дракона': 'Терания',       # matches Кость дракона=Терания
    'Шелковая железа': 'Сильвана', 'Ядовитая железа': 'Сильвана',
    'Биолюминесцент': 'Инсугния',      # anomaly
})

_add('Flora', {
    'Железнокорый Мох': 'Гласис',      # matches Стальной Мох=Гласис
    'Инеевая Мшанка': 'Гласис', 'Костяной Лишайник': 'Гласис',  # §21 BoneSpur
    'Корень Связывания': 'Сильвана', 'Светящийся Гриб': 'Сильвана',
    'Лепестки Снов': 'Аэрида', 'Небесный Лотос': 'Аэрида',
    'Огненный Папоротник': 'Терания', 'Углецвет': 'Терания',
    'Звёздный Папоротник': 'Инсугния', 'Резонансная Трава': 'Инсугния',
})

_add('Alchemical', {
    'Азот': 'Инсугния', 'Алкахест': 'Инсугния', 'Царская Водка': 'Инсугния',
    'Лунная Вода': 'Инсугния', 'Резонансная Пыль': 'Инсугния',
    'Пепел Нигредо': 'Гласис', 'Эктоплазма': 'Гласис',  # matches Песок Душ
    'Зелёный Купорос': 'Гласис',       # iron vitriol (Iron=Гласис)
    'Синий Купорос': 'Аэрида',         # copper vitriol (Copper=Аэрида)
    'Питьевое Золото': 'Аэрида', 'Солнечное Масло': 'Аэрида',
    'Порошок Альбедо': 'Аэрида',
    'Соль Цитринитас': 'Саваннарос',   # matches Солнечная Костяная Руда
    'Порошок Киновари': 'Терания',     # cinnabar HgS
    'Эликсир Рубэдо': 'Терания',       # red/fire stage
})


def main():
    dry = '--dry' in sys.argv
    with open(CSV_PATH, newline='', encoding='utf-8-sig') as f:
        reader = csv.DictReader(f)
        cols = reader.fieldnames
        rows = list(reader)
    total = len(rows)
    before_filled = sum(1 for r in rows if r['origin'].strip())

    # Majority normalized origin per (category, base) from already-filled rows.
    votes = collections.defaultdict(collections.Counter)
    for r in rows:
        o = norm(r['origin'])
        if o:
            votes[(r['category'], base_name(r['name']))][o] += 1

    renamed = collections.Counter()
    inherited = 0
    mapped = 0
    unresolved = []
    for r in rows:
        raw = r['origin'].strip()
        if raw:
            o = norm(raw)
            if o != raw:
                renamed[raw + ' -> ' + o] += 1
            r['origin'] = o
            continue
        key = (r['category'], base_name(r['name']))
        if key in votes:
            r['origin'] = votes[key].most_common(1)[0][0]
            inherited += 1
        elif key in BASE_ORIGIN:
            r['origin'] = BASE_ORIGIN[key]
            mapped += 1
        else:
            unresolved.append(key)

    if unresolved:
        print('UNRESOLVED (%d):' % len(unresolved))
        for k in sorted(set(unresolved)):
            print('  ', k)
        sys.exit(2)

    after_filled = sum(1 for r in rows if r['origin'].strip())
    origin_set = sorted({r['origin'] for r in rows})
    print('rows=%d filled_before=%d filled_after=%d' %
          (total, before_filled, after_filled))
    print('inherited_from_base=%d mapped_via_rules=%d' % (inherited, mapped))
    print('renamed:')
    for k, v in sorted(renamed.items()):
        print('  %s : %d' % (k, v))
    print('origin set:', ', '.join(origin_set))
    assert after_filled == total
    assert set(origin_set) <= set(CONTINENTS) | SPECIAL_ORIGINS

    if dry:
        print('DRY RUN: nothing written')
        return

    shutil.copyfile(CSV_PATH, BAK_PATH)
    with open(CSV_PATH, 'w', newline='', encoding='utf-8-sig') as f:
        w = csv.DictWriter(f, fieldnames=cols, lineterminator='\r\n')
        w.writeheader()
        w.writerows(rows)

    # Verify: re-read, all origins filled, every non-origin cell unchanged.
    with open(BAK_PATH, newline='', encoding='utf-8-sig') as f:
        old = list(csv.DictReader(f))
    with open(CSV_PATH, newline='', encoding='utf-8-sig') as f:
        new = list(csv.DictReader(f))
    assert len(old) == len(new) == total
    for a, b in zip(old, new):
        for c in cols:
            if c == 'origin':
                assert b[c].strip(), b
                if a[c].strip():
                    assert b[c] == norm(a[c]), (a['name'], a[c], b[c])
            else:
                assert a[c] == b[c], (a['name'], c)
    print('VERIFY OK: origin %d/%d, non-origin columns unchanged, backup=%s' %
          (after_filled, total, BAK_PATH))


if __name__ == '__main__':
    main()