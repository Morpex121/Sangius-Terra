#!/usr/bin/env python3
"""Sangius Terra material dataset generator.

Emits docs/data/materials.csv plus a count summary.
Every row: physics for the engine, affinity for the rune system, flags for crafting.

Columns
  id            stable identifier, matches MaterialId in UMaterialData
  name          display name (Russian, as in the canon)
  category      Ore|Metal|Alloy|Rock|Soil|Wood|Fiber|Cloth|Food|Liquid|
                Crystal|Gem|Ceramic|MagicOre|MagicAlloy|Alchemical|Flora|
                Creature|Other
  phystype      EMaterialType: Stone|Wood|Metal|Water|Flesh|Crystal|Air|Soil|Fiber|Food
  density       kg/m3
  t_melt        K, 0 = not applicable
  t_boil        K, 0 = not applicable
  strength      tensile MPa, 0 = not applicable
  mohs          Mohs hardness, 0 = not applicable
  kth           thermal conductivity W/m*K
  elec          electrical conductivity, % of copper
  aff1/aff1v    primary magic school and coefficient (1.0 neutral, 0 blocked, <0 absorbs)
  aff2/aff2v    secondary school and coefficient
  lifedrain     0..1 passive LifeForce drain
  memory        0..1 memory storage capacity
  timeres       0..1 time-magic accumulator
  proc          EProcessingConstraint
  flags         pipe-separated: inert corrosive edible toxic dust paramagnetic
  origin        continent / region
  yield_pct     ore only: metal content, else 0
  gangue        ore only: gangue material id, else empty
"""

import csv
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
# Gate A refined: durable origin fill + Latin->Cyrillic normalization at the
# single choke point every part (and gen_wood) funnels through. See root_origins.py.
from root_origins import resolve_origin

R = []  # rows

def add(cat, phy, id_, name, density, t_melt=0, t_boil=0, strength=0, mohs=0,
        kth=0, elec=0, aff1="None", aff1v=1.0, aff2="None", aff2v=1.0,
        lifedrain=0.0, memory=0.0, timeres=0.0, proc="None", flags="",
        origin="", yield_pct=0, gangue=""):
    origin = resolve_origin(id_, origin)
    R.append(dict(category=cat, phystype=phy, id=id_, name=name,
                  density=density, t_melt=t_melt, t_boil=t_boil,
                  strength=strength, mohs=mohs, kth=kth, elec=elec,
                  aff1=aff1, aff1v=aff1v, aff2=aff2, aff2v=aff2v,
                  lifedrain=lifedrain, memory=memory, timeres=timeres,
                  proc=proc, flags=flags, origin=origin,
                  yield_pct=yield_pct, gangue=gangue))

