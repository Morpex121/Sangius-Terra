#!/usr/bin/env python3
"""End-to-end material pipeline check.

Run: python docs/data/material_pipeline.py

Steps:
  1. build_materials.py     -> regenerate materials.csv from the part generators
  2. check_bugs.py          -> structural checks (proc="0", edible flags, gangue)
  3. count_materials.py     -> totals, writes material-counts.json
  4. update_taxonomy_counts.py -> refreshes the counts block in MATERIALS-TAXONOMY.md
  5. verify doc/csv agreement -> fails loudly if the doc and CSV disagree

Exit code 0 only if every step passes. This is the guard against the docs drifting
away from the data, which already happened once (247 vs 454).
"""
import json
import os
import re
import subprocess
import sys

DATA = r'C:\Users\Hasee\Desktop\projekt\Game\Game\docs\data'
DOCS = r'C:\Users\Hasee\Desktop\projekt\Game\Game\docs'
PY = sys.executable

STEPS = [
    ('build', 'build_materials.py'),
    ('bugs', 'check_bugs.py'),
    ('counts', 'count_materials.py'),
    ('taxonomy', 'update_taxonomy_counts.py'),
    ('dataset', 'update_dataset_counts.py'),
]

def run(name, script):
    print(f'--- {name}: {script}')
    r = subprocess.run([PY, os.path.join(DATA, script)],
                       capture_output=True, text=True, encoding='utf-8',
                       errors='replace')
    if r.returncode != 0:
        print(r.stdout[-2000:])
        print(r.stderr[-2000:])
        return False
    return True

def main():
    for name, script in STEPS:
        if not run(name, script):
            print(f'FAILED at {name}')
            return 1

    counts = json.load(open(os.path.join(DATA, 'material-counts.json'), encoding='utf-8'))
    total = counts['total']

    doc = open(os.path.join(DOCS, 'MATERIALS-TAXONOMY.md'), encoding='utf-8').read()
    m = re.search(r'Всего материалов: \*\*(\d+)\*\*', doc)
    doc_total = int(m.group(1)) if m else -1

    ok = True
    if doc_total != total:
        print(f'MISMATCH: doc says {doc_total}, CSV has {total}')
        ok = False

    # dataset doc must agree too
    ddoc = open(os.path.join(DOCS, 'MATERIALS-DATASET.md'), encoding='utf-8').read()
    m2 = re.search(r'\| \*\*Итого\*\* \| \*\*(\d+)\*\* \|', ddoc)
    if m2 and int(m2.group(1)) != total:
        print(f'MISMATCH: MATERIALS-DATASET.md says {m2.group(1)}, CSV has {total}')
        ok = False

    # empty continents are a content gap, not an error, but report them
    empty = [c for c, n in counts['by_origin'].items() if n == 0]
    from_all = ['Аэрида', 'Гласис', 'Терания', 'Сильвана', 'Саваннарос', 'Аквария', 'Инсугния']
    missing = [c for c in from_all if counts['by_origin'].get(c, 0) == 0]
    if missing:
        print(f'CONTENT GAP: no materials for {missing}')
        ok = False

    print()
    print(f'total materials: {total}')
    print(f'doc agreement: {"OK" if ok else "FAILED"}')
    return 0 if ok else 1

if __name__ == '__main__':
    sys.exit(main())
