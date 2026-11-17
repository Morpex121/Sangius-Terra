#!/usr/bin/env python3
"""Part 6: materials introduced by BESTIARY-CANON-APPENDIX.md.

Wood-source entries (ChroniclerTree, DancingWillow, WardenBark) are NOT here:
gen_wood.build() replaces the whole Wood category, so those live in gen_wood.SPECIES.
"""
import sys
sys.path.insert(0, r'C:\Users\Hasee\Desktop\projekt\Game\Game\docs\data')
from gen_materials_part1 import add, R


def F(cat, phy, id_, name, density, t_melt=0, t_boil=0, strength=0, mohs=0, kth=0,
      elec=0, aff1="None", aff1v=1.0, aff2="None", aff2v=1.0, lifedrain=0.0,
      memory=0.0, timeres=0.0, proc="None", flags="", origin="", yield_pct=0,
      gangue=""):
    add(cat, phy, id_, name, density, t_melt, t_boil, strength, mohs, kth, elec,
        aff1, aff1v, aff2, aff2v, lifedrain, memory, timeres, proc, flags, origin,
        yield_pct, gangue)


# ---- AERIDA flora
F("Food", "Food", "GoldenRice", "Золотой Рис Изобилия", 1900, mohs=3.0, kth=0.4,
  aff1="Order", aff1v=1.2, aff2="Life", aff2v=0.5, origin="Аэрида")
F("Food", "Food", "WhisperingWheat", "Шепчущая Пшеница", 760, kth=0.12,
  aff1="Illusion", aff1v=1.4, aff2="Life", aff2v=0.8, flags="edible|addictive",
  origin="Аэрида")
F("Flora", "Flesh", "BleedingIvy", "Кровоточащий Плющ", 620, strength=12, mohs=0.8,
  kth=0.10, aff1="Blood", aff1v=1.3, aff2="Life", aff2v=0.7, lifedrain=0.2,
  origin="Аэрида")
F("Flora", "Flesh", "EchoFlower", "Эхо-Цветы", 300, mohs=0.5, kth=0.07,
  aff1="Memory", aff1v=1.5, aff2="Death", aff2v=0.8, memory=0.9, origin="Аэрида")

# ---- GLACIS flora
F("Flora", "Flesh", "SteelMoss", "Стальной Мох", 2100, strength=90, mohs=4.0, kth=12.0,
  aff1="Ice", aff1v=0.8, aff2="Order", aff2v=0.6, origin="Гласис")
F("Flora", "Crystal", "SilenceMushroom", "Кристальные Грибы Безмолвия", 1400, mohs=3.5,
  kth=1.6, aff1="Death", aff1v=1.0, aff2="Order", aff2v=0.7, flags="silencing",
  origin="Гласис")
F("Flora", "Flesh", "BlindOrchid", "Слепые Орхидеи", 420, mohs=0.6, kth=0.09,
  aff1="Knowledge", aff1v=1.6, aff2="Illusion", aff2v=0.8, origin="Гласис")

# ---- SILVANA flora
F("Flora", "Flesh", "SingingGrass", "Поющие Травы", 280, mohs=0.4, kth=0.06,
  aff1="Life", aff1v=1.2, aff2="Illusion", aff2v=0.7, origin="Сильвана")

# ---- TERANIA flora
F("Flora", "Flesh", "LavaVine", "Лавовые Лианы", 2400, t_melt=1500, strength=60, mohs=3.0,
  kth=8.0, aff1="Fire", aff1v=1.9, aff2="Nature", aff2v=0.6, flags="volatile",
  origin="Терания")
F("Flora", "Flesh", "SmokeCactus", "Дымчатый Кактус", 700, strength=25, mohs=2.0, kth=0.2,
  aff1="Illusion", aff1v=1.6, aff2="Fire", aff2v=0.6, origin="Терания")

# ---- SAVANNAROS flora
F("Flora", "Flesh", "SteelGrass", "Стальные Травы", 1800, strength=400, mohs=5.5, kth=0.3,
  aff1="Order", aff1v=0.8, aff2="Motion", aff2v=0.7, origin="Саваннарос")
F("Flora", "Flesh", "RunningBush", "Бегущий Куст", 600, strength=40, mohs=1.2, kth=0.15,
  aff1="Motion", aff1v=1.4, aff2="Nature", aff2v=0.9, flags="mobile",
  origin="Саваннарос")

# ---- AQUARIA flora
F("Flora", "Crystal", "DreamCoral", "Коралл-Сновидец", 2650, mohs=3.5, kth=2.2,
  aff1="Illusion", aff1v=1.5, aff2="Time", aff2v=0.6, memory=0.8, origin="Аквария")
F("Flora", "Flesh", "SingingAlgae", "Поющие Водоросли", 1050, mohs=0.5, kth=0.55,
  aff1="Water", aff1v=1.7, aff2="Motion", aff2v=1.0, origin="Аквария")

# ---- INSUGNIA and ancient materials
F("Crystal", "Crystal", "ChronoGlass", "Застывшее Время", 2600, t_melt=1700, strength=45,
  mohs=6.5, kth=2.0, aff1="Time", aff1v=2.0, aff2="Order", aff2v=0.9, timeres=1.0,
  proc="TimeMagicOnly", origin="Инсугния")
F("MagicAlloy", "Metal", "AncientAlloy", "Металл Забвенной Эпохи", 9200, t_melt=2100,
  strength=980, mohs=7.0, kth=30.0, aff1="Space", aff1v=1.5, aff2="Order", aff2v=1.2,
  proc="WillOnly", origin="Инсугния")
F("Crystal", "Crystal", "ShardFragment", "Осколок Реальности", 2200, strength=40, mohs=6.0,
  kth=2.5, aff1="Chaos", aff1v=2.2, aff2="Space", aff2v=1.4, proc="WillOnly",
  origin="Инсугния")

# ---- creature and craft byproducts
F("Fiber", "Fiber", "MummifiedFiber", "Мумифицированное Волокно", 700, strength=120,
  mohs=1.5, kth=0.12, aff1="Death", aff1v=1.1, aff2="Life", aff2v=-0.4, origin="Аэрида")
F("Creature", "Flesh", "CryptBone", "Кость Склепа", 1950, t_melt=1600, strength=140,
  mohs=5.2, kth=0.33, aff1="Death", aff1v=1.4, aff2="Blood", aff2v=0.9, origin="Гласис")
F("Other", "Fiber", "Parchment", "Пергамент", 800, strength=35, mohs=1.0, kth=0.13,
  aff1="Order", aff1v=1.3, aff2="Memory", aff2v=0.9, memory=0.5, flags="flammable",
  origin="Гласис")
F("Other", "Crystal", "SealingWax", "Сургуч", 950, t_melt=340, strength=10, mohs=1.5,
  kth=0.2, aff1="Order", aff1v=1.4, aff2="Illusion", aff2v=0.7, origin="Гласис")
