#!/usr/bin/env python3
# Regenerates the counts table and totals in MATERIALS-DATASET.md from materials.csv.
import csv
import collections
import os
import re

D = r'C:\Users\Hasee\Desktop\projekt\Game\Game\docs'
rows = list(csv.DictReader(open(os.path.join(D, 'data', 'materials.csv'), encoding='utf-8-sig')))
n = len(rows)
cat = collections.Counter(r['category'] for r in rows)

ORDER = [
    ('Ore', 'руды: добыча, обогащение'),
    ('MagicOre', 'магические руды'),
    ('Metal', 'чистые металлы'),
    ('MagicAlloy', 'лорные сплавы'),
    ('Alloy', 'обычные сплавы'),
    ('Rock', 'породы по генезису'),
    ('Soil', 'грунты'),
    ('Wood', 'древесина'),
    ('Fiber', 'волокна'),
    ('Cloth', 'ткани'),
    ('Food', 'пища'),
    ('Liquid', 'жидкости и растворы'),
    ('Crystal', 'кристаллы'),
    ('Gem', 'самоцветы'),
    ('Ceramic', 'стекло и керамика'),
    ('Alchemical', 'алхимические субстанции'),
    ('Flora', 'растительное сырьё'),
    ('Creature', 'материалы существ'),
]

lines = ['| Категория | Кол-во | Назначение |', '|---|---|---|']
for k, purpose in ORDER:
    lines.append(f'| {k} | {cat.get(k, 0)} | {purpose} |')
lines.append(f'| **Итого** | **{n}** | |')
block = '\n'.join(lines)

p = os.path.join(D, 'MATERIALS-DATASET.md')
t = open(p, encoding='utf-8').read().replace('\r\n', '\n')
pat = re.compile(r'\| Категория \| Кол-во \| Назначение \|\n.*?\| \*\*Итого\*\* \| \*\*\d+\*\* \| \|', re.S)
t, k = pat.subn(lambda m: block, t, count=1)
t = re.sub(r'Статус: \d+ материал\w*', f'Статус: {n} материалов', t)
t = re.sub(r'\b\d+ ассета создаются импортом', f'{n} ассетов создаются импортом', t)
open(p, 'w', encoding='utf-8', newline='\n').write(t)
print('table replaced:', k, 'total:', n)
