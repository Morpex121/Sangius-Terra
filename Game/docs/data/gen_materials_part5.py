#!/usr/bin/env python3
"""Part 5: Savannaros region materials.

Savannaros had zero entries - a continent with no resources is not a continent.
This part gives it bone/horn/leather industry, savanna crops, laterite and
evaporite mineralogy, and the glass-and-bead trade goods the lore implies.
"""
import sys
sys.path.insert(0, r'C:\Users\Hasee\Desktop\projekt\Game\Game\docs\data')
from gen_materials_part1 import add, R


def F(cat, phy, id_, name, density, t_melt=0, t_boil=0, strength=0, mohs=0, kth=0,
      elec=0, aff1="None", aff1v=1.0, aff2="None", aff2v=1.0, lifedrain=0.0,
      memory=0.0, timeres=0.0, proc="None", flags="", origin="Саваннарос",
      yield_pct=0, gangue=""):
    add(cat, phy, id_, name, density, t_melt, t_boil, strength, mohs, kth, elec,
        aff1, aff1v, aff2, aff2v, lifedrain, memory, timeres, proc, flags, origin,
        yield_pct, gangue)


# ---- mineralogy: laterite crust, evaporites, salt pans
F("Ore", "Stone", "LateriteOre", "Латеритовая Руда", 1850, mohs=3.0, kth=0.6,
  aff1="Nature", aff1v=0.5, yield_pct=38, gangue="Granite")
F("Ore", "Stone", "TronaOre", "Трона", 2210, mohs=2.5, kth=0.8,
  aff1="Order", aff1v=0.5, yield_pct=0, gangue="RockSalt")
F("Ore", "Stone", "NatronSalt", "Натрон", 1900, mohs=2.0, kth=0.9,
  aff1="Order", aff1v=0.4, aff2="Ice", aff2v=0.5, flags="edible")
F("Ore", "Stone", "SavannaFlint", "Саваннский Кремень", 2600, mohs=7.0, kth=3.0,
  aff1="Knowledge", aff1v=0.5)
F("Ore", "Stone", "RedOchre", "Красная Охра", 2900, mohs=3.5, kth=1.2,
  aff1="Fire", aff1v=0.6, aff2="Blood", aff2v=0.5)
F("Ore", "Stone", "WhiteClay", "Белая Глина", 1750, mohs=2.5, kth=0.9,
  aff1="Order", aff1v=0.6, aff2="Life", aff2v=0.4)
F("Rock", "Stone", "SavannaGranite", "Гранит Саванны", 2680, t_melt=1500, strength=145,
  mohs=6.5, kth=2.4, aff1="Nature", aff1v=0.6, aff2="Fire", aff2v=0.5)
F("Rock", "Stone", "Calcrete", "Калькрет", 2400, t_melt=1450, strength=70,
  mohs=4.0, kth=1.8, aff1="Order", aff1v=0.5, aff2="Nature", aff2v=0.4)
F("Rock", "Stone", "Ferricrete", "Феррикрет", 3100, t_melt=1550, strength=190,
  mohs=6.0, kth=2.2, aff1="Order", aff1v=0.6, aff2="Motion", aff2v=0.5)
F("Soil", "Soil", "SavannaSoil", "Красно-бурая Почва", 1400, kth=0.45,
  aff1="Nature", aff1v=0.9, aff2="Life", aff2v=0.8)
F("Soil", "Soil", "SaltPanSoil", "Соровый Солончак", 1700, mohs=2.0, kth=0.7,
  aff1="Order", aff1v=0.6, aff2="Ice", aff2v=0.5)

# ---- industry: bone, horn, hide, sinew - the lore says bone weapons are standard
F("Creature", "Flesh", "SavannaBone", "Кость Антилопы", 1850, t_melt=1600, strength=120,
  mohs=4.8, kth=0.30, aff1="Death", aff1v=0.8, aff2="Motion", aff2v=0.6)
F("Creature", "Flesh", "SavannaHorn", "Рог Буйвола", 1280, strength=95, mohs=3.0,
  kth=0.24, aff1="Nature", aff1v=0.8, aff2="Motion", aff2v=0.6)
F("Creature", "Flesh", "SavannaHide", "Шкура Антилопы", 880, strength=22, mohs=1.0,
  kth=0.13, aff1="Nature", aff1v=0.5, aff2="Life", aff2v=0.4)
