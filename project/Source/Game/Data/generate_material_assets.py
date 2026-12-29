"""MAT-R3 material asset seeder — rename-map-aware version.

Patched copy of Game/Source/Game/Data/generate_material_assets.py (the original
is outside this session's write zone and was left untouched; the main session
decides whether to replace it with this file or run this one directly).

What the patch adds on top of the original id-indexing logic (unchanged):
  * Loads asset_name_reconciliation.csv (produced offline by
    reconcile_asset_names.py).
  * --dry-run: prints the full plan (in-place updates / renames / creates /
    skips) using a disk glob instead of the AssetRegistry. Pure Python, no
    unreal import, writes nothing. Safe to run without the editor.
  * --apply-renames: editor-side only. Executes the unambiguous
    rename_to_csv_id entries of the map BEFORE the id index is built, so the
    original index-by-id flow then finds the renamed assets and updates them
    in place. Ambiguous entries are never touched.
  * Duplicate guard: a CSV id that has no exact-match asset and is listed in
    the map as ambiguous (or as a rename that has not been applied yet) is
    SKIPPED and reported, never blind-created. Ids marked create_new — and
    ids absent from the map — follow the original create/seed path.

Usage:
  offline plan:   set "PYTHONUTF8=1" && python generate_material_assets.py --dry-run
  editor seeding: run inside UE Python with --apply-renames once the main
                  session has reviewed the map; without the flag no renames
                  happen and unresolved ids stay skipped.

Feature 11 (material-visual-4402) second pass — data-driven visuals, v1 NO schema
change (design: Game/docs/specs/2026-11-24/material-visual-4402-design.md):
  offline plan:   set "PYTHONUTF8=1" && python generate_material_assets.py --visuals-dry-run
  headless run (orchestrator ONLY, no build/editor running):
    "C:\\Program Files\\Epic Games\\UE_5.8\\Engine\\Binaries\\Win64\\UnrealEditor-Cmd.exe"
      "C:\\Users\\Hasee\\Desktop\\projekt\\Game\\Game\\Game.uproject" -run=pythonscript
      -script="C:/Users/Hasee/Desktop/projekt/Game/Game/Source/Game/Data/generate_material_assets.py --author-masters --visuals"
      -stdout -FullStdOutLogOutput -unattended -nosplash
  --author-masters / --visuals delegate to C++ UMaterialVisualAuthor
  (Materials/MaterialVisualAuthor.cpp, WITH_EDITOR; owner decision 2026-11-24:
  Python Material.Expressions is protected). AuthorMasters creates M_ST_Master
  (opaque) / M_ST_Glass (translucent) if absent (idempotent); GenerateVisuals
  creates MI_ST_<Id> per UMaterialData asset (parent by category, id-index,
  skip-if-correct-parent — same discipline as the DataAsset seed).
  Runtime resolver: Data/MaterialVisualResolver.* — chain is
  MI_ST_<Id> -> Twinmotion category pool (FNV-1a hash(id) pick) -> ST master ->
  pack fallback -> M_Stone.

Owner enrichment 2026-11-24 — Twinmotion Materials as PRIMARY texture source:
  Content/TwinmotionMaterials/Materials holds ~470 MI_* PBR surfaces by folder
  (Metal 37, Wood 5 + Parquet 30, Stones 3 + Concrete 21 + Brick 21 + Marble 79,
  Ground 70, Fabric 20 + Leather 15, Glass 12, Tiles 24, Emissive 13, Plastic 19;
  the marketing counts include T_* textures). Category -> pool mapping lives in
  MATVIS_POOL_FOLDERS below and is MIRRORED in MaterialVisualResolver.cpp
  (MatVisPoolFolders) — keep both in sync. Pools are sorted object paths in both
  languages and the FNV-1a hash is identical, so the editor-side texture pick and
  the runtime fallback pick select the SAME surface per id.
  --visuals parents MI_ST to the ST masters (Tint/Emissive contract for runtime
  char/incandescence MIDs) and copies BaseColor/Normal textures from the chosen
  Twinmotion surface's ACTUAL parameter overrides (texture stems do NOT match MI
  names — Metal MI_AluPanels150wide uses T_150Wide_BC — so name-guessing is unsafe;
  matvis_surface_textures walks the surface's MI parent chain instead). Our packs
  (TreeBark/Rock_Collection/MetalMat) supplement when a surface exposes no
  readable textures. Glass categories keep the tint-driven translucent master;
  their Twinmotion surface is the resolver fallback. Liquid keeps M_Lake.

Owner supplement packs 2026-11-24 (MATVIS_EXTRA_PACKS, mirrored in the resolver):
  Wood += Substance_Materials_Vol1_Wood/Materials (26 MI_Submat_V1_* surfaces),
  Crystal/Gem/Ceramic += AdvancedRealisticGlass/Materials (13 MI_Glass* surfaces),
  Soil += GrassMat/Materials (6 IM_GrassMat_Inst* surfaces). Twinmotion is KEPT;
  the hash pick spans both sources. Ultimate Rocks / Stylize Material V4 rejected
  (low-poly, below the realism bar).
"""
import argparse
import colorsys
import csv
import glob
import json
import os

