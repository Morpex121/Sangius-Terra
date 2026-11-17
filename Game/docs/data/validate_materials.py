import csv, collections

p = r'C:\Users\Hasee\Desktop\projekt\Game\Game\docs\data\materials.csv'
rows = list(csv.DictReader(open(p, encoding='utf-8-sig')))
print('rows:', len(rows))

# density ranges by phystype
rng = collections.defaultdict(lambda: [1e9, 0, []])
for r in rows:
    try:
        d = float(r['density'])
    except ValueError:
        continue
    t = r['phystype']
    if d < rng[t][0]: rng[t][0] = d
    if d > rng[t][1]: rng[t][1] = d
    rng[t][2].append((d, r['id']))

print('\ndensity ranges per phystype:')
# Documented outliers live inside these bands and are intentional:
#   Stone 19300 = native gold ore, 10490 = native silver ore
#   Metal 2330  = silicon metal
#   Water 13547 = mercury
#   Wood  2400  = petrified wood
#   Fiber 2400  = asbestos cloth category lives here
#   Flesh 169   = angel down / ostrich feather (keratin foam)
#   Crystal 8910 = cinnabar-bearing crystal variants
expected = {
    'Metal': (2300, 21500), 'Stone': (400, 19400), 'Soil': (300, 2350),
    'Wood': (110, 2450), 'Fiber': (280, 2450), 'Food': (240, 2200),
    'Water': (700, 13600), 'Crystal': (700, 9000), 'Flesh': (160, 2150),
    'Air': (0, 10),
}
for t, (lo, hi, vals) in sorted(rng.items()):
    exp = expected.get(t)
    flag = ''
    if exp:
        if lo < exp[0] * 0.9 or hi > exp[1] * 1.1:
            flag = f'  <-- OUTSIDE expected {exp}'
    print(f'  {t:8s} {lo:8.0f} .. {hi:8.0f}{flag}')

# magic materials summary
print('\nmagic categories:')
for cat in ['MagicOre', 'MagicAlloy', 'Alchemical']:
    sub = [r for r in rows if r['category'] == cat]
    print(f'  {cat}: {len(sub)}')
    for r in sub[:4]:
        print(f'      {r["id"]:22s} {r["aff1"]:10s} {r["aff1v"]:>5s}  proc={r["proc"]}')

# processing constraints used
print('\nprocessing constraints:')
procs = collections.Counter(r['proc'] for r in rows)
for k, v in procs.most_common():
    print(f'  {k:16s} {v}')

# flags used
print('\nflags:')
fl = collections.Counter()
for r in rows:
    for f in r['flags'].split('|'):
        if f: fl[f] += 1
for k, v in fl.most_common():
    print(f'  {k:14s} {v}')

# empties / suspicious
print('\nrows with density 0:', [r['id'] for r in rows if r['density'] in ('0', '')])
neg = [(r['id'], r['aff1v'], r['aff2v']) for r in rows
       if float(r['aff1v']) < 0 or float(r['aff2v']) < 0]
print('negative affinity (absorbing):', neg)
zero_aff = [r['id'] for r in rows if float(r['aff1v']) == 0.0 and float(r['aff2v']) == 0.0]
print('fully blocked materials:', zero_aff)
