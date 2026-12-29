# -*- coding: utf-8 -*-
"""Durable root-origin resolution for the material generation path (Gate A refined).

Supersedes the post-hoc CSV patch fill_origins.py: add() in gen_materials_part1
resolves every root origin here, so any rebuild reproduces filled + normalized
origins. Variants inherit the root origin (expand_materials dict(base), gen_wood).

Rules: docs/MATERIALS-TAXONOMY.md §21 (per-continent lists; multi-continent ->
first listed in order Аэрида, Гласис, Терания, Сильвана, Саваннарос, Аквария,
Инсугния), §22 (depth bands, biome table, continental rarity), and the
owner-approved refined Gate A spec for Metal/Alloy/Soil/Rock group B geology.
Other categories keep the prior owner-approved §21/§22 derivation.
ORIGIN_CANON is the LOG-19 map (Latin duplicates -> canonical Cyrillic).
Special origin 'метеориты' (MagicOre StarIron) is NOT a continent; preserved as-is.
"""

ORIGIN_CANON = {
    'Aerida': 'Аэрида', 'Glacis': 'Гласис', 'Terania': 'Терания',
    'Silvana': 'Сильвана', 'Savannaros': 'Саваннарос', 'Aquaria': 'Аквария',
    'Insugnia': 'Инсугния',
}
CONTINENTS = ('Аэрида', 'Гласис', 'Терания', 'Сильвана', 'Саваннарос', 'Аквария', 'Инсугния')
SPECIAL_ORIGINS = frozenset({'метеориты'})

