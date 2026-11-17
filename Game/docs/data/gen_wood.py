#!/usr/bin/env python3
"""Wood generator: 1000 species spread across the seven continents.

Design rules:
- Density comes from a real wood family, not invented. Conifers 350-600,
  medium hardwoods 550-780, dense hardwoods 780-1000, very dense 1000-1300,
  light woods 100-350. Strength and hardness follow density with a family factor.
- Every species carries a continent. Silvana gets the most (ancient forest),
  Terania the fewest (volcanic rock, little soil).
- Names are lore-flavoured but built on recognizable wood types so the player can
  reason about them: an ebony-like wood is heavy and dark, a balsa-like one floats.
- Variants use three real axes: maturity x cure x grade.

Output appends to the shared R list from gen_materials_part1.
"""
import itertools
import sys

sys.path.insert(0, r'C:\Users\Hasee\Desktop\projekt\Game\Game\docs\data')
from gen_materials_part1 import add, R

WOOD_TARGET = 1000

# family -> (density base, strength factor MPa per density unit, kth, flammability t_ign)
FAM = {
    'conifer_soft':   (420, 0.145, 0.115, 550),
    'conifer_hard':   (560, 0.170, 0.135, 575),
    'hardwood_light': (450, 0.170, 0.130, 540),
    'hardwood_med':   (660, 0.175, 0.150, 565),
    'hardwood_dense': (860, 0.190, 0.175, 595),
    'hardwood_heavy': (1080, 0.205, 0.195, 615),
    'wood_ultralight':(180, 0.180, 0.055, 520),
    'wood_resinous':  (620, 0.160, 0.140, 530),
    'wood_oily':      (900, 0.185, 0.180, 640),
    'wood_fibrous':   (700, 0.150, 0.155, 560),
}

AFF = {
    'Silvana':   ('Nature', 0.9, 'Life', 0.7),
    'Aerida':    ('Nature', 0.7, 'Life', 0.9),
    'Glacis':    ('Ice', 0.8, 'Nature', 0.6),
    'Terania':   ('Fire', 0.8, 'Nature', 0.5),
    'Aquaria':   ('Water', 0.9, 'Nature', 0.7),
    'Savannaros':('Fire', 0.7, 'Nature', 0.8),
    'Insugnia':  ('Time', 1.4, 'Order', 0.8),
}