CSV = r'C:/Users/Hasee/Desktop/projekt/Game/Game/docs/data/materials.csv'
REPORT = r'C:/Users/Hasee/Desktop/projekt/Game/Game/docs/data/materials-import-report.json'
MAP = r'C:/Users/Hasee/Desktop/projekt/Game/Game/docs/data/asset_name_reconciliation.csv'
CONTENT_BASE = r'C:/Users/Hasee/Desktop/projekt/Game/Game/Content/SangiusTerra/Data/Materials'
BASE = '/Game/SangiusTerra/Data/Materials'
CHUNK = 50

folders = {
    'Ore': 'Ores', 'MagicOre': 'Ores', 'Metal': 'Metals', 'MagicAlloy': 'Alloys',
    'Alloy': 'Alloys', 'Rock': 'Rocks', 'Soil': 'Soils', 'Ice': 'Ice', 'Wood': 'Wood',
    'Fiber': 'Fibers', 'Cloth': 'Cloth', 'Food': 'Food', 'Liquid': 'Liquids',
    'Crystal': 'Crystals', 'Gem': 'Gems', 'Ceramic': 'Glass',
    'Alchemical': 'Alchemical', 'Flora': 'Flora', 'Creature': 'Creature'
}
excluded = {'DragonBlood', 'AldrinsStaff', 'VoidseedFlower'}


def load_rows():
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
                # Merge, never overwrite: WhaleBlubber/VenomSac already carry
                # 'decomposes' in flags; overwriting dropped it (ReimportParity 2/4402).
                moved = values[16]
                kept = [f for f in values[19].split('|') if f]
                if moved not in kept:
                    kept.append(moved)
                values[19] = '|'.join(kept)
                values[16] = ''
            row = dict(zip(headers, values))
            if row['id'] not in excluded and not row['id'].startswith('Relic'):
                rows.append(row)
    return rows


def load_map(map_path):
    """csv_id -> {'action', 'paths'} from the reconciliation map. Missing map = {}."""
    entries = {}
    if not os.path.exists(map_path):
        return entries
    with open(map_path, 'r', encoding='utf-8', newline='') as stream:
        for row in csv.DictReader(stream):
            paths = [p for p in (row.get('existing_asset_path') or '').split(';') if p]
            entries[row['csv_id']] = {'action': row['proposed_action'], 'paths': paths}
    return entries


def disk_index():
    """Offline asset_name -> object path, mirrors the AssetRegistry index."""
    index = {}
    for fs_path in glob.glob(os.path.join(CONTENT_BASE, '**', '*.uasset'), recursive=True):
        name = os.path.splitext(os.path.basename(fs_path))[0]
        rel = os.path.splitext(os.path.relpath(fs_path, CONTENT_BASE))[0].replace('\\', '/')
        index[name] = BASE + '/' + rel + '.' + name
    return index


def dry_run(rows, entries):
    index = disk_index()
    plan = {'update_in_place': [], 'rename': [], 'create': [],
            'skip_ambiguous': [], 'skip_rename_pending': []}
    for row in rows:
        csv_id = row['id']
        entry = entries.get(csv_id)
        if csv_id in index:
            plan['update_in_place'].append(csv_id)
        elif entry and entry['action'] == 'rename_to_csv_id' and len(entry['paths']) == 1:
            plan['rename'].append(csv_id + ' <- ' + entry['paths'][0])
        elif entry and entry['action'] == 'ambiguous':
            plan['skip_ambiguous'].append(csv_id)
        elif entry and entry['action'] == 'rename_to_csv_id':
            plan['skip_rename_pending'].append(csv_id)
        else:
            # create_new entry, or id absent from the map: original create path.
            folder = folders.get(row['category'], row['category'])
            plan['create'].append(csv_id + ' -> ' + BASE + '/' + folder)
    print('DRY-RUN plan (no writes, no editor):')
    for kind in ('update_in_place', 'rename', 'create', 'skip_ambiguous', 'skip_rename_pending'):
        print(f'  {kind}: {len(plan[kind])}')
    for kind in ('rename', 'create', 'skip_ambiguous', 'skip_rename_pending'):
        for line in plan[kind]:
            print(f'  [{kind}] {line}')
    print('DRY_RUN_OK')
    return 0


