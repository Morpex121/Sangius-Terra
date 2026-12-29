"""DATA-1/F1 rune asset seeder — merge-never-overwrite version.

Reads docs/data/runes.csv (rune_id + 13 RuneTuning effect channels + random_shift
+ normal_target) and seeds URuneData::EffectScalars. Metadata authored on the
assets (rune_id identity, element, true_name, description, synergies, opposites,
icon, decal) is PRESERVED, never overwritten — the pre-F1 generator reset
description/synergies/opposites on every run and never set RuneId/Element.

D5 dirty-trap fix (same as generate_material_assets.py): asset.modify() BEFORE
writing properties and save_loaded_asset(asset, only_if_is_dirty=False) AFTER.
Without modify() the package stays clean and the save silently skips it
(2026-11-21: 4194 material assets kept defaults through "reimports").

Pairs/triples/Resonance_* are NOT in runes.csv and stay in RuneMatrix.cpp.

Run inside UE Python (editor), e.g.:
  UnrealEditor-Cmd Game.uproject -ExecutePythonScript=".../generate_rune_assets.py" -unattended -nopause -nullrhi -nosound
"""
import csv
import json

CSV = r'C:/Users/Hasee/Desktop/projekt/Game/Game/docs/data/runes.csv'
REPORT = r'C:/Users/Hasee/Desktop/projekt/Game/Game/docs/data/runes-import-report.json'
BASE = '/Game/SangiusTerra/Data/Runes'

# CSV column -> URuneData.EffectScalars key (mirrors F1RuneScalarParity::CsvColumns).
SCALAR_COLUMNS = {
    'temperature': 'Temperature', 'light_flux': 'LightFlux', 'entropy': 'Entropy',
    'velocity': 'Velocity', 'life_force': 'LifeForce', 'memory': 'Memory',
    'gravity_z': 'GravityZ', 'resistance': 'Resistance', 'time_rate': 'TimeRate',
    'space_distortion': 'SpaceDistortion', 'void': 'Void', 'charge': 'Charge',
    'death_force': 'DeathForce', 'random_shift': 'RandomShift',
    'normal_target': 'NormalTarget',
}

# Creation-only fallback true names (legacy list); existing TrueName is preserved.
TRUE_NAMES = {
    'Fehu': 'Wealth', 'Isa': 'Stillness', 'Raidho': 'Journey', 'Uruz': 'Vitality',
    'Ansuz': 'Wisdom', 'Gebo': 'Gift', 'Wunjo': 'Joy', 'Hagalaz': 'Disruption',
    'Nauthiz': 'Need', 'Perthro': 'Mystery', 'Jera': 'Harvest', 'Eihwaz': 'Endurance',
    'Algiz': 'Protection', 'Sowilo': 'Wholeness', 'Tiwaz': 'Justice', 'Berkana': 'Growth',
    'Ehwaz': 'Trust', 'Mannaz': 'Humanity', 'Laguz': 'Flow', 'Inguz': 'Potential',
    'Dagaz': 'Transformation', 'Othala': 'Inheritance', 'Wyrd': 'Fate',
    'Anaerobic': 'Breathlessness', 'Chronos': 'Time', 'Kairos': 'The Opportune Moment',
    'Entropia': 'Dissolution', 'Synthesis': 'Union', 'Aether': 'Quintessence',
    'Anima': 'Soul', 'Physis': 'Nature', 'Logos': 'Reason', 'Chaos': 'Chaos',
    'Cosmos': 'Order of the Stars', 'Zoe': 'Life', 'Thanatos': 'Death',
    'Balance': 'Equilibrium', 'Antagonia': 'Opposition', 'Akasha': 'The Void Archive',
    'TheOne': 'Unity', 'Spark': 'Dragonfire', 'Scale': 'Ward', 'Claw': 'Ferocity',
    'Eye': 'Insight',
}


