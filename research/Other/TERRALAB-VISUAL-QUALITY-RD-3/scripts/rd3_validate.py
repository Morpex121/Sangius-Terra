# TERRALAB-VISUAL-QUALITY-RD-3: artifact validation (plain Python + PIL).
# Writes validate_rd3.log and exits 0 on PASS, 1 on any failure.
import os, sys, json, hashlib, zipfile
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
LOGS = []
FAILS = []

def log(ok, msg):
    line = ('PASS  ' if ok else 'FAIL  ') + msg
    LOGS.append(line)
    if not ok:
        FAILS.append(msg)
    print(line)

def sha256(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for chunk in iter(lambda: f.read(1 << 20), b''):
            h.update(chunk)
    return h.hexdigest()

def png_size(p):
    with Image.open(p) as im:
        return im.size, im.format

def main():
    # 1. top-level docs
    for fn in ('REPORT.md', 'ASSET-HANDOFF.md', 'ASSET-HANDOFF.json', 'MATERIALS.md', 'SOURCES.md', 'RD3_preview.zip'):
        p = os.path.join(ROOT, fn)
        log(os.path.exists(p) and os.path.getsize(p) > 0, 'doc/artifact exists and non-empty: ' + fn)

    # 2. textures
    expected_tex = sorted(['bark_acacia_basecolor.png', 'bark_acacia_normal.png', 'bark_acacia_rough.png',
        'bark_alder_basecolor.png', 'bark_alder_normal.png', 'bark_alder_rough.png',
        'leaf_acacia_atlas.png', 'leaf_alder_atlas.png',
        'ground_soil_basecolor.png', 'ground_soil_normal.png', 'ground_moss_basecolor.png', 'ground_moss_normal.png',
        'rock_basecolor.png', 'rock_normal.png',
        'metal_brushed_normal.png', 'metal_brushed_rough.png', 'metal_cast_normal.png',
        'metal_hammered_normal.png', 'metal_grain_rough.png', 'copper_patina_mask.png',
        'sky_neutral_equirect.png', 'sky_hero_equirect.png'])
    tex_dir = os.path.join(ROOT, 'textures')
    actual_tex = sorted(f for f in os.listdir(tex_dir) if f.lower().endswith('.png'))
    log(actual_tex == expected_tex, 'texture set == 22 expected original maps (actual %d)' % len(actual_tex))
    tex_sizes_ok = True
    for fn in expected_tex:
        p = os.path.join(tex_dir, fn)
        try:
            sz, fmt = png_size(p)
        except Exception as ex:
            tex_sizes_ok = False; log(False, 'texture readable %s: %s' % (fn, ex)); continue
        if fn.startswith('sky_'):
            need = (2048, 1024)
        elif fn.startswith('metal_') or fn == 'copper_patina_mask.png':
            need = (512, 512)
        else:
            need = (1024, 1024)
        if tuple(sz) != need or fmt != 'PNG':
            tex_sizes_ok = False
            log(False, 'texture %s size/format %s/%s expected %s/PNG' % (fn, sz, fmt, need))
    log(tex_sizes_ok, 'all 22 textures have expected dimensions (2048x1024 sky, 1024x1024 surface maps, 512x512 metal/patina maps) and PNG format')

    # 3. renders
    expected_shots = ['01_wide', '02_eye_level', '03_acacia_close', '04_alder_close', '05_grass_soil_close', '06_metals_close']
    renders = [('A', s, os.path.join(ROOT, 'renders', 'A', s + '.png')) for s in expected_shots]
    renders += [('B', s, os.path.join(ROOT, 'renders', 'B', s + '.png')) for s in expected_shots + ['07_metals_states_preview']]
    renders += [('C', s, os.path.join(ROOT, 'renders', 'C', s + '.png')) for s in expected_shots + ['07_metals_states_preview']]
    renders += [('B', 'hero', os.path.join(ROOT, 'renders', 'hero', 'hero_B.png')),
                ('C', 'hero', os.path.join(ROOT, 'renders', 'hero', 'hero_C.png'))]
    all_ok = True
    for q, s, p in renders:
        if not os.path.exists(p):
            all_ok = False; log(False, 'render missing: %s/%s' % (q, s)); continue
        sz, fmt = png_size(p)
        if tuple(sz) != (1920, 1080) or fmt != 'PNG':
            all_ok = False; log(False, 'render %s/%s wrong size/format %s/%s' % (q, s, sz, fmt))
    log(all_ok, 'all 22 final renders exist as 1920x1080 PNG (A=6, B=8, C=8, hero B/C included in B/C counts)')
    # exact counts on disk
    disk_png = []
    for d in ('A', 'B', 'C', 'hero'):
        dd = os.path.join(ROOT, 'renders', d)
        for fn in sorted(os.listdir(dd)):
            if fn.lower().endswith('.png'):
                disk_png.append('%s/%s' % (d, fn))
    log(len(disk_png) == 22, 'renders directory contains exactly 22 PNG frames (found %d)' % len(disk_png))
    # state preview hides other ingots? evidenced by scene script + inventory hidden preview object
    # contact sheets
    for fn, need in (('contact_sheet_ABC.png', (1920, 2532)), ('contact_sheet_hero_states.png', (1848, 1270))):
        p = os.path.join(ROOT, 'renders', fn)
        ok = os.path.exists(p) and tuple(png_size(p)[0]) == need
        log(ok, 'contact sheet exists with expected dims: %s %s' % (fn, need))

    # 4. blends / inventory
    inv_p = os.path.join(ROOT, 'assets', 'blend_inventory.json')
    inv = json.load(open(inv_p, encoding='utf-8'))
    meta = json.load(open(os.path.join(ROOT, 'assets', 'rd3_meta.json'), encoding='utf-8'))
    cams = []
    for q in ('A', 'B', 'C'):
        v = inv['variants'][q]
        log(v['all_images_relative'] is True, '%s blend image paths are relative (//../textures/...)' % q)
        log(v['all_images_exist'] is True, '%s blend all referenced images resolve to existing files' % q)
        log(v['image_count'] >= (1 if q == 'A' else 20), '%s blend image count %d' % (q, v['image_count']))
        r = v['render']
        log(r['engine'] == 'CYCLES' and r['device'] == 'GPU' and r['res'] == [1920, 1080] and r['denoise'] is True,
            '%s blend saved render settings CYCLES/GPU/1920x1080/denoise' % q)
        cams.append((v['camera']['lens_mm'], tuple(v['camera']['location'])))
        preview = [m for m in v['meshes'] if m['name'] == 'RD3_Copper_OxidizedPreview']
        log(len(preview) == 1 and preview[0]['hide_render'] is True, '%s preview-only copper ingot exists and is hidden by default' % q)
        bad = [m['name'] for m in v['materials'] if m['name'].startswith(('M_ST_', 'MI_ST_'))]
        log(not bad, '%s blend contains no owner M_ST_/MI_ST_ materials (only RD3_*/RD2_*)' % q)
        log(os.path.exists(os.path.join(ROOT, 'assets', 'RD3_scene_%s.blend' % q)), '%s compressed .blend exists' % q)
    log(cams[0] == cams[1] == cams[2], 'A/B/C neutral scene camera saved at identical wide pose/lens: %s' % (cams[0],))
    log(inv['variants']['A']['total_tris'] < inv['variants']['B']['total_tris'] < inv['variants']['C']['total_tris'],
        'triangle complexity ordering A < B < C (%d < %d < %d)' % (inv['variants']['A']['total_tris'], inv['variants']['B']['total_tris'], inv['variants']['C']['total_tris']))
    # species / materials presence
    for q in ('B', 'C'):
        names = [m['name'] for m in inv['variants'][q]['materials']]
        for need in ('RD3_BarkAcacia_' + q, 'RD3_BarkAlder_' + q, 'RD3_LeafAcacia_' + q, 'RD3_LeafAlder_' + q,
                     'RD3_Ground_' + q, 'RD3_Rock_' + q, 'RD3_Cu_Oxidized_PREVIEW'):
            log(need in names, '%s material present: %s' % (q, need))
    namesA = [m['name'] for m in inv['variants']['A']['materials']]
    log('RD3_A_Leaf' in namesA and 'RD3_LeafAcacia_B' not in namesA and 'RD3_A_Leaf' not in [m['name'] for m in inv['variants']['B']['materials']],
        'baseline A uses single shared flat RD3_A_Leaf; B/C use per-species leaf materials')
    # plane visibility / equal-camera configuration encoded in scene script
    scene_src = open(os.path.join(HERE, 'rd3_scene.py'), encoding='utf-8').read()
    log("('01_wide', (5.0, -11.4, 3.7), (0.0, 1.5, 2.65), 30, 1920, 1080, 'neutral')" in scene_src and
        "('03_acacia_close', (2.05, -4.15, 2.10), (-3.15, 2.35, 2.35), 31, 1920, 1080, 'neutral')" in scene_src and
        "('04_alder_close', (0.05, -6.55, 2.95), (3.35, 2.75, 3.55), 28, 1920, 1080, 'neutral')" in scene_src,
        'shared neutral camera specs present in rd3_scene.py (A/B/C iterate same CAM_SPECS list)')
    log('volume_bounces = 0' in scene_src and 'sc.render.film_transparent = False' in scene_src and "use_dof" not in scene_src and "use_bloom" not in scene_src,
        'scene script: no volumetric/fog, no DOF, no bloom, opaque film')

    # 5. handoff
    h = json.load(open(os.path.join(ROOT, 'ASSET-HANDOFF.json'), encoding='utf-8'))
    st = h['statuses']
    log(st['BLENDER_RD'].startswith('PASS') and st['UE_PREVIEW'].startswith('NOT RUN') and st['REAL_RHI_PERF'].startswith('NOT RUN'),
        'handoff statuses separate and honest (BLENDER R&D PASS; UE PREVIEW NOT RUN; REAL RHI PERF NOT RUN)')
    log(st['PHYSICAL_CONTRACT_REGRESSION'].startswith('NOT APPLICABLE') and st['OWNER_MATERIAL_SOURCE_VERIFICATION'].startswith('PASS') and st['OWNER_ART_REVIEW'].startswith('PENDING') and st['HANDOFF'] == 'READY',
        'handoff secondary statuses correct (contract N/A, owner source PASS, handoff READY, owner review PENDING)')
    log(h['ownership']['owner_assets_modified'] is False and h['ownership']['rd3_materials_are_copy_preview_overrides'] is True,
        'handoff ownership flags: no owner assets modified; RD-3 materials copy/preview overrides only')
    log(len(h['textures']) == 22 and len(h['renders']) == 22 and len(h['blends']) == 3,
        'handoff lists 22 textures, 22 renders, 3 blends')
    defects_txt = ' | '.join(h['mt1_defects_acknowledged']).lower()
    for kw in ('m_st_master', 'iron/mildsteel/aluminium', 'leafcrown', 'loam'):
        log(kw in defects_txt, 'handoff acknowledges MT1 defect: %s' % kw)
    # hashes match
    hash_ok = True
    for b in h['blends']:
        p = os.path.join(ROOT, b['file'])
        if not os.path.exists(p) or sha256(p) != b['sha256']:
            hash_ok = False; log(False, 'blend hash mismatch ' + b['file'])
    log(hash_ok, 'blend SHA-256 hashes match handoff')
    # report/materials mention required statuses/defects
    rep = open(os.path.join(ROOT, 'REPORT.md'), encoding='utf-8').read()
    mat = open(os.path.join(ROOT, 'MATERIALS.md'), encoding='utf-8').read()
    for token in ('BLENDER R&D', 'OWNER MATERIAL SOURCE VERIFICATION', 'UE PREVIEW', 'REAL RHI PERF',
                  'PHYSICAL CONTRACT REGRESSION', 'HANDOFF', 'OWNER ART REVIEW', 'M_ST_Master', 'Leafcrown',
                  'Loam', 'PREVIEW_ONLY', 'copy/preview overrides'):
        log(token.lower() in rep.lower() or token.lower() in mat.lower(), 'docs mention required item: ' + token)

    # 6. zip
    zip_p = os.path.join(ROOT, 'RD3_preview.zip')
    try:
        with zipfile.ZipFile(zip_p, 'r') as zf:
            bad = zf.testzip()
            names = zf.namelist()
            log(bad is None, 'RD3_preview.zip archive integrity OK (testzip=None)')
            jpg = [n for n in names if n.lower().endswith('.jpg')]
            md = [n for n in names if n.lower().endswith('.md')]
            log(len(jpg) == 24 and len(md) == 4, 'zip contains 24 JPEGs (22 frames + 2 sheets) and 4 docs (found %d jpg, %d md)' % (len(jpg), len(md)))
            log(all(zf.getinfo(n).file_size > 0 for n in names), 'all zip entries non-empty')
            # check JPEG dimension of one frame from tmp extraction in memory
            import io
            sample = [n for n in jpg if n.endswith('C/01_wide.jpg')]
            if sample:
                with Image.open(io.BytesIO(zf.read(sample[0]))) as im:
                    log(im.size == (1600, 900) and im.format == 'JPEG', 'zip phone JPEG frame resized to 1600x900 JPEG (sample %s)' % sample[0])
            docs_in_zip = sorted(os.path.basename(n) for n in md)
            log(docs_in_zip == ['ASSET-HANDOFF.md', 'MATERIALS.md', 'REPORT.md', 'SOURCES.md'], 'zip includes REPORT/MATERIALS/SOURCES/ASSET-HANDOFF markdown: %s' % docs_in_zip)
        if h.get('phone_zip'):
            log(h['phone_zip']['sha256'] == sha256(zip_p), 'phone zip SHA-256 matches handoff record')
    except Exception as ex:
        log(False, 'zip validation error: %s' % ex)

    # 7. cleanup / no temp clutter
    bad_files = []
    for dp, dn, fn in os.walk(ROOT):
        for f in fn:
            low = f.lower()
            if low.endswith('.blend1') or low.startswith('test_') or low.startswith('_probe') or low.endswith('.pyc'):
                bad_files.append(os.path.relpath(os.path.join(dp, f), ROOT))
        if '__pycache__' in dn:
            bad_files.append(os.path.relpath(os.path.join(dp, '__pycache__'), ROOT))
    log(not bad_files, 'no temp/backup clutter (blend1/test_*/_probe*/pycache): %s' % (bad_files or 'none'))
    render_logs = os.listdir(os.path.join(ROOT, 'renders'))
    test_logs = [f for f in render_logs if f.startswith('test_')]
    log(not test_logs, 'no test_* iteration logs left in renders/: %s' % (test_logs or 'none'))

    # 8. manifest check
    man_p = os.path.join(ROOT, 'assets', 'sha256_manifest.json')
    man = json.load(open(man_p, encoding='utf-8'))
    man_bad = []
    for relp, hh in man['files'].items():
        p = os.path.join(ROOT, relp.replace('/', os.sep))
        if not os.path.exists(p) or sha256(p) != hh:
            man_bad.append(relp)
    # scripts/docs hashes may change after manifest generation only if edited later; report honestly
    log(not man_bad, 'sha256_manifest entries match files on disk (%d files, mismatches: %s)' % (len(man['files']), man_bad or 'none'))

    summary = ['', 'RESULT=PASS' if not FAILS else 'RESULT=FAIL (%d failures)' % len(FAILS)]
    out = '\n'.join(['TERRALAB-VISUAL-QUALITY-RD-3 VALIDATION LOG (date 2026-12-16)'] + LOGS + summary) + '\n'
    with open(os.path.join(ROOT, 'validate_rd3.log'), 'w', encoding='utf-8') as f:
        f.write(out)
    print('\n'.join(summary))
    return 0 if not FAILS else 1

if __name__ == '__main__':
    sys.exit(main())
