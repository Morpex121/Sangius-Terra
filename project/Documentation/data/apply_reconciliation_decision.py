"""Apply the human decision (2026-11-19) to the MAT-R3 reconciliation map.

Decision: keep 4402 materials (canon 4400 + Parchment/SealingWax). The 172
ambiguous Flora variants are NEW identities under their CSV ids (dataset
regeneration drift, not renames); the 206 orphan assets are stale generated
data and are removed by the reconcile commandlet. So every divergent csv_id
becomes create_new. CSV stays the source of truth; no blind renames.
"""
import csv
import json

MAP = r'C:/Users/Hasee/Desktop/projekt/Game/Game/docs/data/asset_name_reconciliation.csv'
SUMMARY = r'C:/Users/Hasee/Desktop/projekt/Game/Game/docs/data/asset_name_reconciliation_summary.json'

with open(MAP, 'r', encoding='utf-8', newline='') as stream:
    reader = csv.DictReader(stream)
    fields = reader.fieldnames
    rows = list(reader)

changed = 0
for row in rows:
    if row['proposed_action'] == 'ambiguous':
        row['proposed_action'] = 'create_new'
        row['evidence'] = (row.get('evidence', '') +
                           ' | decision 2026-11-19 (human): new identity under CSV id; stale orphan removed separately').strip(' |')
        changed += 1

with open(MAP, 'w', encoding='utf-8', newline='') as stream:
    writer = csv.DictWriter(stream, fieldnames=fields)
    writer.writeheader()
    writer.writerows(rows)

with open(SUMMARY, 'r', encoding='utf-8') as stream:
    summary = json.load(stream)
summary['decision_20261119'] = {
    'keep_4402': True,
    'canon_entry_pending_human': 'CANON.md §5 count 4400->4402 + §14 record',
    'ambiguous_resolved_as_create_new': changed,
    'orphan_cleanup': '206 stale generated assets removed by reconcile_material_assets.py commandlet',
    'test_constant': 'MaterialDataTests.cpp MaterialImport 4400->4402',
}
with open(SUMMARY, 'w', encoding='utf-8') as stream:
    json.dump(summary, stream, indent=2, ensure_ascii=False)

print('DECISION_APPLIED ambiguous->create_new=%d total_divergent=%d' % (changed, len(rows)))