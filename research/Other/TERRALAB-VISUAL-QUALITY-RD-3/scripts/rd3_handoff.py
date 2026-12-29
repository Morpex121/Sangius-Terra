# TERRALAB-VISUAL-QUALITY-RD-3: handoff bundle generator (plain Python + PIL).
# Reads assets/rd3_meta.json, assets/blend_inventory.json, renders/, textures/ and writes:
#   ASSET-HANDOFF.json, ASSET-HANDOFF.md, assets/sha256_manifest.json
import os, json, hashlib, datetime
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)

def sha256(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for chunk in iter(lambda: f.read(1 << 20), b''):
            h.update(chunk)
    return h.hexdigest()

def rel(path):
    return os.path.relpath(path, ROOT).replace('\\', '/')

def png_info(path):
    with Image.open(path) as im:
        return {'width': im.size[0], 'height': im.size[1], 'mode': im.mode}

SRC_PINS = [
    {'name': 'RD-3 base (MT1)', 'commit': 'd566ab27', 'full': 'd566ab270f572a63f4d8abeec65cbb52c6c6c0ac', 'branch': 'terralab/visual-material-trial-1'},
    {'name': 'RD-2', 'commit': 'e461ea12', 'desc': 'TERRALAB-BLENDER-RD-2'},
    {'name': 'TREE-1B', 'commit': 'd33a5cdd', 'desc': 'terralab/visual-tree-1b'},
]
SHOTS = [
    {'id': '01_wide', 'desc': 'wide establishing', 'cam': [5.0, -11.4, 3.7], 'target': [0.0, 1.5, 2.65], 'lens_mm': 30, 'light': 'neutral'},
    {'id': '02_eye_level', 'desc': 'eye-level', 'cam': [0.15, -8.7, 1.68], 'target': [-0.1, 1.3, 2.25], 'lens_mm': 27, 'light': 'neutral'},
    {'id': '03_acacia_close', 'desc': 'acacia close (distinct species A)', 'cam': [2.05, -4.15, 2.10], 'target': [-3.15, 2.35, 2.35], 'lens_mm': 31, 'light': 'neutral'},
    {'id': '04_alder_close', 'desc': 'alder close (distinct species B)', 'cam': [0.05, -6.55, 2.95], 'target': [3.35, 2.75, 3.55], 'lens_mm': 28, 'light': 'neutral'},
    {'id': '05_grass_soil_close', 'desc': 'grass / soil / path close', 'cam': [-1.15, -5.15, 0.70], 'target': [-0.55, -2.35, 0.24], 'lens_mm': 40, 'light': 'neutral'},
    {'id': '06_metals_close', 'desc': 'metals close (Cu/Fe/Steel/Al)', 'cam': [1.35, -4.05, 1.48], 'target': [2.55, -1.55, 0.30], 'lens_mm': 58, 'light': 'neutral'},
]
EXTRA_SHOTS = [
    {'id': '07_metals_states_preview', 'desc': 'PREVIEW_ONLY clean vs oxidized copper (Iron/MildSteel/Al hidden)', 'light': 'neutral', 'variants': ['B', 'C'], 'preview_only': True},
    {'id': 'hero', 'desc': 'hero golden-hour composition (separate warm rig; not equal-exposure comparison)', 'light': 'hero', 'variants': ['B', 'C']},
]

def main():
    meta = json.load(open(os.path.join(ROOT, 'assets', 'rd3_meta.json'), encoding='utf-8'))
    inv = json.load(open(os.path.join(ROOT, 'assets', 'blend_inventory.json'), encoding='utf-8'))
    # textures
    tex_dir = os.path.join(ROOT, 'textures')
    textures = []
    for fn in sorted(os.listdir(tex_dir)):
        if not fn.lower().endswith('.png'):
            continue
        p = os.path.join(tex_dir, fn)
        info = png_info(p)
        textures.append({'file': 'textures/' + fn, 'bytes': os.path.getsize(p), **info, 'sha256': sha256(p)})
    # renders
    renders = []
    for q in ('A', 'B', 'C'):
        d = os.path.join(ROOT, 'renders', q)
        for fn in sorted(os.listdir(d)):
            if fn.lower().endswith('.png'):
                p = os.path.join(d, fn)
                renders.append({'file': rel(p), 'variant': q, 'shot': fn[:-4], 'bytes': os.path.getsize(p), **png_info(p), 'sha256': sha256(p),
                                'label': 'BLENDER_RENDER | Cycles GPU OptiX | neutral lighting | 1920x1080'})
    for q in ('B', 'C'):
        p = os.path.join(ROOT, 'renders', 'hero', 'hero_%s.png' % q)
        renders.append({'file': rel(p), 'variant': q, 'shot': 'hero', 'bytes': os.path.getsize(p), **png_info(p), 'sha256': sha256(p),
                        'label': 'BLENDER_RENDER | Cycles GPU OptiX | hero golden-hour lighting | 1920x1080'})
    # blend files + roles
    blends = []
    for q in ('A', 'B', 'C'):
        p = os.path.join(ROOT, 'assets', 'RD3_scene_%s.blend' % q)
        blends.append({'variant': q, 'file': rel(p), 'bytes': os.path.getsize(p), 'sha256': sha256(p),
                       'compressed_save': True, 'images_relative': inv['variants'][q]['all_images_relative'],
                       'images_exist': inv['variants'][q]['all_images_exist']})
    # extra deliverables
    extras = []
    for relp in ('renders/contact_sheet_ABC.png', 'renders/contact_sheet_hero_states.png',
                 'renders/final_A.log', 'renders/final_B.log', 'renders/final_C.log'):
        p = os.path.join(ROOT, relp)
        if os.path.exists(p):
            d = {'file': relp, 'bytes': os.path.getsize(p), 'sha256': sha256(p)}
            if relp.endswith('.png'):
                d.update(png_info(p))
            extras.append(d)
    zip_p = os.path.join(ROOT, 'RD3_preview.zip')
    zip_info = None
    if os.path.exists(zip_p):
        zip_info = {'file': 'RD3_preview.zip', 'bytes': os.path.getsize(zip_p), 'sha256': sha256(zip_p),
                    'git_ignored': True, 'note': 'phone-friendly JPEG ZIP; *.zip is ignored by .gitignore, local artifact only'}
    scripts = []
    for fn in sorted(os.listdir(HERE)):
        if fn.startswith('rd3_') and fn.endswith('.py'):
            p = os.path.join(HERE, fn)
            scripts.append({'file': rel(p), 'bytes': os.path.getsize(p), 'sha256': sha256(p)})

    variant_summary = {}
    for q in ('A', 'B', 'C'):
        m = meta.get(q, {})
        iv = inv['variants'][q]
        variant_summary[q] = {
            'blend': 'assets/RD3_scene_%s.blend' % q,
            'description': {'A': 'MT1-style baseline reconstruction', 'B': 'moderate modern stylization', 'C': 'quality-first'}[q],
            'trees': m.get('trees'), 'grass': m.get('grass'), 'rocks': m.get('rocks'), 'pebbles': m.get('pebbles'),
            'rd2_appended_readonly': m.get('rd2'),
            'scene_total_verts': iv['total_verts'], 'scene_total_tris': iv['total_tris'],
            'mesh_objects': iv['mesh_objects'], 'materials_blender': [x['name'] for x in iv['materials']],
            'material_count': iv['material_count'], 'images_used': [i['name'] for i in iv['images']],
            'collections': iv['collections'],
            'render_settings': iv['render'],
            'camera_saved_at': iv['camera'], 'lights': iv['lights'],
        }

    doc = {
        'gate': 'TERRALAB-VISUAL-QUALITY-RD-3',
        'date': '2026-12-16',
        'branch': 'terralab/visual-quality-rd-3',
        'worktree': 'C:/Users/Hasee/Desktop/projekt/Game-Tree1B',
        'base_pin': SRC_PINS[0],
        'source_pins': SRC_PINS,
        'units': 'metres',
        'scale': 1.0,
        'blender_version': inv.get('blender_version'),
        'render_engine': 'CYCLES GPU OptiX (RTX 3060 Laptop), 40 spp + OIDN denoise, AgX Medium High Contrast, 1920x1080 PNG',
        'ownership': {
            'owner_assets_modified': False,
            'owner_material_sources_verified_via': 'MT1 material_ue_dump.json (20 owner assets, real UE headless dump)',
            'rd3_materials_are_copy_preview_overrides': True,
            'preview_only_materials': ['RD3_Cu_Oxidized_PREVIEW', 'RD3_A_CuOx'],
            'no_ue_project_changes': True,
            'no_physics_materialid_lod_spf_sar_wms_changes': True,
        },
        'statuses': {
            'BLENDER_RD': 'PASS (self-review; owner art review pending)',
            'OWNER_MATERIAL_SOURCE_VERIFICATION': 'PASS (reference to MT1 real UE dump; not re-dumped in RD-3)',
            'UE_PREVIEW': 'NOT RUN (Blender-only render; NOT UE RHI)',
            'REAL_RHI_PERF': 'NOT RUN (no UE scene/session; no FPS or GPU timestamps)',
            'PHYSICAL_CONTRACT_REGRESSION': 'NOT APPLICABLE (no UE code/physics/MaterialId/asset changes)',
            'HANDOFF': 'READY',
            'OWNER_ART_REVIEW': 'PENDING',
        },
        'mt1_defects_acknowledged': [
            'M_ST_Master is texture-free (texture_names=[]); BaseColorTexture/NormalTexture/ORMTexture slots are inert on MI_ST_*',
            'Iron/MildSteel/Aluminium share M_ST_Master and read near-identical (Metallic=1, Roughness 0.349-0.376, similar tints)',
            'Both tree species use the single shared MI_ST_Leafcrown / M_ST_GroveCanopy material',
            'MI_ST_Loam uses grass-like M_ST_GroveMeadow and renders visually grass-like',
            'MI_ST_Alder uses flat M_ST_Master instead of a dedicated bark material',
            'Only MI_ST_Copper is specialized on M_ST_GroveMineral (CutSurface/Damage/Oxidation preview params)',
        ],
        'variant_summary': variant_summary,
        'shots': {'neutral_abc': SHOTS, 'extra': EXTRA_SHOTS},
        'textures': textures,
        'renders': renders,
        'blends': blends,
        'deliverables_extra': extras,
        'scripts': scripts,
        'phone_zip': zip_info,
        'important_notes': [
            'All images are BLENDER_RENDER approximations, not Unreal Engine RHI frames.',
            'A is an intentionally crude reconstruction of MT1 limitations in a matched scene layout; it is not a UE capture.',
            'B/C textures and PBR overrides are original R&D preview materials; no UE material asset was changed.',
            'Oxidized copper is a PREVIEW_ONLY experimental override, not a simulation result.',
            'RD2_Fern_Sword and RD2_Broadleaf_Hosta are appended read-only from TERRALAB-BLENDER-RD-2/assets/RD2_assets.blend and keep their flat RD-2 Principled materials.',
            'C is heavier than B (e.g. 2600 vs 1550 grass clumps, 1680+4587 vs 491+977 leaf cards); geometry is not optimized for runtime budgets.',
            'No fog, DOF, bloom or compositing used to hide defects; neutral A/B/C frames share identical cameras, light rig and exposure.',
        ],
    }
    with open(os.path.join(ROOT, 'ASSET-HANDOFF.json'), 'w', encoding='utf-8') as f:
        json.dump(doc, f, ensure_ascii=False, indent=2)

    # markdown
    L = []
    L.append('# TERRALAB-VISUAL-QUALITY-RD-3 — ASSET HANDOFF')
    L.append('')
    L.append('Blender visual R&D showcase (forest glade + metals); **visual-only experimental preview**, not UE assets. All renders are **BLENDER_RENDER** (Cycles GPU OptiX, 1920×1080), not UE RHI frames.')
    L.append('')
    L.append('| Field | Value |')
    L.append('|---|---|')
    L.append('| Gate | TERRALAB-VISUAL-QUALITY-RD-3 (2026-12-16) |')
    L.append('| Branch / worktree | `terralab/visual-quality-rd-3` / `Game-Tree1B` |')
    L.append('| Base pin | `d566ab27` (MT1); parent RD-2 `e461ea12`; TREE-1B `d33a5cdd` |')
    L.append('| Units / scale | metres, 1.0 |')
    L.append('| Blender | %s |' % inv.get('blender_version'))
    L.append('| Render | Cycles GPU OptiX (RTX 3060 Laptop), 40 spp + OIDN, AgX Medium High Contrast, 1920×1080 PNG |')
    L.append('| Statuses | BLENDER R&D PASS; UE PREVIEW NOT RUN; REAL RHI PERF NOT RUN; PHYSICAL CONTRACT REGRESSION NOT APPLICABLE; HANDOFF READY; OWNER ART REVIEW PENDING |')
    L.append('| Ownership | no owner assets / UE code / MaterialId / physics changed; all `RD3_*` materials are Blender copy/preview overrides |')
    L.append('')
    L.append('## Variants')
    L.append('')
    L.append('| Variant | Blend | Description | Acacia cards / Alder cards | Grass clumps | Rocks / pebbles | Scene verts / tris | Materials / images |')
    L.append('|---|---|---|---:|---:|---:|---:|---:|')
    for q in ('A', 'B', 'C'):
        v = variant_summary[q]
        tr = v['trees'] or {}
        ac = tr.get('acacia', {}).get('cards', 0); al = tr.get('alder', {}).get('cards', 0)
        L.append('| %s | %s | %s | %d / %d | %d | %d / %d | %d / %d | %d / %d |' % (
            q, v['blend'], v['description'], ac, al, v['grass']['clumps'], v['rocks'], v['pebbles'],
            v['scene_total_verts'], v['scene_total_tris'], v['material_count'], len(v['images_used'])))
    L.append('')
    L.append('`RD3_Fern_Sword`/`RD2_Fern_Sword` and `RD2_Broadleaf_Hosta` are appended read-only from `TERRALAB-BLENDER-RD-2/assets/RD2_assets.blend` and keep the RD-2 flat materials.')
    L.append('')
    L.append('## Material summary (preview overrides)')
    L.append('')
    L.append('See `MATERIALS.md` for the complete A/B/C table, MT1 defect acknowledgement, texture list and lighting rig. Highlights:')
    L.append('- Bark: `RD3_BarkAcacia_*` / `RD3_BarkAlder_*` use generated basecolor/normal/rough textures + moss-at-base blend.')
    L.append('- Leaves: separate `leaf_acacia_atlas.png` / `leaf_alder_atlas.png` alpha-cutout cards with per-card `LeafTint`; shared flat `RD3_A_Leaf` only in baseline A.')
    L.append('- Ground/rocks: soil/moss/blob masks (`GroundMask`, `MossMask`) over generated maps; A ground is flat green-grey.')
    L.append('- Metals: beveled trapezoid ingots Copper / Iron / MildSteel / Aluminium with distinct PBR preview materials; `RD3_Cu_Oxidized_PREVIEW` is PREVIEW_ONLY.')
    L.append('')
    L.append('## Shots / renders (22 PNG, 1920×1080)')
    L.append('')
    L.append('| Variant | Neutral A/B/C shots | Extra |')
    L.append('|---|---|---|')
    L.append('| A | 01_wide, 02_eye_level, 03_acacia_close, 04_alder_close, 05_grass_soil_close, 06_metals_close | — |')
    L.append('| B | same 6 shots (identical cameras / light rig / exposure) | 07_metals_states_preview, hero_B |')
    L.append('| C | same 6 shots (identical cameras / light rig / exposure) | 07_metals_states_preview, hero_C |')
    L.append('')
    L.append('Contact sheets: `renders/contact_sheet_ABC.png` (equal-camera A/B/C grid), `renders/contact_sheet_hero_states.png` (hero + PREVIEW_ONLY states).')
    L.append('')
    L.append('## Deliverables')
    L.append('')
    for b in blends:
        L.append('- `%s` (%.2f MB, sha256 `%s`)' % (b['file'], b['bytes'] / 1048576.0, b['sha256'][:16]))
    for e in extras:
        L.append('- `%s` (%d bytes, sha256 `%s`)' % (e['file'], e['bytes'], e['sha256'][:16]))
    L.append('- `textures/*.png` — %d generated textures' % len(textures))
    L.append('- `renders/{A,B,C}/*.png`, `renders/hero/hero_{B,C}.png` — %d renders' % len(renders))
    L.append('- `scripts/rd3_*.py` — reproducible generators (%d scripts)' % len(scripts))
    L.append('- `REPORT.md`, `MATERIALS.md`, `SOURCES.md`, `ASSET-HANDOFF.md`, `ASSET-HANDOFF.json`, `assets/sha256_manifest.json`, `validate_rd3.log`')
    if zip_info:
        L.append('- `RD3_preview.zip` — phone-friendly JPEG ZIP; ignored by `.gitignore`, local artifact only (not in Git). SHA-256 and size are recorded in `ASSET-HANDOFF.json` (this markdown is also bundled inside the ZIP).')
    L.append('')
    L.append('## Important notes')
    L.append('')
    for n in doc['important_notes']:
        L.append('- ' + n)
    L.append('')
    with open(os.path.join(ROOT, 'ASSET-HANDOFF.md'), 'w', encoding='utf-8') as f:
        f.write('\n'.join(L))

    manifest = {
        'gate': 'TERRALAB-VISUAL-QUALITY-RD-3', 'date': '2026-12-16',
        'files': {**{t['file']: t['sha256'] for t in textures},
                  **{r['file']: r['sha256'] for r in renders},
                  **{b['file']: b['sha256'] for b in blends},
                  **{e['file']: e['sha256'] for e in extras},
                  **{s['file']: s['sha256'] for s in scripts},
                  **{fn: sha256(os.path.join(ROOT, fn)) for fn in ('REPORT.md', 'ASSET-HANDOFF.md', 'ASSET-HANDOFF.json', 'MATERIALS.md', 'SOURCES.md') if os.path.exists(os.path.join(ROOT, fn))}},
    }
    if zip_info:
        manifest['files']['RD3_preview.zip'] = zip_info['sha256']
    with open(os.path.join(ROOT, 'assets', 'sha256_manifest.json'), 'w', encoding='utf-8') as f:
        json.dump(manifest, f, ensure_ascii=False, indent=2)
    print('HANDOFF_OK textures=%d renders=%d blends=%d scripts=%d zip=%s' % (len(textures), len(renders), len(blends), len(scripts), bool(zip_info)))

if __name__ == '__main__':
    main()
