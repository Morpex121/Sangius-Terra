#!/usr/bin/env python3
"""Part 7: world-surface pack (DATA-WORLD-1).

Fills the catalog gaps the 1024 m world spec (docs/data/world) exposed: ordinary
(non-magical) grass/groundcover flora, organic soil horizons and unconsolidated
surface deposits, the cryosphere (ice/snow as a material), straw/hay fiber, and
charcoal. Before this pack the meadow and lake-reed prop pools had to borrow the
magical SingingGrass because no ordinary grass existed.

Design discipline (mirrors expand_materials / gen_wood):
- Every row is SELF-OWNED: bases AND their explicit variants are written here and
  marked `_no_expand`, so expand_materials skips them and the existing 4402 rows
  are reproduced byte-for-byte (the global-need truncation is never perturbed).
- Variants use real property axes (moisture x compaction, maturity x preparation,
  purity x age), never random noise. Multipliers match expand_materials' bounds.
- Physics columns (cp/latent/young/porosity/tensile/Ea) and capability flags are
  filled downstream by build_materials.derive_*; organic soil horizons carry a
  manual `decomposes` flag that derive turns into flammable+chars.
- The Ice category is solid water (phystype Water): derive gives water cp/latent;
  build_materials applies a small post-derive mechanical override (ice has shear
  stiffness, a liquid does not).
"""
import itertools
import sys

sys.path.insert(0, r'C:\Users\Hasee\Desktop\projekt\Game\Game\docs\data')
from gen_materials_part1 import add, R


def W(cat, phy, id_, name, density, **kw):
    """Add a self-owned base row; return it for variant generation."""
    add(cat, phy, id_, name, density, **kw)
    r = R[-1]
    r['_no_expand'] = True
    return r


def V(base, axes):
    """Append explicit variants of a self-owned base (same math as expand)."""
    for combo in itertools.product(*axes):
        new = dict(base)
        new['id'] = base['id'] + '_' + '_'.join(c[1] for c in combo)
        new['name'] = f"{base['name']} ({', '.join(c[0] for c in combo)})"
        for _, _, muls in combo:
            for f, m in muls.items():
                if f in ('aff1v', 'aff2v'):
                    new[f] = round(float(new.get(f) or 1.0) * m, 2)
                elif isinstance(new.get(f), (int, float)):
                    v = new[f] * m
                    new[f] = int(round(v)) if isinstance(new[f], int) else round(v, 2)
        new['_no_expand'] = True
        R.append(new)


# ---- shared axes (bounds match expand_materials) ----
MOIST = [('сухой', 'Dry', {'density': 0.92, 'kth': 0.90}),
         ('влажный', 'Moist', {}),
         ('водонасыщенный', 'Saturated', {'density': 1.08, 'kth': 1.10})]
COMP = [('рыхлый', 'Loose', {'density': 0.92, 'strength': 0.85}),
        ('уплотнённый', 'Compacted', {}),
        ('слежавшийся', 'Hardpan', {'density': 1.12, 'strength': 1.20})]
MAT = [('молодое', 'Young', {'density': 0.92, 'aff1v': 0.90}),
       ('зрелое', 'Mature', {}),
       ('плодоносящее', 'Fruiting', {'density': 1.04, 'aff1v': 1.08})]
PREP = [('свежее', 'Fresh', {}), ('сушёное', 'Dried', {'density': 0.72}),
        ('прессованное', 'Pressed', {'density': 1.12})]
PART = [('лист', 'Leaf', {}), ('цветок', 'Flower', {'density': 0.85}),
        ('корень', 'Root', {'density': 1.15}), ('семя', 'Seed', {'density': 1.10})]
SHRUB_PART = [('лист', 'Leaf', {}), ('ветвь', 'Branch', {'density': 1.10}),
              ('корень', 'Root', {'density': 1.15}), ('ягода', 'Berry', {'density': 0.90})]
ICE_PURE = [('чистый', 'Clear', {}), ('с пузырьками', 'Bubbly', {'density': 0.94}),
            ('с примесями', 'Dirty', {'density': 1.06, 'kth': 1.05})]
ICE_AGE = [('свежий', 'Fresh', {}), ('годовалый', 'YearOld', {'density': 1.03}),
           ('многолетний', 'MultiYear', {'density': 1.06})]