# ---------------------------------------------------------------- 1. ORE (45)
add("Ore","Stone","Hematite","Гематит",5250,0,0,0,6.5,3.5,0,"Nature",0.6,"None",1.0,0,0,0,"None","",  "Аэрида",70,"Quartz")
add("Ore","Stone","Magnetite","Магнетит",5170,0,0,0,6.0,4.0,0,"Motion",1.2,"None",1.0,0,0,0,"None","paramagnetic","Терания",72,"Quartz")
add("Ore","Stone","Siderite","Сидерит",3960,0,0,0,4.0,2.0,0,"Nature",0.5,"None",1.0,0,0,0,"None","",  "Терания",48,"Calcite")
add("Ore","Stone","Limonite","Лимонит",3800,0,0,0,5.0,2.5,0,"Nature",0.5,"None",1.0,0,0,0,"None","",  "Аэрида",63,"Clay")
add("Ore","Stone","Chalcopyrite","Халькопирит",4200,0,0,0,3.5,4.5,0,"Motion",0.8,"Chaos",0.4,0,0,0,"None","",  "Терания",34.6,"Quartz")
add("Ore","Stone","Chalcocite","Халькозин",5600,0,0,0,2.5,4.0,5,"Motion",1.0,"Chaos",0.5,0,0,0,"None","",  "Терания",79.8,"Quartz")
add("Ore","Stone","Malachite","Малахит",4000,0,0,0,3.5,2.0,0,"Life",0.9,"Nature",0.7,0,0,0,"None","",  "Аэрида",57,"Calcite")
add("Ore","Stone","Bornite","Борнит",5100,0,0,0,3.0,4.0,8,"Motion",1.0,"Chaos",0.4,0,0,0,"None","",  "Терания",63,"Quartz")
add("Ore","Stone","Cassiterite","Касситерит",6990,0,0,0,6.5,6.0,0,"Order",0.6,"None",1.0,0,0,0,"None","",  "Терания",78.8,"Quartz")
add("Ore","Stone","Galena","Галенит",7600,0,0,0,2.5,3.0,0,"Death",0.7,"Order",0.5,0,0,0,"None","toxic","Гласис",86.6,"Calcite")
add("Ore","Stone","Sphalerite","Сфалерит",4100,0,0,0,3.5,2.0,0,"Order",0.5,"Chaos",0.3,0,0,0,"None","",  "Терания",67,"Calcite")
add("Ore","Stone","Argentite","Аргентит",7300,0,0,0,2.5,4.0,0,"Death",1.0,"Blood",0.8,0,0,0,"None","",  "Гласис",87,"Quartz")
add("Ore","Stone","NativeSilver","Серебро самородное",10490,0,0,0,2.5,4.0,95,"Death",1.3,"Blood",1.0,0,0,0,"None","",  "Гласис",100,"")
add("Ore","Stone","NativeGold","Золото самородное",19300,0,0,0,2.5,3.0,70,"Order",1.2,"None",1.0,0,0,0,"None","",  "Аквария",100,"")
add("Ore","Stone","NativeCopper","Медь самородная",8960,0,0,0,3.0,4.0,100,"Motion",1.5,"None",1.0,0,0,0,"None","",  "Терания",100,"")
add("Ore","Stone","Cinnabar","Киноварь",8100,0,0,0,2.0,2.0,0,"Death",1.2,"Chaos",0.6,0,0,0,"None","toxic","Терания",86,"Quartz")
add("Ore","Stone","Pentlandite","Пентландит",4700,0,0,0,4.0,3.0,0,"Motion",0.9,"Order",0.4,0,0,0,"None","",  "Терания",34,"Gabbro")
add("Ore","Stone","Pyrite","Пирит",5000,0,0,0,6.0,4.5,0,"Chaos",0.5,"Fire",0.6,0,0,0,"None","",  "Терания",0,"Quartz")
add("Ore","Stone","Arsenopyrite","Арсенопирит",5900,0,0,0,5.5,3.5,0,"Death",1.0,"Chaos",0.5,0,0,0,"None","toxic","Гласис",34,"Quartz")
add("Ore","Stone","Bauxite","Боксит",2500,0,0,0,3.0,1.5,0,"Nature",0.4,"None",1.0,0,0,0,"None","",  "Аэрида",30,"Clay")
add("Ore","Stone","Ilmenite","Ильменит",4700,0,0,0,5.5,3.0,0,"Order",0.6,"Motion",0.5,0,0,0,"None","",  "Терания",31,"Gabbro")
add("Ore","Stone","Rutile","Рутил",4230,0,0,0,6.0,3.0,0,"Order",0.8,"Knowledge",0.5,0,0,0,"None","",  "Терания",60,"Quartz")
add("Ore","Stone","Scheelite","Шеелит",6100,0,0,0,4.5,3.0,0,"Fire",1.0,"Order",0.7,0,0,0,"None","",  "Терания",64,"Quartz")
add("Ore","Stone","Wolframite","Вольфрамит",7300,0,0,0,4.5,2.5,0,"Fire",1.1,"Order",0.8,0,0,0,"None","",  "Терания",60,"Quartz")
add("Ore","Stone","Molybdenite","Молибденит",4700,0,0,0,1.5,3.0,0,"Order",0.9,"Knowledge",0.4,0,0,0,"None","",  "Терания",60,"Quartz")
add("Ore","Stone","Cobaltite","Кобальтит",6300,0,0,0,5.5,3.0,0,"Death",0.8,"Order",0.5,0,0,0,"None","toxic","Гласис",35,"Quartz")
add("Ore","Stone","Chromite","Хромит",4800,0,0,0,5.5,2.0,0,"Order",0.9,"None",1.0,0,0,0,"None","",  "Терания",46,"Gabbro")
add("Ore","Stone","Monazite","Монацит",5000,0,0,0,5.0,2.0,0,"Knowledge",1.1,"Chaos",0.4,0,0,0,"None","",  "Терания",20,"Quartz")
add("Ore","Stone","Uraninite","Уранинит",10900,0,0,0,5.5,3.0,0,"Death",1.4,"Chaos",0.9,0,0,0,"None","toxic","Инсугния",75,"Quartz")
add("Ore","Stone","Cerussite","Церуссит",6400,0,0,0,3.0,2.0,0,"Death",0.6,"Order",0.4,0,0,0,"None","toxic","Гласис",77,"Calcite")
add("Ore","Stone","Smithsonite","Смитсонит",4400,0,0,0,5.0,2.5,0,"Order",0.4,"None",1.0,0,0,0,"None","",  "Терания",52,"Calcite")
add("Ore","Stone","Azurite","Азурит",3770,0,0,0,3.5,2.0,0,"Knowledge",0.7,"Nature",0.5,0,0,0,"None","",  "Аэрида",55,"Calcite")
add("Ore","Stone","Stibnite","Стибнит",4600,0,0,0,2.0,2.0,0,"Chaos",0.7,"Illusion",0.4,0,0,0,"None","toxic","Терания",71,"Quartz")
add("Ore","Stone","Realgar","Реальгар",3560,0,0,0,1.5,1.0,0,"Chaos",0.8,"Fire",0.5,0,0,0,"None","toxic","Терания",70,"Calcite")
add("Ore","Stone","Orpiment","Аурипигмент",3490,0,0,0,1.5,1.0,0,"Chaos",0.7,"Death",0.6,0,0,0,"None","toxic","Терания",61,"Calcite")
add("Ore","Stone","Borax","Бура",1730,0,0,0,2.0,0.6,0,"Order",0.5,"None",1.0,0,0,0,"None","",  "Аквария",0,"")
add("Ore","Stone","Carnallite","Карналлит",1600,0,0,0,2.5,0.8,0,"Order",0.4,"None",1.0,0,0,0,"None","",  "Аквария",0,"")
add("Ore","Stone","Fluorspar","Плавиковый шпат",3180,0,0,0,4.0,1.5,0,"Knowledge",0.9,"Illusion",0.5,0,0,0,"None","",  "Инсугния",0,"")
add("Ore","Stone","Barite","Барит",4500,0,0,0,3.5,1.5,0,"Order",0.6,"None",1.0,0,0,0,"None","toxic","Терания",0,"")
add("Ore","Stone","Magnesite","Магнезит",3010,0,0,0,4.5,2.0,0,"Fire",0.7,"Order",0.5,0,0,0,"None","",  "Терания",0,"")
add("Ore","Stone","DolomiteOre","Доломит рудный",2850,0,0,0,3.5,2.0,0,"Nature",0.5,"None",1.0,0,0,0,"None","",  "Аэрида",0,"")
add("Ore","Stone","Chromate","Хромат свинца",6100,0,0,0,2.5,1.5,0,"Order",0.6,"Death",0.5,0,0,0,"None","toxic","Гласис",0,"")
add("Ore","Stone","Telluride","Теллурид золота",8900,0,0,0,2.5,3.0,0,"Order",1.1,"Death",0.4,0,0,0,"None","",  "Инсугния",35,"Quartz")

