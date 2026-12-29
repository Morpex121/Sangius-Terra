import csv, collections

p = r'C:\Users\Hasee\Desktop\projekt\Game\Game\docs\data\materials.csv'
rows = [r for r in csv.DictReader(open(p, encoding='utf-8-sig')) if r['category'] == 'Wood']

print('wood total:', len(rows))
by_c = collections.Counter(r['origin'] for r in rows)
for c, n in by_c.most_common():
    print(f'  {c:12s} {n}')

print('\ndensity range:', min(float(r['density']) for r in rows),
      '-', max(float(r['density']) for r in rows))
print('strength range:', min(float(r['strength']) for r in rows),
      '-', max(float(r['strength']) for r in rows))

print('\nsamples:')
for r in rows[:3] + rows[500:503] + rows[-3:]:
    print(f"  {r['id'][:34]:34s} d={r['density']:>5s} s={r['strength']:>4s} "
          f"{r['aff1']:9s} {r['origin']:<11s} proc={r['proc']}")

dupes = [k for k, v in collections.Counter(r['id'] for r in rows).items() if v > 1]
print('\nduplicate ids in wood:', dupes or 'none')