def load_rows():
    rows = []
    with open(CSV, 'r', encoding='utf-8-sig', newline='') as stream:
        for row in csv.DictReader(stream):
            if not row.get('rune_id'):
                raise RuntimeError('runes.csv row without rune_id')
            rows.append(row)
    if len(rows) != 44:
        raise RuntimeError('runes.csv must carry 44 runes, got %d' % len(rows))
    return rows


def rune_enum(rune_id):
    """ERuneId value by enumerator name, case-insensitive (UE Python naming)."""
    import unreal
    for name in dir(unreal.RuneId):
        if name.lower().replace('_', '') == rune_id.lower().replace('_', ''):
            return getattr(unreal.RuneId, name)
    raise RuntimeError('unknown ERuneId enumerator: ' + rune_id)


def scalars_from_row(row):
    import unreal
    values = {}
    for column, key in SCALAR_COLUMNS.items():
        cell = row.get(column, '')
        values[unreal.Name(key)] = float(cell) if cell != '' else 0.0
    return values


def main():
    import unreal

    rows = load_rows()
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    factory = unreal.DataAssetFactory()
    factory.set_editor_property('data_asset_class', unreal.load_class(None, '/Script/Game.RuneData'))

    # Index existing rune assets by name so reimport updates them in place.
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    arfilter = unreal.ARFilter(
        package_paths=[BASE],
        recursive_paths=True,
        class_paths=[unreal.TopLevelAssetPath('/Script/Game', 'RuneData')])
    existing_by_id = {}
    for ad in registry.get_assets(arfilter):
        name = str(ad.asset_name)
        if name.startswith('Rune_'):
            existing_by_id[name[len('Rune_'):]] = str(ad.package_name) + '.' + name

    created = 0
    imported = 0
    failed = []
    for row in rows:
        rune_id = row['rune_id']
        try:
            expected_enum = rune_enum(rune_id)
            existing_path = existing_by_id.get(rune_id)
            asset = unreal.load_asset(existing_path) if existing_path else None
            if not asset:
                asset = unreal.load_asset(BASE + '/Rune_' + rune_id)
            is_new = asset is None
            if is_new:
                asset = asset_tools.create_asset('Rune_' + rune_id, BASE, None, factory)
                if not asset:
                    raise RuntimeError('create_asset returned None')
                created += 1
            else:
                # Identity is merge-never-overwrite: a mismatch is a defect to
                # report, not something to silently rewrite.
                current = asset.get_editor_property('rune_id')
                if current != expected_enum:
                    raise RuntimeError('rune_id mismatch on existing asset (kept, not overwritten)')

            # D5: modify() BEFORE property writes; save only_if_is_dirty=False below.
            asset.modify()
            if is_new:
                asset.set_editor_property('rune_id', expected_enum)
                true_name = TRUE_NAMES.get(rune_id, rune_id)
                asset.set_editor_property('true_name', unreal.Text(true_name))
                asset.set_editor_property('description', unreal.Text('The rune of ' + true_name + '.'))
                asset.set_editor_property('magnitude_default', 1.0)
                asset.set_editor_property('resonance_cost', 0.0)
            # Existing metadata (element/true_name/description/synergies/opposites/
            # icon/decal) is deliberately NOT touched here.
            asset.set_editor_property('effect_scalars', scalars_from_row(row))
            unreal.EditorAssetLibrary.save_loaded_asset(asset, False)
            imported += 1
        except Exception as error:
            failed.append({'id': rune_id, 'reason': str(error)})

    with open(REPORT, 'w', encoding='utf-8') as stream:
        json.dump({'imported': imported, 'created': created, 'failed': failed}, stream, indent=2)
    print('RUNE_ASSETS_CREATED=' + str(created))
    print('RUNE_ASSETS_TOTAL=' + str(len(rows)))
    print('RUNE_ASSETS_IMPORTED=' + str(imported))
    print('RUNE_ASSETS_FAILED=' + str(len(failed)))
    return 0 if not failed else 1


if __name__ == '__main__':
    raise SystemExit(main())