# root id -> canonical continent (307 CSV roots + 31 part2 Wood strays replaced by gen_wood)
ROOT_ORIGIN = {
    # --- Metal ---
    # Metal: A=§21 lists; B=owner refined rules: mafic->Терания, hydrothermal->Гласис,
    #   plain Fe-C steels->Гласис (Iron primary), W/Cr/Ni steels->Терания,
    #   Ta/Mo->Инсугния, Al->Саваннарос (Laterite), Si->Аэрида.
    'Aluminium': 'Саваннарос',
    'Antimony': 'Гласис',
    'Arsenic': 'Гласис',
    'Bismuth': 'Инсугния',
    'CarbonSteel': 'Гласис',
    'CastIron': 'Гласис',
    'Chromium': 'Терания',
    'Cobalt': 'Терания',
    'Copper': 'Аэрида',
    'DamascusSteel': 'Гласис',
    'Gold': 'Аэрида',
    'Iron': 'Гласис',
    'Lead': 'Гласис',
    'Manganese': 'Терания',
    'Mercury': 'Гласис',
    'MildSteel': 'Гласис',
    'Molybdenum': 'Инсугния',
    'Nickel': 'Терания',
    'Platinum': 'Инсугния',
    'Silicon': 'Аэрида',
    'Silver': 'Аэрида',
    'StainlessSteel': 'Терания',
    'Tantalum': 'Инсугния',
    'Tin': 'Саваннарос',
    'Titanium': 'Терания',
    'ToolSteel': 'Терания',
    'Tungsten': 'Терания',
    'Vanadium': 'Терания',
    'WroughtIron': 'Гласис',
    'Zinc': 'Гласис',
    # --- Alloy ---
    # Alloy: A=§21; B=Cu marine->Аквария; base-metal continent: Pb/Sn+Fe->Гласис,
    #   Al->Саваннарос, Cr/Mn/Ni+Co->Терания; TiC->Терания.
    'Alnico': 'Терания',
    'BellMetal': 'Аквария',
    'Brass': 'Аквария',
    'BronzeArsenic': 'Саваннарос',
    'BronzeTin': 'Аэрида',
    'Cupronickel': 'Аквария',
    'Duralumin': 'Саваннарос',
    'Electrum': 'Аэрида',
    'Ferrochrome': 'Терания',
    'Ferromanganese': 'Терания',
    'Gunmetal': 'Аквария',
    'MuntzMetal': 'Аквария',
    'Pewter': 'Аквария',
    'PigIron': 'Гласис',
    'QuicksilverSteel': 'Терания',
    'SilverSteel': 'Гласис',
    'Solder': 'Гласис',
    'TitaniumCarbide': 'Терания',
    # --- Rock ---
    # Rock: A=§21 first-listed; B=genesis: volcanic/arc->Терания; swamp/clastic/
    #   freshwater/shelf->Аэрида; evaporite/basin->Саваннарос; deep-crust metamorphic->Гласис;
    #   hydrated ultramafic schist->Сильвана; alkaline/rare-element->Инсугния.
    'Amphibolite': 'Гласис',
    'Andesite': 'Терания',
    'Anorthosite': 'Терания',
    'Anthracite': 'Аэрида',
    'Basalt': 'Терания',
    'Bitumen': 'Саваннарос',
    'Breccia': 'Аэрида',
    'Carbonatite': 'Терания',
    'Cataclasite': 'Гласис',
    'Chalk': 'Аэрида',
    'Chert': 'Инсугния',
    'Conglomerate': 'Сильвана',
    'Diatomite': 'Аэрида',
    'Diorite': 'Терания',
    'Dolomite': 'Саваннарос',
    'Eclogite': 'Гласис',
    'Gabbro': 'Гласис',
    'Gneiss': 'Гласис',
    'Granodiorite': 'Терания',
    'Gypsum': 'Саваннарос',
    'Hornfels': 'Гласис',
    'Lignite': 'Аэрида',
    'Limestone': 'Аэрида',
    'Marble': 'Аэрида',
    'Migmatite': 'Гласис',
    'Mudstone': 'Аэрида',
    'Nepheline': 'Инсугния',
    'OnyxMeta': 'Инсугния',
    'PeatRock': 'Аэрида',
    'Pegmatite': 'Инсугния',
    'Phosphorite': 'Аэрида',
    'Pumice': 'Терания',
    'Pyroclast': 'Терания',
    'Quartzite': 'Сильвана',
    'Rhyolite': 'Терания',
    'RockSalt': 'Саваннарос',
    'Sandstone': 'Аэрида',
    'Schist': 'Сильвана',
    'Serpentinite': 'Сильвана',
    'Shale': 'Гласис',
    'Siltstone': 'Аэрида',
    'Slate': 'Сильвана',
    'Soapstone': 'Сильвана',
    'Syenite': 'Инсугния',
    'Sylvite': 'Саваннарос',
    'Travertine': 'Аэрида',
    'Tuff': 'Терания',
    # --- Soil ---
    # Soil: A=Laterite §21; B=biome: steppe/arid->Саваннарос, boreal bog/tundra->Гласис,
    #   temperate lowland->Аэрида, volcano->Терания.
    'Chernozem': 'Саваннарос',
    'Clay': 'Аэрида',
    'Gravel': 'Саваннарос',
    'Grus': 'Гласис',
    'Laterite': 'Саваннарос',
    'Loam': 'Аэрида',
    'Loess': 'Аэрида',
    'Peat': 'Гласис',
    'Podzol': 'Гласис',
    'SandCoarse': 'Саваннарос',
    'SandFine': 'Саваннарос',
    'SandyLoam': 'Саваннарос',
    'Silt': 'Аэрида',
    'Solonchak': 'Саваннарос',
    'VolcanicAsh': 'Терания',
    # --- Food ---
    'Ale': 'Аэрида',  # Эль
    'Barley': 'Аэрида',  # Ячмень
    'Beer': 'Аэрида',  # Пиво
    'Berries': 'Сильвана',  # Ягоды
    'Bread': 'Аэрида',  # Хлеб
    'Broth': 'Саваннарос',  # Бульон
    'Buckwheat': 'Аэрида',  # Гречиха
    'Butter': 'Саваннарос',  # Масло сливочное
    'Cheese': 'Саваннарос',  # Сыр
    'Curd': 'Саваннарос',  # Творог
    'Egg': 'Саваннарос',  # Яйцо
    'Fat': 'Саваннарос',  # Жир
    'Fish': 'Аквария',  # Рыба
    'Flour': 'Аэрида',  # Мука
    'Fruit': 'Аэрида',  # Фрукты
    'Game': 'Саваннарос',  # Дичь
    'Groat': 'Саваннарос',  # Крупа
    'Hardtack': 'Гласис',  # Галета
    'Honey': 'Аэрида',  # Мёд
    'HoneyCake': 'Аэрида',  # Медовик
    'Jam': 'Аэрида',  # Варенье
    'Jerky': 'Гласис',  # Вяленое мясо
    'Maize': 'Саваннарос',  # Кукуруза
    'Malt': 'Аэрида',  # Солод
    'Meat': 'Саваннарос',  # Мясо сырое
    'Milk': 'Саваннарос',  # Молоко
    'Millet': 'Саваннарос',  # Просо
    'Mushroom': 'Терания',  # Грибы
    'Nuts': 'Терания',  # Орехи
    'Oats': 'Аэрида',  # Овёс
    'Pasta': 'Аэрида',  # Макароны
    'Porridge': 'Саваннарос',  # Каша
    'Poultry': 'Саваннарос',  # Птица
    'Quinoa': 'Саваннарос',  # Киноа
    'Ration': 'Гласис',  # Паёк
    'Rice': 'Аквария',  # Рис
    'RootCrop': 'Терания',  # Коренья
    'Rye': 'Аэрида',  # Рожь
    'Salt': 'Аквария',  # Соль
    'SaltedFish': 'Гласис',  # Солёная рыба
    'Sausage': 'Саваннарос',  # Колбаса
    'Seaweed': 'Аквария',  # Водоросли
    'SmokedMeat': 'Саваннарос',  # Копчёное мясо
    'Sorghum': 'Саваннарос',  # Сорго
    'Spirit': 'Аэрида',  # Спирт
    'Sugar': 'Аквария',  # Сахар
    'Vegetable': 'Аэрида',  # Овощи
    'VegetableOil': 'Саваннарос',  # Масло растительное
    'Vinegar': 'Аэрида',  # Уксус
    'Wheat': 'Аэрида',  # Пшеница
    'Wine': 'Аэрида',  # Вино
    # --- Liquid ---
    'AceticAcid': 'Аэрида',  # Кислота уксусная
    'Blood': 'Саваннарос',  # Кровь
    'Brine': 'Аквария',  # Рассол насыщенный
    'Ethanol': 'Аэрида',  # Спирт этиловый
    'Glycerol': 'Саваннарос',  # Глицерин
    'HolyWater': 'Аэрида',  # Вода святая
    'LiquidNitrogen': 'Инсугния',  # Жидкий азот
    'Lye': 'Сильвана',  # Щёлочь
    'Magma': 'Терания',  # Магма
    'MercuryLiquid': 'Терания',  # Ртуть жидкая
    'MilkFluid': 'Саваннарос',  # Молоко жидкое
    'MoltenSalt': 'Аквария',  # Расплав соли
    'Oil': 'Саваннарос',  # Масло
    'Petroleum': 'Саваннарос',  # Нефть
    'Poison': 'Сильвана',  # Яд
    'Resin': 'Сильвана',  # Смола
    'Seawater': 'Аквария',  # Вода морская
    'Slime': 'Сильвана',  # Слизь
    'SulfuricAcid': 'Терания',  # Кислота серная
    'Tar': 'Гласис',  # Дёготь
    'Water': 'Аэрида',  # Вода пресная
    # --- Crystal ---
    'Apatite': 'Аквария',  # Апатит
    'Beryl': 'Сильвана',  # Берилл
    'Calcite': 'Аэрида',  # Кальцит
    'Corundum': 'Терания',  # Корунд
    'CrystalPure': 'Инсугния',  # Кристалл чистый
    'Feldspar': 'Гласис',  # Полевой шпат
    'Fluorite': 'Гласис',  # Флюорит
    'Garnet': 'Терания',  # Гранат
    'HaliteCrystal': 'Аквария',  # Галит кристалл
    'MagnetiteCrystal': 'Гласис',  # Магнетит кристалл
    'Mica': 'Гласис',  # Слюда
    'PyriteCrystal': 'Терания',  # Пирит кристалл
    'Quartz': 'Аэрида',  # Кварц
    'ResonanceCrystal': 'Инсугния',  # Резонансный Кристалл
    'Selenite': 'Гласис',  # Селенит
    'SphaleriteCrystal': 'Терания',  # Сфалерит кристалл
    'Topaz': 'Терания',  # Топаз
    'Tourmaline': 'Сильвана',  # Турмалин
    'Zircon': 'Инсугния',  # Циркон
    # --- Gem ---
    'Amethyst': 'Терания',  # Аметист
    'Aquamarine': 'Гласис',  # Аквамарин
    'Bloodstone': 'Саваннарос',  # Кровавый камень
    'Coral': 'Аквария',  # Коралл
    'Diamond': 'Инсугния',  # Алмаз
    'Emerald': 'Сильвана',  # Изумруд
    'Jade': 'Сильвана',  # Нефрит
    'Jet': 'Гласис',  # Гагат
    'Lapis': 'Инсугния',  # Лазурит
    'Moonstone': 'Инсугния',  # Лунный камень
    'ObsidianGem': 'Терания',  # Обсидиан-самоцвет
    'Opal': 'Аэрида',  # Опал
    'Ruby': 'Терания',  # Рубин
    'Sapphire': 'Гласис',  # Сапфир
    'Sunstone': 'Аэрида',  # Солнечный камень
    'Tearstone': 'Гласис',  # Камень Слёз
    'TopazGem': 'Терания',  # Топаз самоцвет
    'Turquoise': 'Саваннарос',  # Бирюза
    # --- Ceramic ---
    'BoneChina': 'Гласис',  # Костный фарфор
    'Borosilicate': 'Терания',  # Боросиликат
    'Brick': 'Аэрида',  # Кирпич
    'FireclayBrick': 'Терания',  # Шамотный кирпич
    'GlazedTile': 'Аэрида',  # Глазурованная плитка
    'LeadCrystalGlass': 'Гласис',  # Стекло свинцовое
    'ObsidianGlass': 'Терания',  # Обсидиан-стекло
    'Porcelain': 'Инсугния',  # Фарфор
    'PotashGlass': 'Сильвана',  # Стекло калиевое
    'QuartzGlass': 'Терания',  # Кварцевое стекло
    'Refractory': 'Терания',  # Огнеупор
    'SodaGlass': 'Аквария',  # Стекло содовое
    'Stoneware': 'Саваннарос',  # Каменная керамика
    'Terracotta': 'Аэрида',  # Терракота
    # --- Fiber ---
    'Bark': 'Сильвана',  # Кора
    'Bast': 'Сильвана',  # Лыко
    'Coir': 'Аквария',  # Кокос
    'Cotton': 'Саваннарос',  # Хлопок
    'Down': 'Гласис',  # Пух
    'Flax': 'Аэрида',  # Лён
    'Hemp': 'Аэрида',  # Пенька
    'Jute': 'Аквария',  # Джут
    'Nettle': 'Сильвана',  # Крапива
    'Ramie': 'Аквария',  # Рами
    'Reed': 'Аквария',  # Тростник
    'Silk': 'Сильвана',  # Шёлк
    'Sinew': 'Саваннарос',  # Жила
    'Sisal': 'Саваннарос',  # Сизаль
    'SpiderSilk': 'Сильвана',  # Паутина
    'Wool': 'Саваннарос',  # Шерсть
    # --- Cloth ---
    'AsbestosCloth': 'Терания',  # Асбестовая ткань
    'Broadcloth': 'Саваннарос',  # Сукно
    'Brocade': 'Сильвана',  # Парча
    'Burlap': 'Аквария',  # Мешковина
    'Calico': 'Саваннарос',  # Бязь
    'Canvas': 'Аквария',  # Парусина
    'Chainweave': 'Гласис',  # Кольчужное плетение
    'Denim': 'Саваннарос',  # Деним
    'Felt': 'Саваннарос',  # Войлок
    'LinenCloth': 'Аэрида',  # Полотно
    'Oilcloth': 'Аквария',  # Клеёнка
    'SilkWeave': 'Сильвана',  # Шёлковая ткань
    'SpiderWeave': 'Сильвана',  # Паутинная ткань
    'Velvet': 'Сильвана',  # Бархат
    # --- Alchemical ---
    'AlbedoPowder': 'Аэрида',  # Порошок Альбедо
    'Alkahest': 'Инсугния',  # Алкахест
    'AquaRegia': 'Инсугния',  # Царская Водка
    'AurumPotabile': 'Аэрида',  # Питьевое Золото
    'Azoth': 'Инсугния',  # Азот
    'CinnabarPowder': 'Терания',  # Порошок Киновари
    'CitrinitasSalt': 'Саваннарос',  # Соль Цитринитас
    'Ectoplasm': 'Гласис',  # Эктоплазма
    'LunarWater': 'Инсугния',  # Лунная Вода
    'NigredoAsh': 'Гласис',  # Пепел Нигредо
    'ResonanceDust': 'Инсугния',  # Резонансная Пыль
    'RubedoElixir': 'Терания',  # Эликсир Рубэдо
    'SolarOil': 'Аэрида',  # Солнечное Масло
    'VitriolBlue': 'Аэрида',  # Синий Купорос
    'VitriolGreen': 'Гласис',  # Зелёный Купорос
    # --- Flora ---
    'BoneLichen': 'Гласис',  # Костяной Лишайник
    'DreamPetals': 'Аэрида',  # Лепестки Снов
    'EmberBloom': 'Терания',  # Углецвет
    'FireFern': 'Терания',  # Огненный Папоротник
    'FrostMoss': 'Гласис',  # Инеевая Мшанка
    'GlowCap': 'Сильвана',  # Светящийся Гриб
    'IronBarkMoss': 'Гласис',  # Железнокорый Мох
    'ResonantGrass': 'Инсугния',  # Резонансная Трава
    'RootOfBinding': 'Сильвана',  # Корень Связывания
    'SkyLotus': 'Аэрида',  # Небесный Лотос
    'StarFern': 'Инсугния',  # Звёздный Папоротник
    # --- Creature ---
    'Antler': 'Сильвана',  # Рога оленьи
    'BeastFur': 'Гласис',  # Мех зверя
    'Bioluminescent': 'Инсугния',  # Биолюминесцент
    'BloodFlesh': 'Саваннарос',  # Кровь живая
    'Bone': 'Саваннарос',  # Кость
    'Chitin': 'Аквария',  # Хитин
    'DragonHeart': 'Терания',  # Сердце дракона
    'Feather': 'Саваннарос',  # Перо
    'Hide': 'Саваннарос',  # Шкура
    'Horn': 'Саваннарос',  # Рог
    'Ivory': 'Саваннарос',  # Слоновая кость
    'Keratin': 'Саваннарос',  # Кератин
    'Leather': 'Саваннарос',  # Кожа выделанная
    'SilkGland': 'Сильвана',  # Шелковая железа
    'SinewCreature': 'Саваннарос',  # Сухожилие
    'Tendon': 'Саваннарос',  # Тендон
    'VenomSac': 'Сильвана',  # Ядовитая железа
    'WhaleBlubber': 'Аквария',  # Китовый жир
    # --- Wood (part2 strays; gen_wood.build() replaces all Wood rows, but these
    # --- roots still pass add(), so they get canonical §21 origins too) ---
    'Acacia': 'Терания',  # §21 first-listed (Терания foothills before Саваннарос)
    'Alder': 'Аэрида',  # §22 Болото Alder/Willow; Willow=Аэрида
    'Ash': 'Аэрида',  # §21
    'Aspen': 'Гласис',  # boreal pioneer
    'Balsa': 'Аквария',  # §21
    'Bamboo': 'Сильвана',  # forest biome
    'Baobab': 'Саваннарос',  # §21
    'Beech': 'Аэрида',  # §21
    'Birch': 'Сильвана',  # §21
    'Boxwood': 'Аэрида',  # temperate understory
    'Cedar': 'Аэрида',  # §21
    'Cork': 'Аэрида',  # cork oak, temperate
    'Driftwood': 'Аквария',  # sea drift
    'Ebony': 'Инсугния',  # §21
    'Elm': 'Аэрида',  # temperate lowland
    'Fir': 'Гласис',  # §21 first-listed (Гласис before Сильвана)
    'Hornbeam': 'Аэрида',  # temperate forest
    'Larch': 'Гласис',  # §21
    'Mahogany': 'Сильвана',  # §21 first-listed (Сильвана before Аквария)
    'Mangrove': 'Аквария',  # §21
    'Maple': 'Аэрида',  # §21
    'Oak': 'Аэрида',  # §21 first-listed (Аэрида before Сильвана)
    'PetrifiedWood': 'Инсугния',  # matches gen_wood Fossilpine=Insugnia (petrified)
    'Pine': 'Гласис',  # boreal (SiberianPine=Гласис §21)
    'Rosewood': 'Аквария',  # §21
    'Sandalwood': 'Инсугния',  # §21
    'Spruce': 'Гласис',  # §21
    'Teak': 'Саваннарос',  # §21
    'Walnut': 'Аэрида',  # temperate
    'Willow': 'Аэрида',  # §21
    'Yew': 'Сильвана',  # §21
}

assert all(v in CONTINENTS for v in ROOT_ORIGIN.values())


def resolve_origin(id_, origin):
    """Fill empty root origins from ROOT_ORIGIN; normalize Latin -> Cyrillic.

    Non-continent special origins ('метеориты') pass through unchanged.
    Unknown empty root fails loudly: new generator rows need a §21/§22 entry.
    """
    o = (origin or '').strip()
    if o:
        return ORIGIN_CANON.get(o, o)
    try:
        return ROOT_ORIGIN[id_]
    except KeyError:
        raise ValueError('root %s has empty origin and no ROOT_ORIGIN entry; '
                         'add it per MATERIALS-TAXONOMY §21/§22' % id_)
