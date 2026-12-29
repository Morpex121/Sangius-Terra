#!/usr/bin/env python3
"""Part 4: alchemical, flora, creature materials; writes the CSV."""
import csv
import os
import sys

sys.path.insert(0, r'C:\Users\Hasee\Desktop\projekt\Game\Game\docs\data')
from gen_materials_part1 import add, R

# -------------------------------------------------------- 19. ALCHEMICAL (20)
add("Alchemical","Crystal","PhilosopherSalt","Соль Философов",2200,1200,0,20,3.0,1.2,0,"Knowledge",2.0,"Order",1.2,0,0,0,"None","","Инсугния")
add("Alchemical","Crystal","VitriolBlue","Синий Купорос",2280,800,0,15,2.5,1.0,0,"Knowledge",1.4,"Chaos",0.6,"", "toxic")
add("Alchemical","Crystal","VitriolGreen","Зелёный Купорос",1900,700,0,12,2.5,0.9,0,"Knowledge",1.2,"Chaos",0.5,"", "toxic")
add("Alchemical","Crystal","CinnabarPowder","Порошок Киновари",8100,0,0,5,2.0,1.5,0,"Death",1.3,"Fire",0.6,"", "toxic")
add("Alchemical","Crystal","AurumPotabile","Питьевое Золото",1930,300,0,0,0.5,15.0,10,"Life",1.8,"Order",1.0,0,0,0,"None","edible")
add("Alchemical","Crystal","LunarWater","Лунная Вода",1010,270,375,0,0.2,0.58,0,"Illusion",1.5,"Time",0.7)
add("Alchemical","Crystal","SolarOil","Солнечное Масло",960,260,560,0,0.3,0.16,0,"Fire",2.0,"Life",1.4)
add("Alchemical","Crystal","Ectoplasm","Эктоплазма",950,240,370,0,0.3,0.45,0,"Death",1.7,"Illusion",0.9)
add("Alchemical","Crystal","Alkahest","Алкахест",1400,200,420,0,0.3,0.6,0,"Chaos",2.2,"Order",0.5,"", "corrosive")
add("Alchemical","Crystal","AquaRegia","Царская Водка",1210,250,400,0,0.3,0.55,0,"Chaos",1.9,"Fire",0.8,"", "corrosive")
add("Alchemical","Crystal","Azoth","Азот",1300,240,410,0,0.3,0.5,0,"Knowledge",2.0,"Life",1.5)
add("Alchemical","Crystal","PrimaMateria","Первичная Материя",1800,600,0,20,2.0,1.1,0,"Chaos",1.8,"Life",1.2,0,0,0,"None","","Инсугния")
add("Alchemical","Crystal","NigredoAsh","Пепел Нигредо",700,0,0,2,1.0,0.2,0,"Death",1.5,"Chaos",0.8)
add("Alchemical","Crystal","AlbedoPowder","Порошок Альбедо",1500,0,0,10,2.0,0.8,0,"Order",1.5,"Life",0.9)
add("Alchemical","Crystal","CitrinitasSalt","Соль Цитринитас",2100,1100,0,18,3.0,1.1,0,"Fire",1.6,"Order",1.0)
add("Alchemical","Crystal","RubedoElixir","Эликсир Рубэдо",1150,270,390,0,0.3,0.5,0,"Life",2.3,"Fire",1.3,0,0,0,"None","edible")
add("Alchemical","Crystal","VoidSalt","Пустотная Соль",2000,900,0,10,2.5,1.0,0,"Chaos",2.0,"Death",1.5,0.6,0,0,"None","","Инсугния")
add("Alchemical","Crystal","ResonanceDust","Резонансная Пыль",1600,0,0,5,1.5,0.5,0,"Knowledge",1.9,"Order",1.0,"", "dust")
add("Alchemical","Crystal","DragonTear","Драконья Слеза",2400,1500,0,30,5.0,1.8,0,"Fire",2.1,"Life",1.7,0,0,0,"None","","Терания")
add("Alchemical","Crystal","SoulSand","Песок Душ",1500,0,0,3,2.0,0.3,0,"Death",1.6,"Blood",1.1,0,0,0,"BloodMagicOnly","","Гласис")