def run_editor(rows, entries, apply_renames):
    import unreal

    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    factory = unreal.DataAssetFactory()
    factory.set_editor_property('data_asset_class', unreal.load_class(None, '/Script/Game.MaterialData'))

    renames_applied = []
    if apply_renames:
        # Execute only unambiguous rename entries, before the id index is built.
        for csv_id, entry in entries.items():
            if entry['action'] != 'rename_to_csv_id' or len(entry['paths']) != 1:
                continue
            old_path = entry['paths'][0]
            old_package = old_path.split('.')[0]
            new_package = old_package.rsplit('/', 1)[0] + '/' + csv_id
            if not unreal.EditorAssetLibrary.does_asset_exist(old_path):
                print(f'RENAME SKIP (source gone): {csv_id} <- {old_path}')
                continue
            if unreal.EditorAssetLibrary.does_asset_exist(new_package + '.' + csv_id):
                print(f'RENAME SKIP (target exists): {csv_id}')
                continue
            if unreal.EditorAssetLibrary.rename_asset(old_path, new_package + '.' + csv_id):
                renames_applied.append({'csv_id': csv_id, 'from': old_path})
            else:
                print(f'RENAME FAILED: {csv_id} <- {old_path}')

    # Index existing material assets by name so reimport updates them in place no
    # matter which folder a historical import placed them in. Without this, rows
    # whose original asset lives in a different folder get duplicated.
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    arfilter = unreal.ARFilter(
        package_paths=[BASE],
        recursive_paths=True,
        class_paths=[unreal.TopLevelAssetPath('/Script/Game', 'MaterialData')])
    existing_by_id = {}
    for ad in registry.get_assets(arfilter):
        existing_by_id[str(ad.asset_name)] = str(ad.package_name) + '.' + str(ad.asset_name)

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
        # C++ ImportFromRow does not MarkPackageDirty; without modify() the package
        # stays clean and save_loaded_asset(only_if_is_dirty=True) silently skips it
        # (2026-11-21: 4194 assets kept default MaterialType=Stone through "reimports").
        asset.modify()
        if not unreal.MaterialData.import_from_row(asset, values):
            raise RuntimeError('ImportFromRow rejected the row')

    failed = []
    skipped = []
    created = 0
    chunks = 0
    for start in range(0, len(rows), CHUNK):
        chunk = rows[start:start + CHUNK]
        chunks += 1
        for row in chunk:
            try:
                existing_path = existing_by_id.get(row['id'])
                asset = unreal.load_asset(existing_path) if existing_path else None
                if not asset:
                    entry = entries.get(row['id'])
                    if entry and entry['action'] in ('ambiguous', 'rename_to_csv_id'):
                        # Unresolved divergence: never blind-create (duplicates).
                        skipped.append({'id': row['id'], 'action': entry['action']})
                        continue
                    folder = folders.get(row['category'], row['category'])
                    package = BASE + '/' + folder
                    asset = asset_tools.create_asset(row['id'], package, None, factory)
                    if not asset:
                        raise RuntimeError('create_asset returned None')
                    created += 1
                seed(asset, row)
                unreal.EditorAssetLibrary.save_loaded_asset(asset, False)
            except Exception as error:
                failed.append({'id': row.get('id', ''), 'reason': str(error)})
        unreal.EditorAssetLibrary.save_directory(BASE + '/' + folders.get(chunk[0]['category'], chunk[0]['category']))

    with open(REPORT, 'w', encoding='utf-8') as report:
        json.dump({'imported': len(rows) - len(failed) - len(skipped), 'failed': failed,
                   'chunks': chunks, 'created': created,
                   'skipped_reconciliation': skipped, 'renames_applied': renames_applied},
                  report, indent=2)
    print('MATERIAL_ASSETS_CREATED=' + str(created))
    print('MATERIAL_ASSETS_IMPORTED=' + str(len(rows) - len(failed) - len(skipped)))
    print('MATERIAL_ASSETS_FAILED=' + str(len(failed)))
    print('MATERIAL_ASSETS_SKIPPED_RECONCILIATION=' + str(len(skipped)))
    print('MATERIAL_RENAMES_APPLIED=' + str(len(renames_applied)))
    return 0 if not failed else 1