# ------------------------------------------------------- 2. MAGIC ORE (18)
add("MagicOre","Stone","StarIron","Звёздное Железо",7800,1811,0,900,6.5,50,0,"Space",1.6,"Order",1.0,0,0,0.3,"None","paramagnetic","метеориты",85,"Gabbro")
add("MagicOre","Stone","MoonlitIlmenite","Лунный Ильменит",4800,0,0,0,5.5,3.0,0,"Illusion",1.5,"Time",0.6,0,0,0.2,"None","",  "Инсугния",40,"Quartz")
add("MagicOre","Stone","VoidCobalt","Пустотный Кобальт",6400,0,0,0,5.5,3.0,0,"Chaos",1.3,"Death",1.1,0.3,0,0,"None","",  "Инсугния",35,"Quartz")
add("MagicOre","Stone","BloodMagnetite","Кровавый Магнетит",5300,0,0,0,6.0,4.0,0,"Blood",1.6,"Life",0.7,0,0,0,"None","paramagnetic","Гласис",70,"Quartz")
add("MagicOre","Stone","SolarQuartz","Солнечный Кварц",2660,0,0,0,7.0,7.0,0,"Fire",1.4,"Order",1.0,0,0,0,"None","",  "Аэрида",0,"")
add("MagicOre","Stone","TearOre","Слёзная Руда",7500,0,0,0,4.0,5.0,0,"Death",1.4,"Ice",0.9,0,0,0,"RequiresIsa","",  "Гласис",62,"Quartz")
add("MagicOre","Stone","Chronosite","Хроноцит",3400,0,0,0,6.5,4.0,0,"Time",2.0,"Order",1.0,0,0,1.0,"TimeMagicOnly","",  "Инсугния",0,"")
add("MagicOre","Stone","AetherSalt","Эфирная Соль",2200,0,0,0,2.5,0.8,0,"Space",1.9,"None",1.0,0,0,0.4,"None","",  "Инсугния",0,"")
add("MagicOre","Stone","Necrolite","Некротит",3900,0,0,0,5.0,2.5,0,"Death",2.0,"Blood",0.6,0,0,0,"BloodMagicOnly","toxic","Гласис",0,"")
add("MagicOre","Stone","IchorOre","Ихор-руда",4200,0,0,0,4.5,3.0,0,"Life",1.8,"Nature",0.9,0,0,0,"None","",  "Сильвана",0,"")
add("MagicOre","Stone","GeboOre","Гебо-руда",6100,0,0,0,5.5,4.0,0,"Gravity",2.0,"Motion",0.8,0,0,0,"None","paramagnetic","Терания",0,"")
add("MagicOre","Stone","ResonanceMagnetite","Магнитит Резонанса",5400,0,0,0,6.0,4.5,10,"Knowledge",1.5,"Order",1.2,0,0,0,"None","paramagnetic","Инсугния",0,"")
add("MagicOre","Stone","SpectralTourmaline","Спектральный Турмалин",3150,0,0,0,7.5,2.5,0,"Illusion",2.0,"Knowledge",1.0,0,0,0,"None","",  "Аквария",0,"")
add("MagicOre","Stone","FrostCorundum","Ледяной Корунд",4050,0,0,0,9.0,5.0,0,"Ice",2.1,"Order",1.2,0,0,0,"ColdForge","",  "Гласис",0,"")
add("MagicOre","Stone","PyroOre","Огнеруд",5100,0,0,0,5.5,6.0,0,"Fire",2.2,"Chaos",1.0,0,0,0,"MagmaOnly","",  "Терания",0,"")
add("MagicOre","Stone","DragonChrysolite","Драконий Хризолит",3900,0,0,0,7.0,3.5,0,"Fire",1.7,"Life",1.4,0,0,0,"None","",  "Терания",0,"")
add("MagicOre","Stone","VoidseedVein","Жила Пустоцвета",2600,0,0,0,4.0,2.0,0,"Life",0.0,"Chaos",1.4,0.7,0,0,"None","",  "Аэрида",0,"")
add("MagicOre","Stone","Anchorite","Анхорит",5800,0,0,0,6.0,3.0,0,"Order",2.2,"Space",1.1,0,0,0,"WillOnly","inert","Инсугния",0,"")

