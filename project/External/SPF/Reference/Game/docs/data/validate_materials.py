import csv, collections, sys

DEFAULT_CSV = r'C:\Users\Hasee\Desktop\projekt\Game\Game\docs\data\materials.csv'
p = sys.argv[1] if len(sys.argv) > 1 else DEFAULT_CSV
rows = list(csv.DictReader(open(p, encoding='utf-8-sig')))
print('rows:', len(rows))

errors = []

ids = collections.Counter(r['id'] for r in rows)
dupes = sorted(k for k, v in ids.items() if v > 1)
if dupes:
    errors.append('duplicate ids: %d (e.g. %s)' % (len(dupes), dupes[:5]))

for r in rows:
    for field in ('id', 'category', 'phystype', 'density'):
        if not (r.get(field) or '').strip():
            errors.append('empty %s in row %r' % (field, r.get('id')))
    try:
        float(r['density'])
    except (TypeError, ValueError):
        errors.append('non-numeric density in row %r: %r' % (r.get('id'), r.get('density')))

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
#   Water 120   = DATA-WORLD-1 cryosphere: hoarfrost/snow/firn are solid water
#                 (phystype Water) at 120-830 kg/m3, below the liquid 700 floor
#   Fiber 87    = DATA-WORLD-1 Chaff_Dried_Loose (dry loose agricultural residue)
#   Flesh 108   = DATA-WORLD-1 Sphagnum_Dried (dry moss foam)
#   Flesh 2813  = SteelMoss_Root_Fruiting_Pressed (pre-existing magical flora)
#   Soil 169    = DATA-WORLD-1 LeafLitter_Dry_Loose (dry loose forest litter)
#   Wood  2400  = petrified wood
#   Fiber 2400  = asbestos cloth category lives here
#   Flesh 169   = angel down / ostrich feather (keratin foam)
#   Crystal 8910 = cinnabar-bearing crystal variants
expected = {
    'Metal': (2300, 21500), 'Stone': (400, 19400), 'Soil': (150, 2350),
    'Wood': (110, 2450), 'Fiber': (80, 2450), 'Food': (240, 2200),
    'Water': (50, 13600), 'Crystal': (700, 9000), 'Flesh': (100, 2900),
    'Air': (0, 10),
}
unmapped = []
for t, (lo, hi, vals) in sorted(rng.items()):
    exp = expected.get(t)
    flag = ''
    if exp:
        if lo < exp[0] * 0.9 or hi > exp[1] * 1.1:
            flag = f'  <-- OUTSIDE expected {exp}'
            errors.append('density out of band for %s: %g..%g (expected %g..%g)'
                          % (t, lo, hi, exp[0], exp[1]))
    else:
        unmapped.append(t)
    print(f'  {t:8s} {lo:8.0f} .. {hi:8.0f}{flag}')

print('\nunmapped categories (no density band, warning only):')
print('  ' + (', '.join(unmapped) if unmapped else 'none'))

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

if errors:
    print('\nFAILED (%d errors):' % len(errors))
    for e in errors:
        print('  -', e)
    sys.exit(1)
print('\nvalidate: OK')