FIB_PREP = [('зелёный', 'Green', {'density': 1.05}), ('сушёный', 'Dried', {'density': 0.85}),
            ('выветренный', 'Weathered', {'density': 0.90, 'strength': 0.90})]
FIB_FORM = [('россыпь', 'Loose', {'density': 0.85}), ('тюк', 'Baled', {'density': 1.15}),
            ('сечка', 'Chopped', {})]

# ============================================================ SOIL: organic horizons
# (id, name, rho, kth, mohs, aff1, aff1v, aff2, aff2v, origin, flags)
ORGANIC_SOIL = [
    ('Humus', 'Гумус', 350, 0.25, 1.0, 'Nature', 0.8, 'Life', 0.6, 'Аэрида', 'decomposes'),
    ('LeafLitter', 'Лесная Подстилка', 200, 0.15, 0.8, 'Nature', 0.7, 'Life', 0.5, 'Сильвана', 'decomposes'),
    ('Turf', 'Дернина', 600, 0.30, 1.2, 'Nature', 0.8, 'Life', 0.7, 'Аэрида', 'decomposes'),
    ('Compost', 'Компост', 500, 0.30, 1.0, 'Life', 0.8, 'Nature', 0.6, 'Аэрида', 'decomposes'),
    ('Manure', 'Навоз', 700, 0.35, 1.0, 'Life', 0.7, 'Nature', 0.5, 'Саваннарос', 'decomposes'),
    ('Mulch', 'Мульча', 250, 0.15, 0.7, 'Nature', 0.6, 'Life', 0.4, 'Аэрида', 'decomposes'),
    ('WoodChips', 'Древесная Щепа', 300, 0.15, 0.9, 'Nature', 0.5, 'Life', 0.4, 'Сильвана', 'decomposes'),
    ('BarkMulch', 'Коровая Мульча', 280, 0.15, 0.9, 'Nature', 0.5, 'Life', 0.4, 'Сильвана', 'decomposes'),
    ('Mud', 'Грязь', 1600, 0.60, 1.0, 'Nature', 0.5, 'Ice', 0.4, 'Аквария', ''),
    ('WoodAsh', 'Древесная Зола', 400, 0.20, 1.0, 'Order', 0.4, 'Fire', 0.3, 'Терания', 'dust'),
]
for id_, name, rho, kth, mohs, a1, a1v, a2, a2v, org, fl in ORGANIC_SOIL:
    b = W('Soil', 'Soil', id_, name, rho, kth=kth, mohs=mohs,
          aff1=a1, aff1v=a1v, aff2=a2, aff2v=a2v, origin=org, flags=fl)
    V(b, [MOIST, COMP])

# ============================================================ SOIL: unconsolidated deposits
DEPOSIT_SOIL = [
    ('Scree', 'Осыпь', 1700, 0.40, 2.0, 'Nature', 0.4, 'None', 1.0, 'Терания'),
    ('Colluvium', 'Коллювий', 1600, 0.45, 1.5, 'Nature', 0.5, 'None', 1.0, 'Аэрида'),
    ('Alluvium', 'Аллювий', 1500, 0.50, 1.2, 'Nature', 0.6, 'Life', 0.4, 'Аквария'),
    ('Till', 'Морена', 1800, 0.50, 2.0, 'Nature', 0.4, 'Ice', 0.5, 'Гласис'),
    ('Saprolite', 'Сапролит', 1400, 0.40, 1.5, 'Nature', 0.5, 'None', 1.0, 'Сильвана'),
    ('Marl', 'Мергель', 1500, 0.50, 1.5, 'Order', 0.4, 'Nature', 0.5, 'Аэрида'),
    ('PlayaClay', 'Такыровая Глина', 1600, 0.60, 1.5, 'Order', 0.4, 'None', 1.0, 'Саваннарос'),
    ('DuneSand', 'Дюнный Песок', 1500, 0.30, 1.0, 'Wind', 0.6, 'Nature', 0.4, 'Саваннарос'),
    ('BeachSand', 'Пляжный Песок', 1550, 0.35, 1.0, 'Ice', 0.5, 'Nature', 0.5, 'Аквария'),
    ('OutwashSand', 'Зандровый Песок', 1500, 0.30, 1.0, 'Ice', 0.5, 'Nature', 0.4, 'Гласис'),
    ('Cobbles', 'Булыжник', 1750, 0.50, 2.5, 'Nature', 0.4, 'None', 1.0, 'Гласис'),
    ('Boulders', 'Валуны', 1800, 0.50, 3.0, 'Nature', 0.4, 'None', 1.0, 'Гласис'),
    ('VolcanicCinder', 'Вулканический Шлак', 1200, 0.25, 1.5, 'Fire', 0.7, 'Nature', 0.4, 'Терания'),
]
for id_, name, rho, kth, mohs, a1, a1v, a2, a2v, org in DEPOSIT_SOIL:
    b = W('Soil', 'Soil', id_, name, rho, kth=kth, mohs=mohs,
          aff1=a1, aff1v=a1v, aff2=a2, aff2v=a2v, origin=org)
    V(b, [MOIST, COMP])

