#!/usr/bin/env python3
"""MAT-R3 offline asset-name reconciliation (no editor, no unreal import).

Scans Game/Content/SangiusTerra/Data/Materials/**/*.uasset on disk and compares
the asset names with the ids in materials.csv (the source of truth, canon §5).
Writes:
  asset_name_reconciliation.csv        - one row per divergent CSV id
  asset_name_orphans.csv               - assets whose name is not a current CSV id
  asset_name_reconciliation_summary.json

Classification rules (conservative, never guesses an identity):
  rename_to_csv_id  exactly one strong name candidate among unclaimed assets
                    (case-insensitive equality or identical underscore-token
                    multiset). Nothing else qualifies as a rename.
  create_new        no name candidates at all AND positive evidence the row is
                    a newly added material: its base id is declared in
                    gen_materials_part6.py (BESTIARY-CANON-APPENDIX) or in
                    gen_wood.SPECIES, and a variant suffix is composed only of
                    the generator axis labels (expand_materials.A / gen_wood.AXES).
  ambiguous         several candidates, or no candidate without novelty
                    evidence. Lists every plausible candidate for human review.

Run: set "PYTHONUTF8=1" && python Game/docs/data/reconcile_asset_names.py
"""
import csv
import glob
import itertools
import json
import os
import sys
from datetime import datetime, timezone

DATA = r'C:\Users\Hasee\Desktop\projekt\Game\Game\docs\data'
CONTENT_BASE = r'C:\Users\Hasee\Desktop\projekt\Game\Game\Content\SangiusTerra\Data\Materials'
GAME_BASE = '/Game/SangiusTerra/Data/Materials'
CSV_PATH = os.path.join(DATA, 'materials.csv')

sys.path.insert(0, DATA)


def object_path(fs_path):
    rel = os.path.relpath(fs_path, CONTENT_BASE)
    rel = os.path.splitext(rel)[0].replace('\\', '/')
    name = os.path.splitext(os.path.basename(fs_path))[0]
    return GAME_BASE + '/' + rel + '.' + name


def tokens(name):
    return tuple(sorted(name.lower().split('_')))


def novelty_sources():
    """Base ids documented as new + the axis label vocabularies of the generators."""
    import gen_materials_part1 as p1
    import gen_materials_part6  # noqa: F401  (appends its rows into p1.R)
    new_bases = {r['id'] for r in p1.R}
    import gen_wood
    wood_species = {sp[0] for sp in gen_wood.SPECIES}
    wood_suffixes = {'_'.join(c[1] for c in combo)
                     for combo in itertools.product(*gen_wood.AXES)}
    import expand_materials
    flora_labels = {c[1] for axis in expand_materials.A['Flora'] for c in axis}
    return new_bases, wood_species, wood_suffixes, flora_labels


