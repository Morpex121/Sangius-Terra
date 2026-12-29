import csv, collections, json, os

D = r'C:\Users\Hasee\Desktop\projekt\Game\Game\docs\data'
rows = list(csv.DictReader(open(os.path.join(D, 'materials.csv'), encoding='utf-8-sig')))

cat = collections.Counter(r['category'] for r in rows)
phy = collections.Counter(r['phystype'] for r in rows)
proc = collections.Counter((r['proc'] or 'None') for r in rows)
schools = collections.Counter()
for r in rows:
    for k in ('aff1', 'aff2'):
        v = r[k]
        if v and v != 'None':
            schools[v] += 1

flags = collections.Counter()
for r in rows:
    for f in r['flags'].split('|'):
        if f:
            flags[f] += 1

origins = collections.Counter(r['origin'] for r in rows if r['origin'])

# metal yield coverage
ores = [r for r in rows if r['category'] in ('Ore',)]
with_metal = [r for r in ores if float(r['yield_pct'] or 0) > 0]
metals_declared = sum(1 for r in rows if r['category'] == 'Metal')

print(f'TOTAL {len(rows)}')
print('\nBY CATEGORY')
for k, v in cat.most_common():
    print(f'  {k:12s} {v}')
print('\nBY PHYSTYPE')
for k, v in phy.most_common():
    print(f'  {k:10s} {v}')
print('\nBY PROCESSING')
for k, v in proc.most_common():
    print(f'  {k:16s} {v}')
print('\nBY SCHOOL (mentions)')
for k, v in schools.most_common():
    print(f'  {k:12s} {v}')
print('\nFLAGS')
for k, v in flags.most_common():
    print(f'  {k:14s} {v}')
print('\nBY ORIGIN')
for k, v in origins.most_common():
    print(f'  {k:12s} {v}')
print(f'\nOres: {len(ores)}, with metal yield: {len(with_metal)}, pure metals declared: {metals_declared}')

# write counts json for the doc
out = {
    'total': len(rows),
    # Category order as it appears in the CSV (= build_materials cat_order).
    # Downstream doc scripts order tables by this, so a new category needs no code edit.
    'cat_order': list(dict.fromkeys(r['category'] for r in rows)),
    'by_category': dict(cat.most_common()),
    'by_phystype': dict(phy.most_common()),
    'by_processing': dict(proc.most_common()),
    'by_school': dict(schools.most_common()),
    'flags': dict(flags.most_common()),
    'by_origin': dict(origins.most_common()),
    'ores': len(ores),
    'ores_with_metal': len(with_metal),
    'pure_metals': metals_declared,
}
json.dump(out, open(os.path.join(D, 'material-counts.json'), 'w', encoding='utf-8'),
          ensure_ascii=False, indent=2)
print('\nwrote material-counts.json')
