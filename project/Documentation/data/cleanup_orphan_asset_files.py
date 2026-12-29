"""File-level cleanup of the 206 stale orphan MaterialData assets.

The reconcile commandlet's EditorAssetLibrary.delete_asset removed them from
the in-memory registry but left the .uasset files on disk (unattended
commandlet without source control), so a fresh AssetRegistry scan still saw
4608 assets. Decision 2026-11-19 (human, keep 4402) authorizes removing these
stale GENERATED data assets; git history preserves them.
"""
import csv
import glob
import os
import sys

ORPHANS = r'C:/Users/Hasee/Desktop/projekt/Game/Game/docs/data/asset_name_orphans.csv'
CONTENT = r'C:/Users/Hasee/Desktop/projekt/Game/Game/Content'
DEFAULT_CSV = r'C:/Users/Hasee/Desktop/projekt/Game/Game/docs/data/materials.csv'
CSV_PATH = sys.argv[1] if len(sys.argv) > 1 else DEFAULT_CSV
expected_total = len(list(csv.DictReader(open(CSV_PATH, encoding='utf-8-sig'))))

removed = 0
missing = []
with open(ORPHANS, 'r', encoding='utf-8', newline='') as stream:
    orphans = list(csv.DictReader(stream))
for row in orphans:
    package = row['object_path'].split('.')[0]
    rel = package.replace('/Game/', '', 1)
    path = os.path.join(CONTENT, rel + '.uasset')
    if os.path.exists(path):
        os.remove(path)
        removed += 1
    else:
        missing.append(path)

total = len(glob.glob(CONTENT + '/SangiusTerra/Data/Materials/**/*.uasset', recursive=True))
print('FILES_REMOVED=%d MISSING=%d TOTAL_UASSET=%d' % (removed, len(missing), total))
for path in missing[:10]:
    print('MISSING ' + path)
if removed + len(missing) == len(orphans) and total == expected_total:
    print('CLEANUP_OK')
else:
    raise RuntimeError('cleanup mismatch: removed=%d missing=%d total=%d (orphans=%d csv=%d)'
                       % (removed, len(missing), total, len(orphans), expected_total))