# --- Feature 11 (material-visual-4402): masters + MI_ST_<Id> second pass --------
# v1 derive uses ONLY real UMaterialData/CSV fields (Category, phystype, Porosity,
# elec, magic_cond, gangue, aff1/aff2) — NO schema change, ReimportParity stays green.
VISUAL_BASE = '/Game/SangiusTerra/Materials/Visuals'
VISUAL_CONTENT_DIR = r'C:/Users/Hasee/Desktop/projekt/Game/Game/Content/SangiusTerra/Materials/Visuals'
VISUAL_REPORT = r'C:/Users/Hasee/Desktop/projekt/Game/Game/docs/data/materials-visual-report.json'
GLASS_CATEGORIES = {'Liquid', 'Crystal', 'Gem', 'Ceramic', 'Alchemical'}

# School colors: mirror of RuneTokenTrace.cpp:14 (RuneTokenSchoolColor). Motion/Wind
# have no token color there -> neutral gray fallback.
SCHOOL_COLORS = {
    'Fire': (1.00, 0.35, 0.10), 'Ice': (0.55, 0.80, 1.00), 'Life': (0.30, 0.90, 0.40),
    'Death': (0.40, 0.40, 0.45), 'Gravity': (0.50, 0.30, 0.70), 'Knowledge': (0.30, 0.85, 0.90),
    'Space': (0.40, 0.70, 1.00), 'Chaos': (0.90, 0.30, 0.80), 'Order': (0.90, 0.85, 0.40),
    'Time': (0.80, 0.70, 0.30), 'Illusion': (0.85, 0.60, 1.00), 'Blood': (0.70, 0.05, 0.10),
    'Nature': (0.20, 0.70, 0.30), 'Memory': (0.60, 0.80, 0.90),
}

# Category base palette (HSV); hash(id) adds deterministic jitter (design §Derive).
CATEGORY_PALETTE = {
    'Metal': (0.58, 0.06, 0.72), 'Alloy': (0.11, 0.18, 0.68), 'MagicAlloy': (0.75, 0.25, 0.70),
    'Ore': (0.09, 0.22, 0.52), 'MagicOre': (0.60, 0.25, 0.55), 'Rock': (0.08, 0.12, 0.55),
    'Soil': (0.07, 0.38, 0.40), 'Wood': (0.07, 0.45, 0.45), 'Fiber': (0.10, 0.25, 0.60),
    'Cloth': (0.60, 0.20, 0.65), 'Food': (0.05, 0.50, 0.60), 'Liquid': (0.55, 0.50, 0.70),
    'Crystal': (0.55, 0.25, 0.85), 'Gem': (0.75, 0.50, 0.80), 'Ceramic': (0.08, 0.15, 0.80),
    'Alchemical': (0.45, 0.50, 0.75), 'Flora': (0.30, 0.50, 0.55), 'Creature': (0.02, 0.35, 0.55),
    'Other': (0.0, 0.0, 0.60),
}

# Pack texture sets ALREADY in Content (design §C) — SUPPLEMENT since the owner
# enrichment: the primary source is the hash-picked Twinmotion surface's own
# textures (matvis_surface_textures, editor-side); these pack sets are the fallback
# when a surface exposes no readable overrides. Liquid/Crystal/Gem/Ceramic/
# Alchemical stay tint-driven glass (Twinmotion surface = resolver fallback only).
WOOD_SETS = ['/Game/Materials_TreeBark/Textures/TreeBark_{0:02d}/T_TreeBark_{0:02d}'.format(i)
             for i in range(1, 10)]
ROCK_SETS = ['/Game/Rock_Collection_04/Meshes/Rock_{0:02d}/Textures/T_Rock_{0:02d}'.format(i)
             for i in range(1, 8)]
METAL_SETS = ['/Game/MetalMat/Textures/T_' + n for n in (
    'Galvanize', 'Gold', 'HammaredIron', 'Metal2', 'MetalCable',
    'MetalCorrosion', 'MetalCorrugated', 'MetalFloor', 'MetalGrid', 'Metal')]
NEUTRAL_BASE = '/Game/Rock_Collection_04/MasterMaterial/Textures/T_Empty_White.T_Empty_White'
NEUTRAL_NORMAL = '/Game/Rock_Collection_04/MasterMaterial/Textures/T_Empty_Normal.T_Empty_Normal'
NEUTRAL_ORM = '/Game/Rock_Collection_04/MasterMaterial/Textures/T_Empty_LinearWhite.T_Empty_LinearWhite'