# ----------------------------------------------------------- 3. METAL (30)
add("Metal","Metal","Copper","Медь",8960,1358,0,130,3.0,401,100,"Motion",1.5,"None",1.0)
add("Metal","Metal","Tin","Олово",7310,505,0,47,1.5,66,15,"Order",0.4,"None",1.0)
add("Metal","Metal","Lead","Свинец",11340,600,0,16,1.5,35,7,"Death",0.8,"Life",-0.3,0,0,0,"None","toxic")
add("Metal","Metal","Zinc","Цинк",7140,693,0,110,2.5,116,28,"Order",0.5,"Life",0.4)
add("Metal","Metal","Nickel","Никель",8900,1728,0,200,4.0,91,25,"Order",1.0,"Motion",0.5)
add("Metal","Metal","Silver","Серебро",10490,1235,0,83,2.5,429,100,"Death",1.3,"Blood",1.1)
add("Metal","Metal","Gold","Золото",19300,1337,0,79,2.5,318,70,"Order",1.2,"None",1.0)
add("Metal","Metal","Platinum","Платина",21450,2041,0,110,3.5,72,15,"Order",1.5,"Knowledge",0.8)
add("Metal","Metal","Mercury","Ртуть",13547,234,630,0,0,8.3,3,"Motion",1.8,"Death",0.9,0,0,0,"None","toxic")
add("Metal","Metal","Bismuth","Висмут",9780,544,0,0,2.5,7.9,2,"Illusion",0.7,"Order",0.4)
add("Metal","Metal","Antimony","Сурьма",6690,904,0,0,3.0,24,6,"Chaos",0.6,"None",1.0,0,0,0,"None","toxic")
add("Metal","Metal","Arsenic","Мышьяк",5727,1090,0,0,3.5,50,4,"Death",1.4,"Chaos",0.5,0,0,0,"None","toxic")
add("Metal","Metal","Aluminium","Алюминий",2700,933,0,70,2.75,237,60,"Motion",0.6,"Order",0.5)
add("Metal","Metal","Titanium","Титан",4506,1941,0,400,6.0,22,3,"Order",1.1,"Motion",0.9)
add("Metal","Metal","Tungsten","Вольфрам",19300,3695,0,550,7.5,174,30,"Fire",1.5,"Order",1.2)
add("Metal","Metal","Iron","Железо",7874,1811,0,200,4.0,80,17,"Motion",1.2,"None",1.0)
add("Metal","Metal","CastIron","Чугун",7200,1473,0,150,4.5,52,10,"Motion",1.0,"None",1.0)
add("Metal","Metal","MildSteel","Мягкая сталь",7850,1780,0,400,5.0,50,10,"Motion",1.2,"None",1.0)
add("Metal","Metal","CarbonSteel","Углеродистая сталь",7840,1750,0,700,6.0,45,9,"Motion",1.3,"Order",0.5)
add("Metal","Metal","ToolSteel","Инструментальная сталь",7800,1700,0,1200,7.0,40,8,"Motion",1.4,"Order",1.0)
add("Metal","Metal","DamascusSteel","Дамасская сталь",7780,1730,0,1100,6.5,42,8,"Motion",1.5,"Chaos",0.4)
add("Metal","Metal","StainlessSteel","Нержавеющая сталь",7900,1750,0,800,6.5,16,3,"Order",1.2,"None",1.0)
add("Metal","Metal","WroughtIron","Ковкое железо",7750,1800,0,300,4.5,59,12,"Motion",1.1,"None",1.0)
add("Metal","Metal","Silicon","Кремний метал.",2330,1687,0,0,6.5,149,0,"Knowledge",1.0,"Order",0.6)
add("Metal","Metal","Chromium","Хром",7190,2180,0,280,8.5,94,20,"Order",1.0,"None",1.0)
add("Metal","Metal","Manganese","Марганец",7430,1519,0,0,6.0,8,5,"Chaos",0.6,"Order",0.4)
add("Metal","Metal","Molybdenum","Молибден",10280,2896,0,480,5.5,138,30,"Order",1.0,"Fire",0.8)
add("Metal","Metal","Cobalt","Кобальт",8860,1768,0,520,5.0,100,25,"Order",0.9,"Death",0.5)
add("Metal","Metal","Tantalum","Тантал",16650,3290,0,480,6.5,57,12,"Order",1.1,"Space",0.6)
add("Metal","Metal","Vanadium","Ванадий",6110,2183,0,400,6.7,31,8,"Motion",1.0,"Order",0.7)