# (id, name, continent, family, note)
SPECIES = [
    # ---------------- Silvana: ancient temperate and dark forest
    ('Whisperwood', 'Древо Шепчущей Ветви', 'Silvana', 'hardwood_med', 'living'),
    ('Shadowwood', 'Теневое Древо', 'Silvana', 'hardwood_dense', 'light-absorbing'),
    ('Elderoak', 'Стародуб', 'Silvana', 'hardwood_heavy', ''),
    ('Moonbark', 'Луннокор', 'Silvana', 'hardwood_med', ''),
    ('Starwillow', 'Звёздная Ива', 'Silvana', 'hardwood_light', ''),
    ('Thornwood', 'Терновник', 'Silvana', 'hardwood_dense', ''),
    ('Nightash', 'Ночной Ясень', 'Silvana', 'hardwood_med', ''),
    ('Silverbirch', 'Сребролистная Берёза', 'Silvana', 'hardwood_light', ''),
    ('Mosselm', 'Мшистый Вяз', 'Silvana', 'hardwood_med', ''),
    ('Duskbeech', 'Сумеречный Бук', 'Silvana', 'hardwood_med', ''),
    ('Glowbark', 'Светокор', 'Silvana', 'hardwood_light', 'bioluminescent'),
    ('Hollowthorn', 'Дупляной Терн', 'Silvana', 'hardwood_dense', ''),
    ('Greenheart', 'Зелёное Сердце', 'Silvana', 'hardwood_heavy', ''),
    ('Fernsycamore', 'Папоротниковая Явор', 'Silvana', 'hardwood_light', ''),
    ('Runewood', 'Рунное Древо', 'Silvana', 'hardwood_med', 'resonant'),
    ('Oldpine', 'Стар сосна', 'Silvana', 'conifer_hard', ''),
    ('Silvanfir', 'Сильванская Пихта', 'Silvana', 'conifer_hard', ''),
    ('Druidlarch', 'Друидская Лиственница', 'Silvana', 'conifer_hard', ''),
    ('Wispwood', 'Блуждающий Огонь-Древо', 'Silvana', 'hardwood_light', ''),
    ('Thistlebark', 'Чертополох-Кор', 'Silvana', 'hardwood_med', ''),
    ('Ancientyew', 'Древний Тис', 'Silvana', 'hardwood_heavy', 'toxic'),
    ('Verdantash', 'Зелён Ясень', 'Silvana', 'hardwood_med', ''),
    ('Twinleaf', 'Двулист', 'Silvana', 'wood_fibrous', ''),
    ('Silvanebony', 'Сильванский Эбен', 'Silvana', 'hardwood_heavy', ''),
    ('Hushbark', 'Тихий Кор', 'Silvana', 'hardwood_dense', 'sound-dampening'),
    ('Owlwood', 'Совиное Древо', 'Silvana', 'hardwood_med', ''),
    ('Wyrmroot', 'Змеиный Корень', 'Silvana', 'hardwood_dense', ''),
    ('Dreamwillow', 'Ива Сновидений', 'Silvana', 'hardwood_light', ''),
    ('Emberbark', 'Угольный Кор', 'Silvana', 'wood_resinous', ''),
    ('Truthpine', 'Сосна Правды', 'Silvana', 'conifer_soft', ''),
    ('Gloamwood', 'Мглистое Древо', 'Silvana', 'hardwood_med', ''),
    ('Spirefir', 'Шпиль-Пихта', 'Silvana', 'conifer_hard', ''),
    ('Hazelrun', 'Орешник Рун', 'Silvana', 'hardwood_light', ''),
    ('Wildoak', 'Дикий Дуб', 'Silvana', 'hardwood_dense', ''),
    ('Cindermoss', 'Пепельномшистое', 'Silvana', 'hardwood_med', ''),
    ('Webwood', 'Паутинное Древо', 'Silvana', 'hardwood_light', ''),
    ('Silkpine', 'Шелковая Сосна', 'Silvana', 'conifer_soft', ''),
    ('Darkfir', 'Тёмная Пихта', 'Silvana', 'conifer_hard', ''),
    ('Leafcrown', 'Венценос', 'Silvana', 'hardwood_med', ''),
    ('Thornfir', 'Колючая Пихта', 'Silvana', 'conifer_hard', ''),
    # ---------------- Aerida: fertile, golden, cultivated
    ('Oak', 'Дуб', 'Aerida', 'hardwood_dense', ''),
    ('Beech', 'Бук', 'Aerida', 'hardwood_med', ''),
    ('Ash', 'Ясень', 'Aerida', 'hardwood_med', ''),
    ('Maple', 'Клён', 'Aerida', 'hardwood_med', ''),
    ('Elm', 'Вяз', 'Aerida', 'hardwood_med', ''),
    ('Walnut', 'Орех', 'Aerida', 'hardwood_med', ''),
    ('Cherry', 'Черешня', 'Aerida', 'hardwood_med', ''),
    ('Pear', 'Груша', 'Aerida', 'hardwood_med', ''),
    ('Applewood', 'Яблоня', 'Aerida', 'hardwood_med', ''),
    ('Plumwood', 'Слива', 'Aerida', 'hardwood_med', ''),
    ('Lime', 'Липа', 'Aerida', 'hardwood_light', ''),
    ('Willow', 'Ива', 'Aerida', 'hardwood_light', ''),
    ('Poplar', 'Тополь', 'Aerida', 'hardwood_light', ''),
    ('Alder', 'Ольха', 'Aerida', 'hardwood_light', ''),
    ('Aspen', 'Осина', 'Aerida', 'hardwood_light', ''),
    ('Hornbeam', 'Граб', 'Aerida', 'hardwood_heavy', ''),
    ('Boxwood', 'Самшит', 'Aerida', 'hardwood_heavy', ''),
    ('Yew', 'Тис', 'Aerida', 'hardwood_heavy', 'toxic'),
    ('Holly', 'Падуб', 'Aerida', 'hardwood_dense', ''),
    ('Rowan', 'Рябина', 'Aerida', 'hardwood_med', ''),
    ('Hawthorn', 'Боярышник', 'Aerida', 'hardwood_dense', ''),
    ('GildedWillow', 'Позолоченная Ива', 'Aerida', 'hardwood_light', 'inert'),
    ('Sunwood', 'Солнечное Древо', 'Aerida', 'hardwood_med', 'radiant'),
    ('Goldenoak', 'Золотой Дуб', 'Aerida', 'hardwood_heavy', ''),
    ('Cedaroak', 'Кедродуб', 'Aerida', 'hardwood_dense', ''),
    ('Honeysuckle', 'Жимолость-Древо', 'Aerida', 'wood_fibrous', ''),
    ('Winewood', 'Виноградное Древо', 'Aerida', 'wood_fibrous', ''),
    ('Olivewood', 'Олива', 'Aerida', 'hardwood_heavy', 'oily'),
    ('Chestnut', 'Каштан', 'Aerida', 'hardwood_med', ''),
    ('Sycamore', 'Явор', 'Aerida', 'hardwood_light', ''),
    ('Cedar', 'Кедр', 'Aerida', 'conifer_hard', ''),
    ('Pine', 'Сосна', 'Aerida', 'conifer_soft', ''),
    ('SprruceAerid', 'Аэридская Ель', 'Aerida', 'conifer_soft', ''),
    ('Hazel', 'Лещина', 'Aerida', 'hardwood_light', ''),
    ('Alderbuck', 'Ольховник', 'Aerida', 'hardwood_light', ''),
    ('ServiceTree', 'Рябинник', 'Aerida', 'hardwood_med', ''),
    ('Medlarbush', 'Мушмула', 'Aerida', 'hardwood_med', ''),
    ('Quincewood', 'Айва', 'Aerida', 'hardwood_med', ''),
    ('Peachwood', 'Персик', 'Aerida', 'hardwood_med', ''),
    ('Apricotwood', 'Абрикос', 'Aerida', 'hardwood_med', ''),
    ('Laurel', 'Лавр', 'Aerida', 'hardwood_med', ''),
    ('Myrtle', 'Мирт', 'Aerida', 'hardwood_dense', ''),
    # ---------------- Glacis: boreal, frozen, hard as iron
    ('Spruce', 'Ель', 'Glacis', 'conifer_soft', ''),
    ('Fir', 'Пихта', 'Glacis', 'conifer_hard', ''),
    ('Larch', 'Лиственница', 'Glacis', 'conifer_hard', ''),
    ('SiberianPine', 'Сибирский Кедр', 'Glacis', 'conifer_hard', ''),
    ('DwarfBirch', 'Карликовая Берёза', 'Glacis', 'hardwood_light', ''),
    ('Frostbark', 'Инеевая Кора', 'Glacis', 'hardwood_dense', ''),
    ('Ironbark', 'Железная Кора', 'Glacis', 'hardwood_heavy', ''),
    ('Icewillow', 'Ледяная Ива', 'Glacis', 'hardwood_light', ''),
    ('Permafrostpine', 'Мерзлотная Сосна', 'Glacis', 'conifer_soft', ''),
    ('Snowcrown', 'Снеговенец', 'Glacis', 'conifer_hard', ''),
    ('Blackpine', 'Чёрная Сосна', 'Glacis', 'conifer_hard', ''),
    ('Rimefir', 'Иней-Пихта', 'Glacis', 'conifer_hard', ''),
    ('Wraithwood', 'Призрачное Древо', 'Glacis', 'hardwood_med', ''),
    ('Coldsplinter', 'Холодная Щепа', 'Glacis', 'hardwood_dense', ''),
    ('Deadbark', 'Мертвокор', 'Glacis', 'hardwood_med', ''),
    ('Glacierash', 'Ледниковый Ясень', 'Glacis', 'hardwood_med', ''),
    ('Hoarfrostoak', 'Инеедуб', 'Glacis', 'hardwood_dense', ''),
    ('Mournwillow', 'Плакучая Ива', 'Glacis', 'hardwood_light', 'sorrow'),
    ('Palefir', 'Бледная Пихта', 'Glacis', 'conifer_hard', ''),
    ('Bonewood', 'Костяное Древо', 'Glacis', 'hardwood_heavy', ''),
    ('Silentbirch', 'Немая Берёза', 'Glacis', 'hardwood_light', ''),
    ('Cairnwood', 'Курганное Древо', 'Glacis', 'hardwood_med', ''),
    ('Frostlarch', 'Морозная Лиственница', 'Glacis', 'conifer_hard', ''),
    ('Winteroak', 'Зимний Дуб', 'Glacis', 'hardwood_dense', ''),
    ('Snowash', 'Снежный Ясень', 'Glacis', 'hardwood_med', ''),
    # ---------------- Terania: volcanic, sparse, fiery
    ('Basaltpine', 'Базальтовая Сосна', 'Terania', 'conifer_soft', ''),
    ('Emberfir', 'Угольная Пихта', 'Terania', 'conifer_hard', ''),
    ('Firethorn', 'Огневой Терн', 'Terania', 'hardwood_dense', ''),
    ('ObsidianOak', 'Обсидиановый Дуб', 'Terania', 'hardwood_heavy', ''),
    ('Ashlarch', 'Пепельная Лиственница', 'Terania', 'conifer_hard', ''),
    ('Magmabark', 'Магмокор', 'Terania', 'wood_resinous', 'fireproof'),
    ('Cinderwood', 'Огарковое Древо', 'Terania', 'wood_resinous', ''),
    ('Smolderash', 'Тлеющий Ясень', 'Terania', 'hardwood_med', ''),
    ('Pyroclastwillow', 'Пирокластовая Ива', 'Terania', 'wood_fibrous', ''),
    ('Sulphurbirch', 'Серная Берёза', 'Terania', 'hardwood_light', 'toxic'),
    ('VolcanicEbony', 'Вулканический Эбен', 'Terania', 'hardwood_heavy', ''),
    ('IgneousPine', 'Магматическая Сосна', 'Terania', 'conifer_soft', ''),
    ('Scoriabark', 'Шлакокор', 'Terania', 'hardwood_dense', ''),
    ('HotspringOak', 'Дуб Горячих Ключей', 'Terania', 'hardwood_dense', ''),
    ('Flintwood', 'Кремнёвое Древо', 'Terania', 'hardwood_heavy', ''),
    ('Emberwillow', 'Ива Углей', 'Terania', 'wood_fibrous', ''),
    ('FumarolePine', 'Фумарольная Сосна', 'Terania', 'conifer_soft', ''),
    ('Tuffbark', 'Туфокор', 'Terania', 'hardwood_light', ''),
    ('BasaltBirch', 'Базальтовая Берёза', 'Terania', 'hardwood_light', ''),
    ('Forgewood', 'Кузнечное Древо', 'Terania', 'hardwood_heavy', ''),
    # ---------------- Aquaria: islands, mangrove, tropical
    ('Mangrove', 'Мангр', 'Aquaria', 'hardwood_dense', ''),
    ('Coconut', 'Кокосовая Пальма', 'Aquaria', 'wood_fibrous', ''),
    ('DatePalm', 'Финиковая Пальма', 'Aquaria', 'wood_fibrous', ''),
    ('Bamboo', 'Бамбук', 'Aquaria', 'wood_fibrous', ''),
    ('Mahogany', 'Махагони', 'Aquaria', 'hardwood_dense', ''),
    ('Rosewood', 'Палисандр', 'Aquaria', 'hardwood_heavy', ''),
    ('Teak', 'Тик', 'Aquaria', 'hardwood_med', ''),
    ('Ebony', 'Эбен', 'Aquaria', 'hardwood_heavy', ''),
    ('Balsa', 'Бальса', 'Aquaria', 'wood_ultralight', ''),
    ('Driftwood', 'Плавник', 'Aquaria', 'hardwood_light', ''),
    ('Saltbark', 'Солёная Кора', 'Aquaria', 'hardwood_med', ''),
    ('Coralwood', 'Коралловое Древо', 'Aquaria', 'hardwood_dense', ''),
    ('Tidewood', 'Приливное Древо', 'Aquaria', 'hardwood_med', ''),
    ('SeafoamAsh', 'Пенноморский Ясень', 'Aquaria', 'hardwood_light', ''),
    ('Tropicfir', 'Тропическая Пихта', 'Aquaria', 'conifer_soft', ''),
    ('Stormwood', 'Штормовое Древо', 'Aquaria', 'hardwood_heavy', ''),
    ('Reedwood', 'Тростниковое Древо', 'Aquaria', 'wood_fibrous', ''),
    ('Pearlwood', 'Жемчужное Древо', 'Aquaria', 'hardwood_light', 'nacre'),
    ('Sandaloak', 'Сандаловый Дуб', 'Aquaria', 'hardwood_heavy', 'fragrant'),
    ('Lagoonwood', 'Лагунное Древо', 'Aquaria', 'hardwood_light', ''),
    ('SunscreenFig', 'Фикус-Щит', 'Aquaria', 'hardwood_med', ''),
    ('IslandCedar', 'Островной Кедр', 'Aquaria', 'conifer_hard', ''),
    ('Brinewillow', 'Рассольная Ива', 'Aquaria', 'hardwood_light', ''),
    ('TyphoonPine', 'Тайфунная Сосна', 'Aquaria', 'conifer_hard', ''),
    # ---------------- Savannaros: dry, thorny, fire-adapted
    ('Baobab', 'Баобаб', 'Savannaros', 'wood_ultralight', 'water-storing'),
    ('Acacia', 'Акация', 'Savannaros', 'hardwood_dense', ''),
    ('Shea', 'Ши', 'Savannaros', 'hardwood_med', ''),
    ('Jackalberry', 'Джек-Берри', 'Savannaros', 'hardwood_dense', ''),
    ('Marula', 'Марула', 'Savannaros', 'hardwood_med', ''),
    ('UmbrellaThorn', 'Зонтичный Терн', 'Savannaros', 'hardwood_heavy', ''),
    ('IronwoodSavanna', 'Саваннское Железное Древо', 'Savannaros', 'hardwood_heavy', ''),
    ('Camelthorn', 'Верблюжий Терн', 'Savannaros', 'hardwood_dense', ''),
    ('Mopane', 'Мопане', 'Savannaros', 'hardwood_dense', ''),
    ('Leadwood', 'Свинцовое Древо', 'Savannaros', 'hardwood_heavy', ''),
    ('Buffalothorn', 'Буйволий Терн', 'Savannaros', 'hardwood_heavy', ''),
    ('SavannaPalm', 'Саваннская Пальма', 'Savannaros', 'wood_fibrous', ''),
    ('Fireacacia', 'Огневая Акация', 'Savannaros', 'hardwood_dense', ''),
    ('Dustwood', 'Пыльное Древо', 'Savannaros', 'hardwood_light', ''),
    ('Dryfir', 'Сухая Пихта', 'Savannaros', 'conifer_soft', ''),
    ('Thornbush', 'Терновый Куст', 'Savannaros', 'hardwood_dense', ''),
    ('Sunbake', 'Солнепёк', 'Savannaros', 'hardwood_med', ''),
    ('Sandwood', 'Песчаное Древо', 'Savannaros', 'hardwood_light', ''),
    ('Grasswood', 'Травяное Древо', 'Savannaros', 'wood_fibrous', ''),
    ('Droughtoak', 'Засухоустойчивый Дуб', 'Savannaros', 'hardwood_dense', ''),
    # ---------------- Insugnia: petrified, temporal, alien
    ('StoneBarkTimber', 'Каменная Кора (строевая)', 'Insugnia', 'hardwood_dense', 'petrified'),
    ('ChroniclerTree', 'Дерево-Хроникер', 'Silvana', 'hardwood_dense', 'memory'),
    ('DancingWillow', 'Танцующая Ива', 'Silvana', 'hardwood_light', ''),
    ('WardenBark', 'Кора Хранителя Рощи', 'Silvana', 'wood_oily', ''),
    ('PetrifiedWood', 'Окаменелое Древо', 'Insugnia', 'hardwood_dense', 'petrified'),
    ('Timewood', 'Временное Древо', 'Insugnia', 'hardwood_heavy', 'temporal'),
    ('Chronobark', 'Хронокор', 'Insugnia', 'hardwood_heavy', 'temporal'),
    ('Sandalwood', 'Сандал', 'Insugnia', 'hardwood_heavy', 'fragrant'),
    ('Voidbark', 'Пустотный Кор', 'Insugnia', 'hardwood_dense', 'void-touched'),
    ('Mirrorwood', 'Зеркальное Древо', 'Insugnia', 'hardwood_med', 'reflective'),
    ('Echowood', 'Эхо-Древо', 'Insugnia', 'hardwood_med', 'echoing'),
    ('StasisFir', 'Стазис-Пихта', 'Insugnia', 'conifer_hard', 'temporal'),
    ('Paradoxoak', 'Парадокс-Дуб', 'Insugnia', 'hardwood_heavy', 'chaos'),
    ('Glasswood', 'Стеклянное Древо', 'Insugnia', 'hardwood_med', 'transparent'),
    ('Aetherbark', 'Эфирный Кор', 'Insugnia', 'hardwood_med', 'aether'),
    ('Silentcedar', 'Немой Кедр', 'Insugnia', 'conifer_hard', ''),
    ('Runicwood', 'Руническое Древо', 'Insugnia', 'hardwood_dense', 'resonant'),
    ('Fossilpine', 'Окаменелая Сосна', 'Insugnia', 'conifer_hard', 'petrified'),
    ('Lostwillow', 'Забытая Ива', 'Insugnia', 'hardwood_light', 'memory'),
]