# Twinmotion category pools (owner enrichment). MUST mirror MatVisPoolFolders in
# MaterialVisualResolver.cpp. Liquid/Other have no pool (M_Lake / master fallback).
TWINMOTION_CONTENT_DIR = r'C:/Users/Hasee/Desktop/projekt/Game/Game/Content/TwinmotionMaterials/Materials'
TWINMOTION_BASE = '/Game/TwinmotionMaterials/Materials'
MATVIS_POOL_FOLDERS = {
    'Metal': ('Metal',), 'Alloy': ('Metal',), 'MagicAlloy': ('Metal',),
    'Wood': ('Wood', 'Parquet'),
    'Rock': ('Stones', 'Concrete', 'Brick', 'Marble'),
    'Ore': ('Stones', 'Concrete', 'Brick', 'Marble'),
    'Soil': ('Ground',), 'Ice': ('Ground',),
    'Fiber': ('Fabric', 'Leather'), 'Cloth': ('Fabric', 'Leather'),
    'Crystal': ('Glass', 'Tiles'), 'Gem': ('Glass', 'Tiles'), 'Ceramic': ('Glass', 'Tiles'),
    'MagicOre': ('Emissive',),
    'Alchemical': ('Glass', 'Emissive'),
    'Food': ('Ground', 'Fabric'), 'Flora': ('Ground', 'Fabric'), 'Creature': ('Ground', 'Fabric'),
}
# Utility base instance, not a renderable surface (excluded in the resolver too).
MATVIS_POOL_EXCLUDE = {'MI_BaseContext'}

# Owner-added supplement packs (2026-11-24, verified in Content). MUST mirror the
# resolver's MatVisScanPack calls in MaterialVisualResolver.cpp: same package dir,
# same asset-name prefix, same category routing. They ADD to the Twinmotion pools
# (never replace). Wood uses the runtime Materials/ folder ONLY — Substance_Materials/
# holds duplicate substance-source instances of the same 26 surfaces. GrassMat
# instances carry the IM_ prefix, not MI_ (its MM_GrassMat master is excluded by
# the prefix). Rejected low-poly packs (Ultimate Rocks / Stylize Material V4) are
# deliberately absent.
MATVIS_EXTRA_PACKS = (
    (r'C:/Users/Hasee/Desktop/projekt/Game/Game/Content/Substance_Materials_Vol1_Wood/Materials',
     '/Game/Substance_Materials_Vol1_Wood/Materials', 'MI_', ('Wood',)),
    (r'C:/Users/Hasee/Desktop/projekt/Game/Game/Content/AdvancedRealisticGlass/Materials',
     '/Game/AdvancedRealisticGlass/Materials', 'MI_', ('Crystal', 'Gem', 'Ceramic')),
    (r'C:/Users/Hasee/Desktop/projekt/Game/Game/Content/GrassMat/Materials',
     '/Game/GrassMat/Materials', 'IM_', ('Soil',)),
)


def matvis_twinmotion_pools():
    """category -> sorted surface object paths, disk glob (offline-safe).

    Same set/order as the resolver's AssetRegistry scan: Twinmotion MI_* surfaces
    PLUS the owner-added supplement packs (MATVIS_EXTRA_PACKS), sorted by full
    object path (case-sensitive: Python str order == FString Compare
    ESearchCase::CaseSensitive for these ASCII paths), deduplicated. Missing
    folder -> empty contribution (graceful).
    """
    folder_assets = {}
    for folder in sorted({f for folders in MATVIS_POOL_FOLDERS.values() for f in folders}):
        paths = []
        pattern = os.path.join(TWINMOTION_CONTENT_DIR, folder, '**', 'MI_*.uasset')
        for fs_path in glob.glob(pattern, recursive=True):
            rel = os.path.splitext(os.path.relpath(fs_path, TWINMOTION_CONTENT_DIR))[0].replace('\\', '/')
            name = rel.rsplit('/', 1)[1]
            if '/Textures/' in rel + '/' or name in MATVIS_POOL_EXCLUDE:
                continue
            paths.append(TWINMOTION_BASE + '/' + rel + '.' + name)
        folder_assets[folder] = sorted(paths)
    pools = {}
    for category, folders in MATVIS_POOL_FOLDERS.items():
        pools[category] = sorted({p for f in folders for p in folder_assets.get(f, [])})
    # Supplement packs merge into the same pools, then re-sort + dedup by full
    # object path — identical to the resolver (sort AFTER merging Twinmotion +
    # packs), so hash(id) % len(pool) picks the SAME surface in both languages.
    for content_dir, base, prefix, categories in MATVIS_EXTRA_PACKS:
        paths = set()
        pattern = os.path.join(content_dir, '**', prefix + '*.uasset')
        for fs_path in glob.glob(pattern, recursive=True):
            rel = os.path.splitext(os.path.relpath(fs_path, content_dir))[0].replace('\\', '/')
            name = rel.rsplit('/', 1)[-1]  # [-1]: pack surfaces may sit flat (no subfolder)
            if name in MATVIS_POOL_EXCLUDE:
                continue
            paths.add(base + '/' + rel + '.' + name)
        for category in categories:
            pools[category] = sorted(set(pools.get(category, [])) | paths)
    return pools