# -------------------------------------------- 4. MAGIC METAL (6)
add("MagicAlloy","Metal","SolarSteel","Солнечная Сталь",7800,1780,0,850,6.5,45,12,"Life",1.5,"Order",1.1,0,0,0,"DaylightOnly","","Аэрида")
add("MagicAlloy","Metal","TearfulSilver","Слёзное Серебро",10200,1240,0,300,4.0,60,20,"Death",1.5,"Life",-0.5,0,0,0,"RequiresIsa","","Гласис")
add("MagicAlloy","Metal","VolcanicIridium","Вулканический Иридий",12000,2700,0,900,7.0,60,30,"Fire",2.0,"Nature",1.8,0,0,0,"MagmaOnly","","Терания")
add("MagicAlloy","Metal","AetherObsidian","Эфирный Обсидиан",2400,0,0,0,7.5,1.2,0,"Space",2.5,"Time",2.0,0,0,1.0,"WillOnly","","Инсугния")
add("MagicAlloy","Metal","VoidSteel","Пустотная Сталь",7700,1800,0,750,6.5,35,6,"Chaos",1.6,"Death",1.3,0.2,0,0,"None","","Инсугния")
add("MagicAlloy","Metal","DragonAlloy","Драконий Сплав",8600,1900,0,1000,7.5,55,18,"Fire",1.9,"Life",1.2,0,0,0,"None","","Терания")

