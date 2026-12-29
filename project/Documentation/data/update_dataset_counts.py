#!/usr/bin/env python3
# Regenerates the counts table and totals in MATERIALS-DATASET.md from materials.csv.
# Optional argv[1]: path to an alternative CSV (default: docs/data/materials.csv).
import csv
import collections
import json
import os
import re
import sys

D = r'C:\Users\Hasee\Desktop\projekt\Game\Game\docs'
DEFAULT_CSV = os.path.join(D, 'data', 'materials.csv')
CSV_PATH = sys.argv[1] if len(sys.argv) > 1 else DEFAULT_CSV
COUNTS = os.path.join(D, 'data', 'material-counts.json')

rows = list(csv.DictReader(open(CSV_PATH, encoding='utf-8-sig')))
n = len(rows)
cat = collections.Counter(r['category'] for r in rows)

# Display text per known category. Order comes from the data, not from this dict:
# a new category simply shows up with an empty purpose cell, no edit required.
PURPOSE = {
    'Ore': 'руды: добыча, обогащение',
    'MagicOre': 'магические руды',
    'Metal': 'чистые металлы',
    'MagicAlloy': 'лорные сплавы',
    'Alloy': 'обычные сплавы',
    'Rock': 'породы по генезису',
    'Soil': 'грунты',
    'Ice': 'криосфера: лёд и снег',
    'Wood': 'древесина',
    'Fiber': 'волокна',
    'Cloth': 'ткани',
    'Food': 'пища',
    'Liquid': 'жидкости и растворы',
    'Crystal': 'кристаллы',
    'Gem': 'самоцветы',
    'Ceramic': 'стекло и керамика',
    'Alchemical': 'алхимические субстанции',
    'Flora': 'растительное сырьё',
    'Creature': 'материалы существ',
}


def category_order():
    order = []
    try:
        with open(COUNTS, encoding='utf-8') as f:
            order = json.load(f).get('cat_order') or []
    except (OSError, ValueError):
        order = []
    order = list(order)
    for r in rows:
        if r['category'] not in order:
            order.append(r['category'])
    return order


lines = ['| Категория | Кол-во | Назначение |', '|---|---|---|']
for k in category_order():
    lines.append(f'| {k} | {cat.get(k, 0)} | {PURPOSE.get(k, "")} |')
lines.append(f'| **Итого** | **{n}** | |')
block = '\n'.join(lines)

p = os.path.join(D, 'MATERIALS-DATASET.md')
t = open(p, encoding='utf-8').read().replace('\r\n', '\n')
pat = re.compile(r'\| Категория \| Кол-во \| Назначение \|\n.*?\| \*\*Итого\*\* \| \*\*\d+\*\* \| \|', re.S)
t, k = pat.subn(lambda m: block, t, count=1)
t = re.sub(r'Статус: \d+ материал\w*', f'Статус: {n} материалов', t)
t = re.sub(r'\b\d+ ассет\w* создаются импортом', f'{n} ассетов создаются импортом', t)
t = re.sub(r'проверяет: \d+ ассет\w*', f'проверяет: {n} ассета', t)
open(p, 'w', encoding='utf-8', newline='\n').write(t)
print('table replaced:', k, 'total:', n)