AXES = [
    ('молодое', 'Young', {'strength': 0.78, 'density': 0.90}),
    ('зрелое', 'Mature', {'strength': 1.00, 'density': 1.00}),
    ('спелое', 'Ripe', {'strength': 1.08, 'density': 1.03}),
    ('старовозрастное', 'OldGrowth', {'strength': 1.16, 'density': 1.07}),
], [
    ('свежесрубленное', 'Green', {'density': 1.06, 'strength': 0.90}),
    ('выдержанное', 'Seasoned', {'strength': 1.00, 'density': 1.00}),
    ('камерной сушки', 'KilnDried', {'strength': 1.04, 'density': 0.96}),
    ('вымоченное', 'Waterlogged', {'density': 1.09, 'strength': 0.86}),
], [
    ('строительный', 'Structural', {'strength': 1.10}),
    ('столярный', 'Joinery', {'strength': 1.00}),
    ('токарный', 'Turnery', {'density': 1.02}),
]

SPECIAL_FLAGS = {
    'living': 'living',
    'inert': 'inert',
    'toxic': 'toxic',
    'fragrant': '',
    'fireproof': '',
    'petrified': '',
}


def add_wood(id_, name, continent, family, note, density_mul=1.0, t_melt=0,
             strength_mul=1.0):
    d0, s_ratio, kth, t_ign = FAM[family]
    density = round(d0 * density_mul)
    strength = round(density * s_ratio * strength_mul)
    mohs = round(min(6.5, max(0.4, density / 380.0)), 1)
    a1, a1v, a2, a2v = AFF[continent]
    flags = SPECIAL_FLAGS.get(note, '')
    proc = 'None'
    timeres = 0.0
    memory = 0.0
    if note in ('temporal', 'petrified'):
        proc = 'TimeMagicOnly'
        timeres = 0.9 if note == 'temporal' else 0.4
    if note == 'memory':
        memory = 0.7
    if note == 'inert':
        a1, a1v, a2, a2v = 'None', 0.0, 'None', 0.0
        flags = 'inert'
    add('Wood', 'Wood', id_, name, density,
        t_melt=t_melt if t_melt else t_ign,
        strength=strength, mohs=mohs, kth=kth,
        aff1=a1, aff1v=a1v, aff2=a2, aff2v=a2v,
        memory=memory, timeres=timeres, proc=proc,
        flags=flags, origin=continent)