def matvis_pick_surface(category, material_id, pools):
    """Deterministic hash(id) -> concrete Twinmotion surface (None if no pool)."""
    pool = pools.get(category) or []
    if not pool:
        return None
    return pool[matvis_hash(material_id) % len(pool)]


def matvis_surface_textures(surface_path):
    """Editor-side: read the chosen surface's ACTUAL texture overrides.

    Walks the surface's MaterialInstance parent chain (max 8 hops) collecting
    texture parameter values; classifies by the texture asset's own name suffix
    (_BC/_BCO/_Color -> BaseColorTexture, _N/_Normal -> NormalTexture). Returns a
    subset dict of UTexture objects; empty when nothing readable (caller then
    falls back to the pack texture sets / neutral master defaults). ORM is left
    neutral: Twinmotion ships separate _R/_M/_H maps, not a packed ORM.
    """
    import unreal
    result = {}
    try:
        mi = unreal.load_asset(surface_path)
    except Exception:
        return result
    for _hop in range(8):
        if mi is None:
            break
        try:
            values = mi.get_editor_property('texture_parameter_values')
        except Exception:
            values = []
        for entry in values or []:
            try:
                texture = entry.get_editor_property('parameter_value')
            except Exception:
                texture = None
            if not texture:
                continue
            name = str(texture.get_name()).upper()
            if name.endswith(('_BC', '_BCO', '_COLOR')) and 'BaseColorTexture' not in result:
                result['BaseColorTexture'] = texture
            elif name.endswith(('_N', '_NORMAL')) and 'NormalTexture' not in result:
                result['NormalTexture'] = texture
        if len(result) >= 2:
            break
        try:
            parent = mi.get_editor_property('parent')
        except Exception:
            parent = None
        if parent is None or isinstance(parent, unreal.Material):
            break
        mi = parent
    return result


def matvis_objpath(package_path):
    return package_path + '.' + package_path.rsplit('/', 1)[1]


def matvis_hash(text):
    """FNV-1a 32-bit: deterministic id -> variation seed (no runtime randomness)."""
    h = 0x811C9DC5
    for byte in text.encode('utf-8'):
        h ^= byte
        h = (h * 0x01000193) & 0xFFFFFFFF
    return h


def matvis_number(row, key):
    try:
        return float(row.get(key, '') or 0.0)
    except ValueError:
        return 0.0


def matvis_dominant_school(row):
    best, best_value = 'None', -1.0
    for slot in (1, 2):
        school = row.get('aff%d' % slot, '')
        value = matvis_number(row, 'aff%dv' % slot)
        if school and school != 'None' and value > best_value:
            best, best_value = school, value
    return best


