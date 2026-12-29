"""Diagnostic: count UMaterialData.MaterialType across all registry assets.
Answers which of Stone/Wood/Metal/Water is missing for PlayRoom (run-20261121-170153).
Read-only: loads assets, changes nothing, saves nothing.
Result file: C:/Temp/ue-runs/dump-material-types-result.txt
"""
import unreal
import collections

OUT = r'C:/Temp/ue-runs/dump-material-types-result.txt'
lines = []

reg = unreal.AssetRegistryHelpers.get_asset_registry()
reg.search_all_assets(True)
reg.wait_for_completion()

assets = reg.get_assets_by_path('/Game/SangiusTerra/Data/Materials', recursive=True)
lines.append('DUMP total_registry=%d' % len(assets))
counts = collections.Counter()
samples = {}
loaded = 0
failed = 0
classes = collections.Counter()
for a in assets:
    classes[str(a.asset_class_path.asset_name)] += 1
    if a.asset_class_path.asset_name != 'MaterialData':
        continue
    obj = a.get_asset()
    if obj is None:
        failed += 1
        continue
    loaded += 1
    t = str(obj.get_editor_property('material_type'))
    counts[t] += 1
    samples.setdefault(t, str(a.asset_name))

lines.append('DUMP classes=%s' % sorted(classes.items()))
lines.append('DUMP loaded=%d failed=%d' % (loaded, failed))
for t, n in sorted(counts.items()):
    lines.append('DUMP type=%s count=%d sample=%s' % (t, n, samples[t]))
for want in ['Stone', 'Wood', 'Metal', 'Water']:
    hit = [t for t in counts if want in t]
    lines.append('DUMP want=%s present=%s' % (want, hit if hit else 'MISSING'))
lines.append('DUMP_DONE')

with open(OUT, 'w', encoding='utf-8') as f:
    f.write('\n'.join(lines) + '\n')
for ln in lines:
    unreal.log_warning(ln)