# ============================================================ FLORA: ordinary grasses
GRASS = [
    ('MeadowGrass', 'Луговая Трава', 250, 'Аэрида'),
    ('SteppeGrass', 'Степная Трава', 220, 'Саваннарос'),
    ('SavannaGrass', 'Саванная Трава', 240, 'Саваннарос'),
    ('TundraGrass', 'Тундровая Трава', 180, 'Гласис'),
    ('AlpineGrass', 'Альпийская Трава', 200, 'Терания'),
    ('WetlandGrass', 'Болотная Трава', 260, 'Аквария'),
    ('SaltGrass', 'Солончаковая Трава', 280, 'Саваннарос'),
    ('DuneGrass', 'Дюнная Трава', 230, 'Аквария'),
    ('PrairieGrass', 'Прерийная Трава', 240, 'Саваннарос'),
    ('BambooGrass', 'Бамбуковая Трава', 400, 'Аквария'),
]
for id_, name, rho, org in GRASS:
    b = W('Flora', 'Flesh', id_, name, rho, kth=0.08, mohs=0.4,
          aff1='Nature', aff1v=0.8, aff2='Life', aff2v=0.6, origin=org)
    V(b, [MAT, PREP])

# sedges / rushes
SEDGE = [
    ('Sedge', 'Осока', 300, 'Аэрида'), ('Rush', 'Ситник', 280, 'Аквария'),
    ('Cattail', 'Рогоз', 320, 'Аквария'), ('Bulrush', 'Камыш', 300, 'Аквария'),
]
for id_, name, rho, org in SEDGE:
    b = W('Flora', 'Flesh', id_, name, rho, kth=0.09, mohs=0.5,
          aff1='Nature', aff1v=0.7, aff2='Ice', aff2v=0.5, origin=org)
    V(b, [MAT, PREP])

# mosses / lichens (preparation only)
MOSS = [
    ('OrdinaryMoss', 'Обыкновенный Мох', 200, 'Сильвана'),
    ('Sphagnum', 'Сфагнум', 150, 'Гласис'),
    ('PeatMoss', 'Торфяной Мох', 160, 'Гласис'),
    ('HaircapMoss', 'Кукушкин Лён', 180, 'Сильвана'),
    ('OrdinaryLichen', 'Обыкновенный Лишайник', 250, 'Гласис'),
    ('ReindeerLichen', 'Ягель', 220, 'Гласис'),
]
for id_, name, rho, org in MOSS:
    b = W('Flora', 'Flesh', id_, name, rho, kth=0.07, mohs=0.3,
          aff1='Nature', aff1v=0.7, aff2='Life', aff2v=0.5, origin=org)
    V(b, [PREP])

# ferns / allies
FERN = [
    ('OrdinaryFern', 'Обыкновенный Папоротник', 350, 'Сильвана'),
    ('Bracken', 'Орляк', 340, 'Сильвана'),
    ('Horsetail', 'Хвощ', 300, 'Аэрида'),
    ('Clubmoss', 'Плаун', 280, 'Гласис'),
]
for id_, name, rho, org in FERN:
    b = W('Flora', 'Flesh', id_, name, rho, kth=0.08, mohs=0.4,
          aff1='Nature', aff1v=0.7, aff2='Life', aff2v=0.5, origin=org)
    V(b, [MAT, PREP])

