# Gate A reimport: apply materials.csv (origin fill + continent normalization) to
# the real UMaterialData assets so ReimportNoFieldLoss (ImportFromRow idempotence)
# is green. Run headless: UnrealEditor-Cmd <proj> -ExecutePythonScript=<this file>.
import csv
import os
import unreal

proj = unreal.Paths.project_dir()
csv_path = os.path.join(proj, "docs", "data", "materials.csv")
with open(csv_path, encoding="utf-8-sig", newline="") as fh:
    reader = csv.DictReader(fh)
    cols = reader.fieldnames
    rows = list(reader)

# Mirror ReimportNoFieldLossTest LoadMaterialRows legacy repair: a stray flag in
# column 16 (with numeric column 17) belongs in the flags column 19. Without it
# the reimport would drop corrosive/toxic and break ImportFromRow idempotence.
FLAG_NAMES = {"inert", "corrosive", "edible", "toxic", "dust", "paramagnetic"}
c16, c17, c19 = cols[16], cols[17], cols[19]
for row in rows:
    v16 = (row.get(c16) or "").strip()
    v17 = (row.get(c17) or "").strip()
    try:
        float(v17)
        numeric = True
    except ValueError:
        numeric = False
    if v16.lower() in FLAG_NAMES and numeric:
        kept = [k for k in (row.get(c19) or "").split("|") if k]
        if v16 not in kept:
            kept.append(v16)
        row[c19] = "|".join(kept)
        row[c16] = ""

eal = unreal.EditorAssetLibrary
base = "/Game/SangiusTerra/Data/Materials"
paths = eal.list_assets(base, recursive=True, include_folder=False)
by_name = {}
for p in paths:
    by_name[os.path.basename(p).split(".")[0]] = p

updated = 0
missing = 0
for row in rows:
    mid = row.get("id", "")
    p = by_name.get(mid)
    if not p:
        missing += 1
        continue
    asset = eal.load_asset(p)
    if asset is None:
        missing += 1
        continue
    clean = {k: (v if v is not None else "") for k, v in row.items()}
    if unreal.MaterialData.import_from_row(asset, clean):
        eal.save_asset(p, only_if_is_dirty=False)
        updated += 1

unreal.log("REIMPORT_MATERIALS updated=%d missing=%d total=%d" % (updated, missing, len(rows)))

# Durable material-refresh: propagate any material/MI change to landscape and
# primitives so renders never stay stale/black after a reimport (LOG-48).
try:
    world = unreal.EditorLevelLibrary.get_editor_world()
    mi = unreal.EditorAssetLibrary.load_asset(
        "/Game/Advanced_Auto_Material/Landscape_Material_Instances/MI_Adv_MM_Landscape_28_Island_MultiGrass")
    if world and mi:
        unreal.LandscapeAuthorHelper.refresh_material_instances(world, mi)
        unreal.log("REIMPORT_MATERIALS refreshed landscape material instances")
except Exception as e:  # noqa: BLE001 - refresh is best-effort, reimport already saved
    unreal.log("REIMPORT_MATERIALS refresh skipped: %s" % e)