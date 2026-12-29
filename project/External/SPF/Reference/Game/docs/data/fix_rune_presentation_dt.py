"""Fix DT_RunePresentation row struct in place (L3/CS4 blocker).

RowStruct is read-only in Python; UDataTableTools::SetTableRowStruct (C++
editor utility) clears the old-struct rows and swaps to the native
FRunePresentationRow. Rows are then re-imported from JSON, preserving any
authored Icon/Gesture soft paths captured from the old table.

Run after building GameEditor:
  "C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe"
  "C:/Users/Hasee/Desktop/projekt/Game/Game/Game.uproject"
  -run=pythonscript -script="C:/Users/Hasee/Desktop/projekt/Game/Game/docs/data/fix_rune_presentation_dt.py"
  -unattended -nosplash -nullrhi -stdout -FullStdOutLogOutput
"""
import json
import unreal

PATH = '/Game/Presentation/Runes/DT_RunePresentation'
LIB = unreal.DataTableFunctionLibrary

RUNES = [
    'Fehu', 'Isa', 'Raidho', 'Uruz', 'Ansuz', 'Gebo', 'Wunjo', 'Hagalaz',
    'Nauthiz', 'Perthro', 'Jera', 'Eihwaz', 'Algiz', 'Sowilo', 'Tiwaz',
    'Berkana', 'Ehwaz', 'Mannaz', 'Laguz', 'Inguz', 'Dagaz', 'Othala',
    'Wyrd', 'Anaerobic', 'Chronos', 'Kairos', 'Entropia', 'Synthesis',
    'Aether', 'Anima', 'Physis', 'Logos', 'Chaos', 'Cosmos', 'Zoe',
    'Thanatos', 'Balance', 'Antagonia', 'Akasha', 'TheOne', 'Spark',
    'Scale', 'Claw', 'Eye',
]

dt = unreal.EditorAssetLibrary.load_asset(PATH)
if dt is None:
    raise RuntimeError('DT not found: %s' % PATH)

old_rows = {}
try:
    for row in json.loads(LIB.export_data_table_to_json_string(dt)):
        name = str(row.get('Name', ''))
        low = {str(k).lower(): v for k, v in row.items()}
        old_rows[name] = {
            'rune': low.get('rune', name),
            'icon': low.get('icon', '') or '',
            'gesture': low.get('gesture', '') or '',
        }
except Exception as e:
    print('OLD_JSON_PARSE_FAIL %s' % e)
print('OLD_ROWS_CAPTURED %d' % len(old_rows))

ok = unreal.DataTableTools.set_table_row_struct(dt, unreal.RunePresentationRow.static_struct())
print('STRUCT_SWAPPED %s struct=%s rows=%d' % (
    ok, dt.get_editor_property('row_struct').get_name(),
    len(LIB.get_data_table_row_names(dt))))
if not ok:
    raise RuntimeError('SetTableRowStruct failed')

new_rows = []
for name in RUNES:
    src = old_rows.get(name, {})
    rune_val = src.get('rune', name)
    if not isinstance(rune_val, str):
        rune_val = name
    new_rows.append({
        'Name': name,
        'Rune': rune_val,
        'Icon': src.get('icon', ''),
        'Gesture': src.get('gesture', ''),
    })
LIB.fill_data_table_from_json_string(dt, json.dumps(new_rows))
unreal.EditorAssetLibrary.save_asset(PATH)

check = unreal.EditorAssetLibrary.load_asset(PATH)
print('DT_OK rows=%d struct=%s' % (
    len(LIB.get_data_table_row_names(check)),
    check.get_editor_property('row_struct').get_name()))