# herbs / flowers (part x preparation)
HERB = [
    ('Clover', 'Клевер', 260, 'Аэрида'), ('MeadowFlower', 'Луговые Цветы', 240, 'Аэрида'),
    ('Dandelion', 'Одуванчик', 250, 'Аэрида'), ('Thistle', 'Чертополох', 300, 'Саваннарос'),
    ('Fireweed', 'Иван-чай', 280, 'Гласис'), ('Heather', 'Вереск', 320, 'Гласис'),
    ('Yarrow', 'Тысячелистник', 270, 'Аэрида'), ('Chamomile', 'Ромашка', 250, 'Аэрида'),
    ('Bluebell', 'Колокольчик', 240, 'Сильвана'), ('Poppy', 'Мак', 250, 'Саваннарос'),
    ('Daisy', 'Маргаритка', 240, 'Аэрида'), ('Mint', 'Мята', 260, 'Аквария'),
    ('Sage', 'Шалфей', 270, 'Саваннарос'),
]
for id_, name, rho, org in HERB:
    b = W('Flora', 'Flesh', id_, name, rho, kth=0.08, mohs=0.4,
          aff1='Nature', aff1v=0.7, aff2='Life', aff2v=0.6, origin=org)
    V(b, [PART, PREP])

# shrubs (part x preparation)
SHRUB = [
    ('ScrubBush', 'Кустарник', 500, 'Саваннарос'),
    ('WillowShrub', 'Ивовый Кустарник', 480, 'Аэрида'),
    ('JuniperShrub', 'Можжевеловый Кустарник', 520, 'Гласис'),
    ('HeathShrub', 'Вересковый Кустарник', 490, 'Гласис'),
]
for id_, name, rho, org in SHRUB:
    b = W('Flora', 'Flesh', id_, name, rho, kth=0.10, mohs=0.8, strength=20,
          aff1='Nature', aff1v=0.7, aff2='Life', aff2v=0.5, origin=org)
    V(b, [SHRUB_PART, PREP])

# algae / fungi (maturity x preparation)
ALGAE = [
    ('OrdinaryAlgae', 'Обыкновенные Водоросли', 400, 'Аквария'),
    ('Kelp', 'Ламинария', 450, 'Аквария'),
    ('OrdinaryMushroom', 'Обыкновенный Гриб', 350, 'Сильвана'),
    ('Mycelium', 'Мицелий', 300, 'Сильвана'),
    ('Puffball', 'Дождевик', 320, 'Аэрида'),
]
for id_, name, rho, org in ALGAE:
    b = W('Flora', 'Flesh', id_, name, rho, kth=0.10, mohs=0.5,
          aff1='Nature', aff1v=0.6, aff2='Life', aff2v=0.5, origin=org)
    V(b, [MAT, PREP])

# tree parts / misc
TREELIKE = [
    ('TreeLeaf', 'Древесный Лист', 220, 'Сильвана'),
    ('Needle', 'Хвоя', 260, 'Гласис'),
    ('ReedGrass', 'Тростник', 350, 'Аквария'),
    ('MossMat', 'Моховая Подушка', 210, 'Гласис'),
]
for id_, name, rho, org in TREELIKE:
    b = W('Flora', 'Flesh', id_, name, rho, kth=0.08, mohs=0.4,
          aff1='Nature', aff1v=0.7, aff2='Life', aff2v=0.5, origin=org)
    V(b, [MAT, PREP])

# ============================================================ ICE: cryosphere (solid water)
# (id, name, rho, kth, mohs, aff1, aff1v, aff2, aff2v, origin)
ICE_BASE = [
    ('Ice', 'Лёд', 917, 2.2, 1.5, 'Ice', 1.0, 'Nature', 0.5, 'Гласис'),
    ('LakeIce', 'Озёрный Лёд', 910, 2.1, 1.5, 'Ice', 0.9, 'Nature', 0.5, 'Аквария'),
    ('RiverIce', 'Речной Лёд', 900, 2.0, 1.4, 'Ice', 0.9, 'Motion', 0.6, 'Аэрида'),
    ('SeaIce', 'Морской Лёд', 900, 1.9, 1.3, 'Ice', 1.0, 'Order', 0.4, 'Аквария'),
    ('GlacierIce', 'Ледниковый Лёд', 917, 2.3, 1.6, 'Ice', 1.2, 'Time', 0.6, 'Гласис'),
    ('IceCrust', 'Ледяная Корка', 850, 1.8, 1.4, 'Ice', 0.9, 'Nature', 0.4, 'Гласис'),
]
for id_, name, rho, kth, mohs, a1, a1v, a2, a2v, org in ICE_BASE:
    b = W('Ice', 'Water', id_, name, rho, t_melt=273.15, t_boil=373.15,
          kth=kth, mohs=mohs, aff1=a1, aff1v=a1v, aff2=a2, aff2v=a2v, origin=org)
    V(b, [ICE_PURE, ICE_AGE])