def matvis_derive(row, id_category):
    """v1 derive from real fields (design §Derive). Returns master parameter values."""
    category = row.get('category', 'Other')
    phystype = row.get('phystype', '')
    h = matvis_hash(row['id'])
    r0 = (h & 0xFFFF) / 65535.0
    r1 = ((h >> 16) & 0xFFFF) / 65535.0
    r2 = ((matvis_hash(row['id'] + '#uv') >> 8) & 0xFFFF) / 65535.0

    # BaseColor: category palette + hash -> HSV jitter.
    base_h, base_s, base_v = CATEGORY_PALETTE.get(category, CATEGORY_PALETTE['Other'])
    tint = list(colorsys.hsv_to_rgb((base_h + (r0 - 0.5) * 0.06) % 1.0,
                                    min(1.0, base_s * (0.85 + 0.3 * r1)),
                                    min(1.0, base_v * (0.85 + 0.3 * r2))))
    # Ores tint by Gangue (its category palette); MagicOre/MagicAlloy by school.
    school = matvis_dominant_school(row)
    school_color = SCHOOL_COLORS.get(school, (0.5, 0.5, 0.5))
    gangue_category = id_category.get(row.get('gangue', ''))
    if category == 'Ore' and gangue_category in CATEGORY_PALETTE:
        gh, gs, gv = CATEGORY_PALETTE[gangue_category]
        gangue_rgb = colorsys.hsv_to_rgb(gh, gs, gv)
        tint = [0.5 * tint[i] + 0.5 * gangue_rgb[i] for i in range(3)]
    if category in ('MagicOre', 'MagicAlloy'):
        tint = [0.5 * tint[i] + 0.5 * school_color[i] for i in range(3)]

    # Metallic: PhysicalType==Metal or Metal/Alloy/MagicAlloy category; fallback
    # ElectricalConductivity (CSV elec is a relative scale: Copper=100, Iron=17).
    if phystype == 'Metal' or category in ('Metal', 'Alloy', 'MagicAlloy'):
        metallic = 1.0
    else:
        metallic = max(0.0, min(1.0, matvis_number(row, 'elec') / 100.0))

    # Roughness = 0.35 + Porosity*0.6 (clamp); Crystal/Gem ~0.1 (design).
    if category in ('Crystal', 'Gem'):
        roughness = 0.10
    elif category == 'Liquid':
        roughness = 0.05
    elif category == 'Ceramic':
        roughness = 0.30
    elif category == 'Alchemical':
        roughness = 0.15
    else:
        roughness = max(0.05, min(0.95, 0.35 + matvis_number(row, 'porosity') * 0.6))
    roughness = max(0.02, min(1.0, roughness + (r1 - 0.5) * 0.06))

    # Emissive: base 0; MagicOre/MagicAlloy weak school glow x MagicalConductivity;
    # Alchemical glass glow. Runtime incandescence drives EmissiveStrength via MID.
    emissive_color, emissive_strength = (0.0, 0.0, 0.0), 0.0
    if category in ('MagicOre', 'MagicAlloy'):
        emissive_color = school_color
        emissive_strength = min(matvis_number(row, 'magic_cond'), 2.0) * 0.5
    elif category == 'Alchemical':
        emissive_color = tuple(tint)
        emissive_strength = 0.25 + 0.25 * r0

    uv_base = {'Soil': 1.5, 'Fiber': 2.0, 'Cloth': 2.0, 'Rock': 1.2, 'Ore': 1.2}.get(category, 1.0)
    glass = category in GLASS_CATEGORIES
    opacity = {'Liquid': 0.55, 'Crystal': 0.45, 'Gem': 0.50,
               'Ceramic': 0.90, 'Alchemical': 0.65}.get(category, 1.0)
    if category != 'Ceramic':
        opacity = max(0.1, min(1.0, opacity + (r1 - 0.5) * 0.15))

    # Pack texture sets (hash picks) — fallback only; the editor pass prefers the
    # chosen Twinmotion surface's textures. Glass/organics keep master defaults.
    textures = {}
    if category == 'Wood':
        stem = WOOD_SETS[h % len(WOOD_SETS)]
        textures = {'BaseColorTexture': matvis_objpath(stem + '_basecolor'),
                    'NormalTexture': matvis_objpath(stem + '_normal'),
                    'ORMTexture': matvis_objpath(stem + '_ORMH')}
    elif category in ('Rock', 'Ore', 'MagicOre'):
        stem = ROCK_SETS[h % len(ROCK_SETS)]
        textures = {'BaseColorTexture': matvis_objpath(stem + '_A'),
                    'NormalTexture': matvis_objpath(stem + '_N'),
                    'ORMTexture': matvis_objpath(stem + '_ORM')}
    elif category in ('Metal', 'Alloy', 'MagicAlloy'):
        stem = METAL_SETS[h % len(METAL_SETS)]
        textures = {'BaseColorTexture': matvis_objpath(stem + '_Base_Color'),
                    'NormalTexture': matvis_objpath(stem + '_Normal')}

    return {'tint': tuple(tint), 'metallic': metallic, 'roughness': roughness,
            'uv_scale': uv_base * (0.85 + 0.3 * r2),
            'normal_strength': 0.35 if glass else 0.8 + 0.4 * r0,
            'emissive_color': emissive_color, 'emissive_strength': emissive_strength,
            'opacity': opacity, 'textures': textures}


def matvis_author_masters():
    """Feature 11: masters are authored in C++ (owner decision 2026-11-24 —
    Python Material.Expressions is protected/blocked). Delegates to
    UMaterialVisualAuthor::AuthorMasters (Materials/MaterialVisualAuthor.cpp,
    WITH_EDITOR): M_ST_Master opaque / M_ST_Glass translucent, full Tint contract,
    compile + save, idempotent. Orchestration stays Python, authoring is C++.
    Returns {'opaque': UMaterial, 'glass': UMaterial}.
    """
    import unreal
    if not unreal.MaterialVisualAuthor.author_masters():
        raise RuntimeError('C++ AuthorMasters failed (see editor log)')
    return {'opaque': unreal.load_asset(VISUAL_BASE + '/M_ST_Master'),
            'glass': unreal.load_asset(VISUAL_BASE + '/M_ST_Glass')}