# ----------------------------------------------------------- 5. ALLOY (25)
add("Alloy","Metal","BronzeTin","Бронза оловянная",8800,1173,0,300,4.0,60,15,"Motion",1.3,"Order",0.5)
add("Alloy","Metal","BronzeArsenic","Бронза мышьяковистая",8700,1150,0,250,3.5,50,12,"Death",0.8,"Motion",1.2,0,0,0,"None","toxic")
add("Alloy","Metal","Brass","Латунь",8500,1173,0,400,3.5,120,28,"Motion",1.2,"Order",0.8)
add("Alloy","Metal","Cupronickel","Мельхиор",8900,1500,0,350,4.5,40,8,"Order",1.1,"Motion",0.6)
add("Alloy","Metal","Pewter","Пьютер",7300,500,0,60,2.0,50,12,"Illusion",0.6,"Order",0.4)
add("Alloy","Metal","Electrum","Электрон",14000,1300,0,90,2.5,200,50,"Order",1.3,"Death",1.0)
add("Alloy","Metal","SilverSteel","Сталь-серебрянка",7900,1760,0,800,6.0,55,15,"Death",1.1,"Order",0.7)
add("Alloy","Metal","QuicksilverSteel","Быстрая сталь",8000,1700,0,700,5.5,48,10,"Motion",1.9,"Chaos",0.5)
add("Alloy","Metal","RuneBronze","Рунная Бронза",8750,1200,0,350,4.5,65,18,"Knowledge",1.4,"Order",1.0,0,0,0,"None","","Инсугния")
add("Alloy","Metal","ResonanceAlloy","Резонансный Сплав",8100,1650,0,780,6.0,70,22,"Knowledge",1.7,"Motion",1.0,0,0,0,"None","","Инсугния")
add("Alloy","Metal","ChronoAlloy","Хроносплав",8300,1850,0,820,6.5,40,9,"Time",1.6,"Order",1.2,0,0,0.8,"TimeMagicOnly","","Инсугния")
add("Alloy","Metal","BloodAlloy","Кровавый Сплав",8300,1600,0,650,5.5,45,12,"Blood",1.7,"Death",1.1,0,0,0,"BloodMagicOnly","","Гласис")
add("Alloy","Metal","LunarAlloy","Лунный Сплав",7900,1680,0,720,6.0,50,14,"Illusion",1.5,"Time",0.7,0,0,0.3,"None","","Инсугния")
add("Alloy","Metal","FrostSteel","Инеевая Сталь",7850,1720,0,760,6.0,44,9,"Ice",1.8,"Order",0.9,0,0,0,"ColdForge","","Гласис")
add("Alloy","Metal","BoneSteel","Костяная Сталь",7600,1650,0,700,6.0,38,7,"Death",1.2,"Nature",0.5,0,0,0,"BloodMagicOnly","","Гласис")
add("Alloy","Metal","PyroclastAlloy","Пирокластовый Сплав",8200,1750,0,880,6.5,52,11,"Fire",1.6,"Earth",1.3,0,0,0,"MagmaOnly","","Терания")
add("Alloy","Metal","Gunmetal","Пушечная бронза",8800,1250,0,320,4.0,58,14,"Motion",1.1,"Chaos",0.4)
add("Alloy","Metal","BellMetal","Колокольная бронза",8700,1200,0,300,4.0,55,13,"Order",1.0,"Knowledge",0.6)
add("Alloy","Metal","MuntzMetal","Мунц-металл",8400,1180,0,380,3.5,110,25,"Motion",1.1,"Water",0.6)
add("Alloy","Metal","Alnico","Альнико",7300,1650,0,400,5.0,35,7,"Motion",1.3,"Order",0.6)
add("Alloy","Metal","Solder","Припой",8000,470,0,50,1.8,50,10,"Motion",0.8,"Order",0.4)
add("Alloy","Metal","PigIron","Серый чугун",7100,1450,0,120,4.5,45,8,"Chaos",0.5,"Motion",0.8)
add("Alloy","Metal","Ferrochrome","Феррохром",7000,1900,0,300,6.0,30,6,"Order",0.9,"Fire",0.6)
add("Alloy","Metal","Ferromanganese","Ферромарганец",7200,1600,0,250,5.5,20,5,"Order",0.6,"Chaos",0.4)
add("Alloy","Metal","Duralumin","Дюралюминий",2800,900,0,450,3.5,130,30,"Motion",0.7,"Order",0.6)
add("Alloy","Metal","TitaniumCarbide","Карбид титана",4940,3400,0,600,9.0,20,3,"Order",1.2,"Fire",0.7)