F("Creature", "Flesh", "SavannaSinew", "Жила Буйвола", 1090, strength=850, mohs=1.2,
  kth=0.09, aff1="Motion", aff1v=1.2, aff2="Life", aff2v=0.5)
F("Creature", "Flesh", "LionFang", "Клык Льва", 1750, strength=140, mohs=5.0,
  kth=0.28, aff1="Death", aff1v=1.0, aff2="Motion", aff2v=0.7)
F("Creature", "Flesh", "OstrichFeather", "Перо Страуса", 280, strength=18, mohs=0.4,
  kth=0.05, aff1="Air", aff1v=1.0, aff2="Nature", aff2v=0.5)
F("Creature", "Flesh", "ElephantIvory", "Слоновая Кость Саванн", 1920, strength=105,
  mohs=4.6, kth=0.31, aff1="Order", aff1v=0.8, aff2="Death", aff2v=0.6)

# ---- fibre and cloth: the bead-and-linen trade
F("Fiber", "Fiber", "BaobabFiber", "Волокно Баобаба", 1350, strength=520, mohs=1.0,
  kth=0.05, aff1="Nature", aff1v=0.6, aff2="Water", aff2v=0.5)
F("Fiber", "Fiber", "AloeFiber", "Волокно Алоэ", 1420, strength=610, mohs=1.0,
  kth=0.05, aff1="Life", aff1v=0.8, aff2="Nature", aff2v=0.5)
F("Cloth", "Fiber", "SavannaCloth", "Саваннское Полотно", 1390, strength=480, mohs=1.0,
  kth=0.05, aff1="Nature", aff1v=0.5, aff2="Air", aff2v=0.6)
F("Ceramic", "Crystal", "BeadGlass", "Бисерное Стекло", 2450, t_melt=950, strength=35,
  mohs=5.0, kth=1.0, aff1="Order", aff1v=0.7, aff2="Illusion", aff2v=0.5)

# ---- food: sorghum, millet, dairy, game
F("Food", "Food", "SavannaSorghum", "Саваннское Сорго", 740, kth=0.11,
  aff1="Nature", aff1v=0.9, aff2="Life", aff2v=0.9, flags="edible")
F("Food", "Food", "SavannaMillet", "Просо Саванны", 755, kth=0.11,
  aff1="Nature", aff1v=0.8, aff2="Life", aff2v=0.8, flags="edible")
F("Food", "Food", "CattleMilk", "Молоко Коровы", 1032, kth=0.55,
  aff1="Life", aff1v=1.2, aff2="Nature", aff2v=0.6, flags="edible")
F("Food", "Food", "DriedMeat", "Вяленое Мясо Саванны", 810, strength=9, mohs=1.2,
  kth=0.25, aff1="Life", aff1v=1.0, aff2="Fire", aff2v=0.8, flags="edible")
F("Food", "Food", "BaobabFruit", "Плод Баобаба", 800, kth=0.42,
  aff1="Life", aff1v=1.1, aff2="Nature", aff2v=0.9, flags="edible")
F("Food", "Food", "SavannaHoney", "Мёд Саванны", 1430, kth=0.50,
  aff1="Life", aff1v=1.3, aff2="Order", aff2v=0.6, flags="edible")

# ---- liquid: seasonal water, milk, and the ritual drink
F("Liquid", "Water", "SavannaWater", "Вода Саванны", 1000, t_melt=273, t_boil=373,
  kth=0.60, aff1="None", aff1v=1.0, aff2="Water", aff2v=1.0)
F("Liquid", "Water", "MilletBeer", "Просовое Пиво", 1030, kth=0.55,
  aff1="Life", aff1v=0.9, aff2="Chaos", aff2v=0.5, flags="edible")
F("Liquid", "Water", "BloodDrink", "Кровавый Напиток", 1055, kth=0.52,
  aff1="Blood", aff1v=1.5, aff2="Life", aff2v=0.9, flags="edible")

# ---- magic: the lore gives Savannaros no great ore, so its magic is bone and blood
F("MagicOre", "Stone", "SunBoneOre", "Солнечная Костяная Руда", 1950, mohs=4.5, kth=0.35,
  aff1="Death", aff1v=1.4, aff2="Fire", aff2v=1.1, origin="Саваннарос")
F("Alchemical", "Crystal", "SavannaBloodSalt", "Кровавая Соль", 2050, mohs=2.5, kth=0.8,
  aff1="Blood", aff1v=1.7, aff2="Order", aff2v=0.9, origin="Саваннарос")