SNOW_BASE = [
    ('Snow', 'Снег', 200, 0.10, 0.3, 'Ice', 0.8, 'Гласис',
     [('свежий', 'Fresh', {}), ('настовый', 'Drifted', {'density': 1.3}), ('фирнистый', 'Crusted', {'density': 1.6})]),
    ('PackedSnow', 'Уплотнённый Снег', 400, 0.30, 0.6, 'Ice', 0.8, 'Гласис',
     [('рыхлый', 'Loose', {'density': 0.85}), ('плотный', 'Dense', {'density': 1.15}), ('ледянистый', 'Icy', {'density': 1.3})]),
    ('Firn', 'Фирн', 650, 0.80, 1.0, 'Ice', 0.9, 'Гласис',
     [('молодой', 'Young', {'density': 0.9}), ('зрелый', 'Mature', {}), ('грязный', 'Dirty', {'density': 1.05, 'kth': 1.05})]),
    ('Hoarfrost', 'Иней', 150, 0.08, 0.2, 'Ice', 0.7, 'Гласис',
     [('лёгкий', 'Light', {'density': 0.8}), ('плотный', 'Heavy', {'density': 1.2}), ('перистый', 'Feather', {'density': 0.9})]),
]
for id_, name, rho, kth, mohs, a1, a1v, org, axes in SNOW_BASE:
    b = W('Ice', 'Water', id_, name, rho, t_melt=273.15, t_boil=373.15,
          kth=kth, mohs=mohs, aff1=a1, aff1v=a1v, aff2='None', aff2v=1.0, origin=org)
    V(b, [axes])

# ============================================================ FIBER: straw / hay
STRAW = [
    ('Straw', 'Солома', 150, 60, 'Аэрида'), ('Hay', 'Сено', 180, 50, 'Аэрида'),
    ('Thatch', 'Соломенная Кровля', 200, 80, 'Саваннарос'),
    ('Chaff', 'Мякина', 120, 30, 'Аэрида'), ('Husk', 'Шелуха', 140, 40, 'Аквария'),
    ('ReedFiber', 'Тростниковое Волокно', 300, 120, 'Аквария'),
]
for id_, name, rho, strength, org in STRAW:
    b = W('Fiber', 'Fiber', id_, name, rho, kth=0.06, mohs=0.5, strength=strength,
          aff1='Nature', aff1v=0.6, aff2='Life', aff2v=0.4, origin=org)
    V(b, [FIB_PREP, FIB_FORM])

# ============================================================ SOIL: carbonaceous residues
# Charcoal / charred wood / biochar are ground residues and soil amendments left by
# fire. phystype Wood -> flammable/chars/decompose derive correctly; category Soil
# (not Rock) keeps the Rock tensile<compressive mechanics invariant untouched and
# stays out of gen_wood's Wood-category rebuild. No variants (a residue, not a grade).
W('Soil', 'Wood', 'Charcoal', 'Древесный Уголь', 300, kth=0.10, mohs=1.5,
  aff1='Fire', aff1v=1.2, aff2='Nature', aff2v=0.4, origin='Терания')
W('Soil', 'Wood', 'CharredWood', 'Обугленная Древесина', 250, kth=0.09, mohs=1.2,
  aff1='Fire', aff1v=0.8, aff2='Death', aff2v=0.4, origin='Терания')
W('Soil', 'Wood', 'Biochar', 'Биоуголь', 280, kth=0.10, mohs=1.4,
  aff1='Fire', aff1v=0.9, aff2='Order', aff2v=0.4, origin='Аэрида')