# ------------------------------------------------------------ 20. FLORA (16)
add("Flora","Flesh","WhisperLeaf","Лист Шёпота",300,0,0,2,0.5,0.08,0,"Nature",1.4,"Illusion",1.0,0,0.5,0,"None","","Сильвана")
add("Flora","Flesh","RootOfBinding","Корень Связывания",600,0,0,10,1.5,0.2,0,"Gravity",1.5,"Nature",0.8)
add("Flora","Flesh","SkyLotus","Небесный Лотос",400,0,0,2,0.5,0.1,0,"Air",1.2,"Life",1.5)
add("Flora","Flesh","VoidBloom","Пустоцвет-растение",450,0,0,2,0.5,0.1,0,"Life",-0.8,"Chaos",1.3,0.6,0,0,"None","","Аэрида")
add("Flora","Flesh","FireFern","Огненный Папоротник",380,0,0,2,0.5,0.09,0,"Fire",1.7,"Nature",0.7)
add("Flora","Flesh","FrostMoss","Инеевая Мшанка",320,0,0,1,0.4,0.08,0,"Ice",1.6,"Nature",0.5)
add("Flora","Flesh","GlowCap","Светящийся Гриб",300,0,0,1,0.3,0.07,0,"Knowledge",1.0,"Illusion",0.9)
add("Flora","Flesh","BloodRoot","Кровавый Корень",700,0,0,8,1.2,0.22,0,"Blood",1.5,"Life",0.9,"", "", 0,"BloodMagicOnly","","Гласис")
add("Flora","Flesh","DreamPetals","Лепестки Снов",250,0,0,1,0.3,0.06,0,"Illusion",1.8,"Knowledge",0.7)
add("Flora","Flesh","IronBarkMoss","Железнокорый Мох",800,0,0,15,2.0,0.3,0,"Order",1.0,"Nature",0.6)
add("Flora","Flesh","ChronoSeed","Хроносемя",500,0,0,3,0.8,0.12,0,"Time",1.9,"Order",0.9,0,0,0.7,"TimeMagicOnly","","Инсугния")
add("Flora","Flesh","TearBlossom","Слезоцвет",350,0,0,1,0.4,0.08,0,"Death",1.3,"Life",-0.4,"", "", 0,"None","","Гласис")
add("Flora","Flesh","StarFern","Звёздный Папоротник",400,0,0,2,0.5,0.1,0,"Space",1.5,"Knowledge",0.8)
add("Flora","Flesh","ResonantGrass","Резонансная Трава",300,0,0,1,0.3,0.07,0,"Knowledge",1.4,"Motion",0.6)
add("Flora","Flesh","BoneLichen","Костяной Лишайник",700,0,0,10,1.5,0.2,0,"Death",1.1,"Order",0.4)
add("Flora","Flesh","EmberBloom","Углецвет",420,0,0,2,0.5,0.11,0,"Fire",1.5,"Chaos",0.7)

