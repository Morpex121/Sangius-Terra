import csv
import json
import unreal

CSV = r'C:/Users/Hasee/Desktop/projekt/Game/Game/docs/data/materials.csv'
REPORT = r'C:/Users/Hasee/Desktop/projekt/Game/Game/docs/data/materials-import-report.json'
BASE = '/Game/SangiusTerra/Data/Materials'
CHUNK = 50
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
factory = unreal.DataAssetFactory()
factory.set_editor_property('data_asset_class', unreal.load_class(None, '/Script/Game.MaterialData'))

folders = {
    'Ore': 'Ores', 'MagicOre': 'Ores', 'Metal': 'Metals', 'MagicAlloy': 'Alloys',
    'Alloy': 'Alloys', 'Rock': 'Rocks', 'Soil': 'Soils', 'Wood': 'Wood',
    'Fiber': 'Fibers', 'Cloth': 'Cloth', 'Food': 'Food', 'Liquid': 'Liquids',
    'Crystal': 'Crystals', 'Gem': 'Gems', 'Ceramic': 'Glass',
    'Alchemical': 'Liquids', 'Flora': 'Wood', 'Creature': 'Fibers'
}
excluded = {'DragonBlood', 'AldrinsStaff', 'VoidseedFlower'}

def number(row, key):
    value = row.get(key, '')
    return float(value) if value else 0.0

def flag(row, name):
    return name in (row.get('flags', '') or '').split('|')

def seed(asset, row):
    # Keep CSV parsing and enum validation in the C++ importer, which is also
    # covered by the automation tests. Unreal exposes this static function in
    # Python using snake_case.
    values = {str(key): str(value) for key, value in row.items()}
    if not unreal.MaterialData.import_from_row(asset, values):
        raise RuntimeError('ImportFromRow rejected the row')

rows = []
flag_names = {'inert', 'corrosive', 'edible', 'toxic', 'dust', 'paramagnetic'}
with open(CSV, 'r', encoding='utf-8-sig', newline='') as stream:
    reader = csv.reader(stream)
    headers = next(reader)
    for values in reader:
        # A legacy generator bug omitted an empty memory cell when a flag was
        # present. Repair only that unambiguous shape before DictReader-style
        # mapping; all other malformed rows remain visible to the importer.
        if len(values) == len(headers) and values[16].lower() in flag_names and values[17].replace('.', '', 1).isdigit():
            values[19] = values[16]
            values[16] = ''
        row = dict(zip(headers, values))
        if row['id'] not in excluded and not row['id'].startswith('Relic'):
            rows.append(row)

failed = []
created = 0
chunks = 0
for start in range(0, len(rows), CHUNK):
    chunk = rows[start:start + CHUNK]
    chunks += 1
    for row in chunk:
        try:
            folder = folders.get(row['category'], row['category'])
            package = BASE + '/' + folder
            path = package + '/' + row['id']
            asset = unreal.load_asset(path)
            if not asset:
                asset = asset_tools.create_asset(row['id'], package, None, factory)
                if not asset:
                    raise RuntimeError('create_asset returned None')
                created += 1
            seed(asset, row)
            unreal.EditorAssetLibrary.save_loaded_asset(asset)
        except Exception as error:
            failed.append({'id': row.get('id', ''), 'reason': str(error)})
    unreal.EditorAssetLibrary.save_directory(BASE + '/' + folders.get(chunk[0]['category'], chunk[0]['category']))

with open(REPORT, 'w', encoding='utf-8') as report:
    json.dump({'imported': len(rows) - len(failed), 'failed': failed, 'chunks': chunks}, report, indent=2)
print('MATERIAL_ASSETS_CREATED=' + str(created))
print('MATERIAL_ASSETS_IMPORTED=' + str(len(rows) - len(failed)))
print('MATERIAL_ASSETS_FAILED=' + str(len(failed)))