def matvis_dry_run(rows):
    """Offline plan for the visual pass: disk glob, no unreal import, no writes.

    Also verifies the Twinmotion enrichment: every row with a category pool must
    hash-pick a concrete surface (0 bad), and reports per-category surface variety.
    """
    disk = set()
    if os.path.isdir(VISUAL_CONTENT_DIR):
        for fs_path in glob.glob(os.path.join(VISUAL_CONTENT_DIR, 'MI_ST_*.uasset')):
            disk.add(os.path.splitext(os.path.basename(fs_path))[0])
    pools = matvis_twinmotion_pools()
    creates = updates = 0
    per_category = {}
    used_surfaces = {}
    no_pool = []
    for row in rows:
        if 'MI_ST_' + row['id'] in disk:
            updates += 1
        else:
            creates += 1
        category = row.get('category', 'Other')
        per_category[category] = per_category.get(category, 0) + 1
        surface = matvis_pick_surface(category, row['id'], pools)
        if surface:
            used_surfaces.setdefault(category, set()).add(surface)
        elif category not in ('Liquid', 'Other'):
            no_pool.append(row['id'])
    print('VISUAL DRY-RUN (no writes, no editor):')
    print('  masters: M_ST_Master (opaque) + M_ST_Glass (translucent) -> ' + VISUAL_BASE)
    print('  create: %d  update: %d' % (creates, updates))
    for category in sorted(per_category):
        pool_size = len(pools.get(category, []))
        distinct = len(used_surfaces.get(category, set()))
        print('  %s: %d (%s) pool=%d distinct=%d' % (
            category, per_category[category],
            'glass' if category in GLASS_CATEGORIES else 'opaque', pool_size, distinct))
    print('  rows without a pool surface (Liquid/Other expected): %d' % len(no_pool))
    if no_pool:
        print('  BAD IDS: ' + ', '.join(no_pool[:20]))
        print('MATVIS_DRY_RUN_BAD')
        return 1
    print('MATVIS_DRY_RUN_OK')
    return 0


def matvis_run_visuals(rows):
    """Second pass delegates to C++ UMaterialVisualAuthor::GenerateVisuals
    (owner decision 2026-11-24: Python Material.Expressions is protected/blocked;
    authoring lives in Materials/MaterialVisualAuthor.cpp, WITH_EDITOR). The C++
    pass reads the UMaterialData assets directly (4402), derives per-profile
    params (mirror of matvis_derive below, kept as the offline reference), picks
    surface textures from the SAME resolver pools (FNV-1a parity), parents by
    category, skips existing MI_ST_<Id> with the correct parent (idempotent), and
    writes docs/data/materials-visual-report.json. `rows` is kept for CLI parity;
    the offline --visuals-dry-run plan still uses the Python pool logic."""
    import unreal
    processed = unreal.MaterialVisualAuthor.generate_visuals()
    if processed < 0:
        raise RuntimeError('C++ GenerateVisuals failed (see editor log / materials-visual-report.json)')
    print('MATERIAL_VISUALS_PROCESSED=' + str(processed))
    return 0


def main():
    parser = argparse.ArgumentParser(description='Seed MaterialData assets from materials.csv')
    parser.add_argument('--dry-run', action='store_true',
                        help='print the plan offline; no unreal import, no writes')
    parser.add_argument('--apply-renames', action='store_true',
                        help='editor-side: execute unambiguous map renames before indexing')
    parser.add_argument('--map', default=MAP, help='path to asset_name_reconciliation.csv')
    parser.add_argument('--visuals', action='store_true',
                        help='editor-side: feature 11 second pass, MI_ST_<Id> per row')
    parser.add_argument('--author-masters', action='store_true',
                        help='editor-side: create M_ST_Master/M_ST_Glass if absent')
    parser.add_argument('--visuals-dry-run', action='store_true',
                        help='offline plan for the visual pass; no unreal import, no writes')
    args = parser.parse_args()

    rows = load_rows()
    if args.visuals_dry_run:
        return matvis_dry_run(rows)
    if args.author_masters or args.visuals:
        # Visual pass never touches MaterialData assets/schema (v1).
        if args.author_masters:
            matvis_author_masters()
        if args.visuals:
            return matvis_run_visuals(rows)
        return 0
    entries = load_map(args.map)
    if args.dry_run:
        return dry_run(rows, entries)
    return run_editor(rows, entries, args.apply_renames)


if __name__ == '__main__':
    raise SystemExit(main())