# --------------------------------------------------------- 21. CREATURE (22)
add("Creature","Flesh","Hide","Шкура",900,0,0,20,1.0,0.13,0,"Nature",0.4,"Life",0.4)
add("Creature","Flesh","Leather","Кожа выделанная",860,0,0,25,1.5,0.12,0,"Nature",0.5,"Order",0.4)
add("Creature","Flesh","Bone","Кость",1900,1600,0,130,5.0,0.32,0,"Death",0.8,"Order",0.4)
add("Creature","Flesh","Horn","Рог",1300,0,0,90,3.0,0.25,0,"Nature",0.7,"Motion",0.5)
add("Creature","Flesh","Antler","Рога оленьи",1250,0,0,85,3.0,0.24,0,"Nature",0.7,"Life",0.5)
add("Creature","Flesh","SinewCreature","Сухожилие",1100,0,0,900,1.2,0.08,0,"Motion",1.1,"Life",0.5)
add("Creature","Flesh","Chitin","Хитин",1200,0,0,60,3.5,0.19,0,"Order",0.8,"Nature",0.5)
add("Creature","Flesh","Keratin","Кератин",1300,0,0,50,2.5,0.2,0,"Order",0.6,"Life",0.4)
add("Creature","Flesh","Ivory","Слоновая кость",1900,0,0,100,4.5,0.3,0,"Order",0.8,"Death",0.5)
add("Creature","Flesh","Scale","Чешуя драконья",1800,0,0,200,4.0,0.5,0,"Fire",1.8,"Order",1.2,"", "", 0,"None","","Терания")
add("Creature","Flesh","DragonBone","Кость дракона",2100,1700,0,250,5.5,0.4,0,"Fire",1.6,"Death",1.0,"", "", 0,"None","","Терания")
add("Creature","Flesh","DragonHeart","Сердце дракона",1200,0,0,50,2.0,0.5,0,"Life",2.0,"Fire",1.9)
add("Creature","Flesh","BeastFur","Мех зверя",1100,0,0,35,1.2,0.05,0,"Nature",0.6,"Life",0.5)
add("Creature","Flesh","VenomSac","Ядовитая железа",1000,0,0,10,1.0,0.5,0,"Death",1.5,"Chaos",0.8,"", "toxic")
add("Creature","Flesh","SilkGland","Шелковая железа",1050,0,0,15,1.0,0.4,0,"Illusion",1.0,"Nature",0.6)
add("Creature","Flesh","Bioluminescent","Биолюминесцент",1000,0,0,8,1.0,0.4,0,"Illusion",1.2,"Water",0.7)
add("Creature","Flesh","Tendon","Тендон",1080,0,0,700,1.2,0.09,0,"Motion",1.0,"Order",0.4)
add("Creature","Flesh","WhaleBlubber","Китовый жир",900,0,0,5,0.5,0.15,0,"Life",0.8,"Fire",1.3,"", "edible")
add("Creature","Flesh","Feather","Перо",300,0,0,20,0.5,0.05,0,"Air",1.1,"Nature",0.5)
add("Creature","Flesh","BloodFlesh","Кровь живая",1050,0,0,3,0.5,0.52,0,"Blood",1.6,"Life",1.2)
add("Creature","Flesh","DemonHide","Демоническая кожа",1400,0,0,180,4.0,0.3,0,"Chaos",1.7,"Death",1.3,"", "", 0,"None","","Инсугния")
add("Creature","Flesh","AngelDown","Ангельский Пух",250,0,0,15,0.4,0.05,0,"Order",1.9,"Life",1.5,0,0,0,"None","","Инсугния")

# --------------------------------------------------------- assemble CSV
COLS = ["id","name","category","phystype","density","t_melt","t_boil","strength",
        "mohs","kth","elec","aff1","aff1v","aff2","aff2v","lifedrain","memory",
        "timeres","proc","flags","origin","yield_pct","gangue"]

out = r'C:\Users\Hasee\Desktop\projekt\Game\Game\docs\data\materials.csv'
seen = {}
dupes = []
for r in R:
    rid = r['id']
    if rid in seen:
        dupes.append(rid)
    seen[rid] = True

# order: keep insertion order but sorted by category for readability
cat_order = ["Ore","MagicOre","Metal","MagicAlloy","Alloy","Rock","Soil","Wood",
             "Fiber","Cloth","Food","Liquid","Crystal","Gem","Ceramic",
             "Alchemical","Flora","Creature"]
rows = sorted(R, key=lambda r: (cat_order.index(r['category'])
                                if r['category'] in cat_order else 99,
                                r['name']))

with open(out, 'w', newline='', encoding='utf-8-sig') as f:
    w = csv.DictWriter(f, fieldnames=COLS)
    w.writeheader()
    for r in rows:
        w.writerow({c: r.get(c, '') for c in COLS})

print('rows written:', len(rows))
print('duplicate ids:', dupes or 'none')
print()
counts = {}
for r in rows:
    counts[r['category']] = counts.get(r['category'], 0) + 1
for c in cat_order:
    print(f'  {c:12s} {counts.get(c, 0)}')
print(f'  {"TOTAL":12s} {len(rows)}')
print()
print('output:', out)