def main():
    assets = {}
    for fs_path in glob.glob(os.path.join(CONTENT_BASE, '**', '*.uasset'), recursive=True):
        name = os.path.splitext(os.path.basename(fs_path))[0]
        assets[name] = object_path(fs_path)

    with open(CSV_PATH, encoding='utf-8-sig', newline='') as stream:
        ids = [row['id'] for row in csv.DictReader(stream)]
    id_set = set(ids)

    exact = [i for i in ids if i in assets]
    missing = [i for i in ids if i not in assets]
    orphan_names = sorted(a for a in assets if a not in id_set)

    new_bases, wood_species, wood_suffixes, flora_labels = novelty_sources()

    # Pre-index unclaimed (orphan) assets for candidate search.
    by_lower = {}
    by_tokens = {}
    by_suffix = {}
    for name in orphan_names:
        by_lower.setdefault(name.lower(), []).append(name)
        by_tokens.setdefault(tokens(name), []).append(name)
        if '_' in name:
            by_suffix.setdefault(name.split('_', 1)[1], []).append(name)

    def novelty(csv_id):
        base = csv_id.split('_', 1)[0]
        suffix = csv_id.split('_', 1)[1] if '_' in csv_id else None
        if base in new_bases:
            if suffix is None:
                return 'gen_materials_part6.py (BESTIARY-CANON-APPENDIX new base)'
            if all(t in flora_labels for t in suffix.split('_')):
                return ('gen_materials_part6.py new base + expand_materials Flora axes; '
                        'variants re-attached to new bases because part6 imports before part4')
        if base in wood_species:
            if suffix is None:
                return 'gen_wood.SPECIES base'
            if suffix in wood_suffixes:
                return 'gen_wood.SPECIES base + gen_wood.AXES variant (quota round-robin shift)'
        return None

    rows = []
    counts = {'rename_to_csv_id': 0, 'create_new': 0, 'ambiguous': 0}
    for csv_id in missing:
        strong = []
        seen = set()
        for cand in by_lower.get(csv_id.lower(), []) + by_tokens.get(tokens(csv_id), []):
            if cand not in seen:
                seen.add(cand)
                strong.append(cand)
        suffix_cands = by_suffix.get(csv_id.split('_', 1)[1], []) if '_' in csv_id else []
        evidence = novelty(csv_id)

        if len(strong) == 1:
            action = 'rename_to_csv_id'
            paths = [assets[strong[0]]]
            note = 'single strong name candidate (case/token match)'
        elif len(strong) > 1:
            action = 'ambiguous'
            paths = [assets[c] for c in strong]
            note = 'multiple strong name candidates; identity not guessable'
        elif suffix_cands:
            action = 'ambiguous'
            paths = [assets[c] for c in suffix_cands]
            note = ('no name match; same variant suffix exists under other species bases '
                    '(stale variants of species still present in CSV). Evidence suggests a '
                    'new row, not a rename; repurposing a stale asset would be a guess.')
            if evidence:
                note += ' Novelty: ' + evidence
        elif evidence:
            action = 'create_new'
            paths = []
            note = evidence
        else:
            action = 'ambiguous'
            paths = []
            note = 'no candidate and no novelty evidence'

        counts[action] += 1
        rows.append({
            'csv_id': csv_id,
            'existing_asset_path': ';'.join(paths),
            'proposed_action': action,
            'candidate_count': len(paths),
            'evidence': note,
        })

    out_csv = os.path.join(DATA, 'asset_name_reconciliation.csv')
    with open(out_csv, 'w', encoding='utf-8', newline='') as stream:
        writer = csv.DictWriter(stream, fieldnames=[
            'csv_id', 'existing_asset_path', 'proposed_action', 'candidate_count', 'evidence'])
        writer.writeheader()
        writer.writerows(rows)

    orphan_rows = []
    for name in orphan_names:
        base = name.split('_', 1)[0]
        orphan_rows.append({
            'asset_name': name,
            'object_path': assets[name],
            'base_id': base,
            'base_in_csv': '1' if base in id_set else '0',
            'note': 'stale asset: name absent from current materials.csv; cleanup is a '
                    'separate editor-side decision (do not auto-delete)',
        })
    out_orphans = os.path.join(DATA, 'asset_name_orphans.csv')
    with open(out_orphans, 'w', encoding='utf-8', newline='') as stream:
        writer = csv.DictWriter(stream, fieldnames=[
            'asset_name', 'object_path', 'base_id', 'base_in_csv', 'note'])
        writer.writeheader()
        writer.writerows(orphan_rows)

    summary = {
        'generated_utc': datetime.now(timezone.utc).isoformat(timespec='seconds'),
        'csv_rows': len(ids),
        'assets_on_disk': len(assets),
        'exact_matches': len(exact),
        'divergent_csv_ids': len(missing),
        'orphan_assets': len(orphan_names),
        'actions': counts,
        'method': 'offline glob of Content uassets vs materials.csv ids; rename only on a '
                  'single case/token name match; create_new only with generator novelty '
                  'evidence; everything else ambiguous',
        'outputs': {
            'reconciliation': out_csv.replace('\\', '/'),
            'orphans': out_orphans.replace('\\', '/'),
        },
    }
    out_summary = os.path.join(DATA, 'asset_name_reconciliation_summary.json')
    with open(out_summary, 'w', encoding='utf-8') as stream:
        json.dump(summary, stream, indent=2, ensure_ascii=False)

    print(json.dumps(summary, indent=2, ensure_ascii=False))
    return 0


if __name__ == '__main__':
    sys.exit(main())
