import csv

p = r'C:\Users\Hasee\Desktop\projekt\Game\Game\docs\data\materials.csv'
rows = list(csv.DictReader(open(p, encoding='utf-8-sig')))

print('rows with proc == "0" (positional-arg bug):')
for r in rows:
    if r['proc'] == '0':
        print(f'  {r["id"]:12s} flags={r["flags"]!r} origin={r["origin"]!r} '
              f'yield={r["yield_pct"]!r} gangue={r["gangue"]!r}')

print()
print('rows with weird flags:')
for r in rows:
    if r['flags'] in ('', 'None'):
        continue
    for f in r['flags'].split('|'):
        if f in ('0', 'None', ''):
            print(f'  {r["id"]:12s} flags={r["flags"]!r} origin={r["origin"]!r}')

print()
print('Food rows missing edible flag:')
for r in rows:
    if r['category'] == 'Food' and 'edible' not in r['flags']:
        print(f'  {r["id"]:14s} flags={r["flags"]!r}')

print()
print('Ore rows with yield 0 and no gangue (suspicious):')
for r in rows:
    if r['category'] in ('Ore', 'MagicOre') and r['yield_pct'] in ('0', '0.0', ''):
        if not r['gangue']:
            print(f'  {r["id"]:18s} yield={r["yield_pct"]!r} gangue={r["gangue"]!r} origin={r["origin"]!r}')
