"""MAT-R3 full reconciliation commandlet (decision 2026-11-19: keep 4402).

1. Delete the 206 stale orphan generated assets (asset_name_orphans.csv).
2. Run the canonical generator (Source/Game/Data/generate_material_assets.py)
   in editor mode: updates 4194 in place, creates 208 divergent csv_ids
   (map rewritten ambiguous->create_new by apply_reconciliation_decision.py).
3. Verify the final MaterialData asset count equals the CSV row count.

Run after building GameEditor:
  "C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe"
  "C:/Users/Hasee/Desktop/projekt/Game/Game/Game.uproject"
  -run=pythonscript -script="C:/Users/Hasee/Desktop/projekt/Game/Game/docs/data/reconcile_material_assets.py"
  -unattended -nosplash -nullrhi -stdout -FullStdOutLogOutput
"""
import csv
import importlib.util
import unreal

GEN = r'C:/Users/Hasee/Desktop/projekt/Game/Game/Source/Game/Data/generate_material_assets.py'
ORPHANS = r'C:/Users/Hasee/Desktop/projekt/Game/Game/docs/data/asset_name_orphans.csv'

spec = importlib.util.spec_from_file_location('matgen', GEN)
gen = importlib.util.module_from_spec(spec)
spec.loader.exec_module(gen)

deleted = 0
delete_failed = []
with open(ORPHANS, 'r', encoding='utf-8', newline='') as stream:
    for row in csv.DictReader(stream):
        path = row['object_path']
        if unreal.EditorAssetLibrary.does_asset_exist(path):
            if unreal.EditorAssetLibrary.delete_asset(path):
                deleted += 1
            else:
                delete_failed.append(path)
                print('DELETE_FAIL ' + path)
print('ORPHANS_DELETED=%d FAILED=%d' % (deleted, len(delete_failed)))

rows = gen.load_rows()
entries = gen.load_map(gen.MAP)

# Commandlet startup race: registry may be unscanned (dump-material-types 2026-11-21
# got 0 assets without explicit scan). An empty index would make run_editor CREATE
# duplicates for every CSV row — scan and wait first, then guard the count.
registry = unreal.AssetRegistryHelpers.get_asset_registry()
registry.search_all_assets(True)
registry.wait_for_completion()
_guard_filter = unreal.ARFilter(
    package_paths=[gen.BASE],
    recursive_paths=True,
    class_paths=[unreal.TopLevelAssetPath('/Script/Game', 'MaterialData')])
_existing_count = len(registry.get_assets(_guard_filter))
print('PRE_IMPORT_ASSET_COUNT=%d' % _existing_count)
if _existing_count < len(rows) // 2:
    raise RuntimeError('registry index suspiciously small (%d vs %d CSV rows) — aborting to avoid duplicate creation'
                       % (_existing_count, len(rows)))

rc = gen.run_editor(rows, entries, False)
print('GENERATOR_RC=%d ROWS=%d' % (rc, len(rows)))

registry = unreal.AssetRegistryHelpers.get_asset_registry()
arfilter = unreal.ARFilter(
    package_paths=[gen.BASE],
    recursive_paths=True,
    class_paths=[unreal.TopLevelAssetPath('/Script/Game', 'MaterialData')])
assets = registry.get_assets(arfilter)
print('FINAL_ASSET_COUNT=%d' % len(assets))

if rc == 0 and not delete_failed and len(assets) == len(rows):
    print('RECONCILE_OK')
else:
    raise RuntimeError('reconciliation incomplete: rc=%d delete_failed=%d count=%d'
                       % (rc, len(delete_failed), len(assets)))