# Quota per continent. Silvana leads (ancient forest), Terania trails (rock).
QUOTA = {
    'Silvana': 230,
    'Aerida': 190,
    'Aquaria': 150,
    'Glacis': 140,
    'Savannaros': 120,
    'Insugnia': 90,
    'Terania': 80,
}


def _species_jitter(id_):
    """Deterministic per-species offset so two oaks are not identical numbers.

    Range +/-12% on density, +/-8% on strength. Hash of the id, stable across runs.
    """
    h = 0
    for ch in id_:
        h = (h * 131 + ord(ch)) & 0xFFFFFFFF
    d = 1.0 + ((h % 241) - 120) / 1000.0        # 0.880 .. 1.120
    s = 1.0 + (((h >> 8) % 161) - 80) / 1000.0  # 0.920 .. 1.080
    return round(d, 3), round(s, 3)


def build():
    """Build 1000 regional wood entries with per-continent quotas."""
    keep = [r for r in R if r['category'] != 'Wood']
    R.clear()
    R.extend(keep)

    # group species by continent, preserving declared order
    by_cont = {}
    for sp in SPECIES:
        by_cont.setdefault(sp[2], []).append(sp)

    total = 0
    for cont, species in by_cont.items():
        quota = QUOTA.get(cont, 40)
        base_n = len(species)

        # base entries first, each with its own species jitter
        for id_, name, c, family, note in species:
            dj, sj = _species_jitter(id_)
            add_wood(id_, name, c, family, note, density_mul=dj, strength_mul=sj)
            total += 1

        need = quota - base_n
        if need <= 0:
            continue

        # variants round-robin across this continent's species so every tree
        # in a region gets its share of grades, not just the first one
        made = 0
        combo_iter = itertools.product(*AXES)
        combos = list(combo_iter)
        ci = 0
        while made < need:
            progressed = False
            for sp in species:
                if made >= need:
                    break
                if ci >= len(combos):
                    break
                (mru, men, mm), (cru, cen, cm), (gru, gen, gm) = combos[ci]
                id_, name, c, family, note = sp
                dj, sj = _species_jitter(id_)
                vid = f'{id_}_{men}_{cen}_{gen}'
                vname = f'{name} ({mru}, {cru}, {gru})'
                d_mul = dj * mm.get('density', 1.0) * cm.get('density', 1.0)
                s_mul = sj * mm.get('strength', 1.0) * cm.get('strength', 1.0) * \
                        gm.get('strength', 1.0)
                add_wood(vid, vname, c, family, note,
                         density_mul=d_mul, strength_mul=s_mul)
                made += 1
                total += 1
                progressed = True
            ci += 1
            if not progressed:
                break

    return len([r for r in R if r['category'] == 'Wood'])
