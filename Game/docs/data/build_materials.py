#!/usr/bin/env python3
"""Build the full Sangius Terra material dataset.

Imports every part in order (adds rows into the shared R list), then writes CSV.
Run from anywhere: python build_materials.py
"""
import csv
import importlib
import os
import sys

DATA_DIR = r'C:\Users\Hasee\Desktop\projekt\Game\Game\docs\data'
sys.path.insert(0, DATA_DIR)

# part1 defines add() and R; parts 2-4 append to the same R
import gen_materials_part1 as p1
importlib.reload(p1)
import gen_materials_part2
import gen_materials_part3
import gen_materials_part5
import gen_materials_part6
# part4 also holds the alchemical/flora/creature rows; import it for its side effects
# while suppressing its own CSV write by importing its add() calls only
import re

# part4 writes the CSV on import; instead, execute its add() block without the writer.
part4_path = os.path.join(DATA_DIR, 'gen_materials_part4.py')
src = open(part4_path, encoding='utf-8').read()
marker = '# --------------------------------------------------------- assemble CSV'
body = src.split(marker)[0]
exec(compile(body, part4_path, 'exec'), {'__name__': 'part4', 'sys': sys})

# expand every category to at least 200 entries
import expand_materials
added = expand_materials.expand(p1.R)
print('variants added:', added)

# wood gets its own regional generator, 1000 entries across 7 continents
import gen_wood
wood_count = gen_wood.build()
print('wood entries:', wood_count)

R = p1.R

COLS = ["id","name","category","phystype","density","t_melt","t_boil","strength",
        "mohs","kth","elec","aff1","aff1v","aff2","aff2v","lifedrain","memory",
        "timeres","proc","flags","origin","yield_pct","gangue"]

cat_order = ["Ore","MagicOre","Metal","MagicAlloy","Alloy","Rock","Soil","Wood",
             "Fiber","Cloth","Food","Liquid","Crystal","Gem","Ceramic",
             "Alchemical","Flora","Creature"]

seen = {}
dupes = []
for r in R:
    if r['id'] in seen:
        dupes.append(r['id'])
    seen[r['id']] = True

rows = sorted(R, key=lambda r: (cat_order.index(r['category'])
                                if r['category'] in cat_order else 99,
                                r['name']))

out = os.path.join(DATA_DIR, 'materials.csv')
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
print('\noutput:', out)
