# TERRALAB-VISUAL-QUALITY-RD-3: contact sheets + phone-friendly JPEG ZIP.
# Plain Python (PIL). Run from the RD3 folder or anywhere: python scripts/rd3_sheet.py
import os, shutil, zipfile
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
REN = os.path.join(ROOT, 'renders')

def font(size, bold=False):
    for p in (r'C:\Windows\Fonts\segoeuib.ttf' if bold else r'C:\Windows\Fonts\segoeui.ttf',
              r'C:\Windows\Fonts\arialbd.ttf' if bold else r'C:\Windows\Fonts\arial.ttf'):
        if os.path.exists(p):
            try:
                return ImageFont.truetype(p, size)
            except Exception:
                pass
    return ImageFont.load_default()

SHOTS = [
    ('01_wide', 'wide establishing', '30mm'),
    ('02_eye_level', 'eye-level', '27mm'),
    ('03_acacia_close', 'acacia close (distinct species A)', '31mm'),
    ('04_alder_close', 'alder close (distinct species B)', '28mm'),
    ('05_grass_soil_close', 'grass / soil / path close', '40mm'),
    ('06_metals_close', 'metals close (Cu/Fe/Steel/Al)', '58mm'),
]
VAR_LABEL = {'A': 'A  MT1-style baseline reconstruction',
             'B': 'B  moderate modern stylization',
             'C': 'C  quality-first'}
ACCENT = {'A': (104, 118, 132), 'B': (52, 124, 86), 'C': (168, 106, 44)}
BG = (22, 24, 27)
PANEL = (32, 35, 40)
FG = (238, 236, 228)
DIM = (168, 174, 180)

def make_abc_sheet():
    cell_w, cell_h = 620, 349
    lab_h = 34
    cols, rows = 3, len(SHOTS)
    gap = 14
    left, right = 16, 16
    head_h = 92
    foot_h = 58
    W = left + cols * cell_w + (cols - 1) * gap + right
    H = head_h + rows * (cell_h + lab_h + gap) + foot_h
    sheet = Image.new('RGB', (W, H), BG)
    d = ImageDraw.Draw(sheet)
    d.text((left, 14), 'TERRALAB-VISUAL-QUALITY-RD-3  /  A - B - C  equal-camera & equal-exposure comparison',
           font=font(28, True), fill=FG)
    d.text((left, 52), 'BLENDER_RENDER  |  Blender 5.2 Cycles GPU OptiX  |  1920x1080 source frames, 40 spp + OIDN  |  neutral outdoor lighting, no fog / DOF / bloom  |  NOT UE RHI',
           font=font(15), fill=DIM)
    for ci, q in enumerate(('A', 'B', 'C')):
        x = left + ci * (cell_w + gap)
        d.rectangle([x, head_h - 22, x + cell_w, head_h - 4], fill=ACCENT[q])
        d.text((x + 8, head_h - 21), VAR_LABEL[q], font=font(15, True), fill=(250, 250, 248))
    for ri, (shot, desc, lens) in enumerate(SHOTS):
        y = head_h + ri * (cell_h + lab_h + gap)
        for ci, q in enumerate(('A', 'B', 'C')):
            x = left + ci * (cell_w + gap)
            im = Image.open(os.path.join(REN, q, shot + '.png')).convert('RGB')
            if im.size != (1920, 1080):
                raise RuntimeError('%s/%s has size %s' % (q, shot, im.size))
            sheet.paste(im.resize((cell_w, cell_h), Image.LANCZOS), (x, y))
            d.rectangle([x, y + cell_h, x + cell_w, y + cell_h + lab_h], fill=PANEL)
            d.rectangle([x, y + cell_h, x + 5, y + cell_h + lab_h], fill=ACCENT[q])
            d.text((x + 12, y + cell_h + 7), '%s  |  %s  |  %s' % (shot, desc, lens),
                   font=font(14, True), fill=FG)
    fy = H - foot_h + 12
    d.text((left, fy), 'A = intentionally crude MT1-style baseline (flat materials, shared leaf material, straight tube trunks, identical Fe/Steel/Al tints, sparse grass).',
           font=font(13), fill=DIM)
    d.text((left, fy + 20), 'B/C = original RD-3 procedural trees, alpha leaf-card atlases, generated bark/ground/rock/metal textures and PBR preview overrides. Owner art acceptance: PENDING. UE preview / real-RHI perf: NOT RUN.',
           font=font(13), fill=DIM)
    out = os.path.join(REN, 'contact_sheet_ABC.png')
    sheet.save(out)
    print('SHEET', out, sheet.size)
    return out

def make_hero_sheet():
    cell_w, cell_h = 900, 506
    lab_h = 36
    gap = 16
    left = 16
    head_h = 92
    foot_h = 62
    cols, rows = 2, 2
    W = left * 2 + cols * cell_w + (cols - 1) * gap
    H = head_h + rows * (cell_h + lab_h + gap) + foot_h
    sheet = Image.new('RGB', (W, H), BG)
    d = ImageDraw.Draw(sheet)
    d.text((left, 14), 'TERRALAB-VISUAL-QUALITY-RD-3  /  hero lighting + PREVIEW_ONLY metal state sample',
           font=font(27, True), fill=FG)
    d.text((left, 52), 'BLENDER_RENDER (Cycles GPU OptiX)  |  1920x1080  |  hero uses separate warm golden-hour rig (not an equal-exposure comparison)  |  NOT UE RHI',
           font=font(15), fill=DIM)
    items = [
        ('B', 'hero_B.png', 'B hero  |  golden-hour rig  |  BLENDER_RENDER'),
        ('C', 'hero_C.png', 'C hero  |  golden-hour rig  |  BLENDER_RENDER'),
        ('B', 'B/07_metals_states_preview.png', 'B metals states  |  PREVIEW_ONLY override  |  clean Cu vs verdigris Cu'),
        ('C', 'C/07_metals_states_preview.png', 'C metals states  |  PREVIEW_ONLY override  |  clean Cu vs verdigris Cu'),
    ]
    for idx, (q, rel, label) in enumerate(items):
        ci, ri = idx % 2, idx // 2
        x = left + ci * (cell_w + gap)
        y = head_h + ri * (cell_h + lab_h + gap)
        im = Image.open(os.path.join(REN, 'hero', 'hero_%s.png' % q) if rel.startswith('hero')
                        else os.path.join(REN, rel)).convert('RGB')
        if im.size != (1920, 1080):
            raise RuntimeError('%s size %s' % (rel, im.size))
        sheet.paste(im.resize((cell_w, cell_h), Image.LANCZOS), (x, y))
        d.rectangle([x, y + cell_h, x + cell_w, y + cell_h + lab_h], fill=PANEL)
        d.rectangle([x, y + cell_h, x + 6, y + cell_h + lab_h], fill=ACCENT[q])
        d.text((x + 14, y + cell_h + 8), label, font=font(15, True), fill=FG)
    fy = H - foot_h + 10
    d.text((left, fy), 'Oxidized copper is an experimental PREVIEW_ONLY material override (not a simulation result, no MaterialId/asset change); Iron/MildSteel/Aluminium ingots are hidden in the states shot so the two copper states are readable side by side.',
           font=font(13), fill=DIM)
    d.text((left, fy + 20), 'All frames are original generated assets; no paid/external assets or new dependencies were used. Hero and states shots are clearly labelled and are not used for the A/B/C equal-camera quality comparison.',
           font=font(13), fill=DIM)
    out = os.path.join(REN, 'contact_sheet_hero_states.png')
    sheet.save(out)
    print('SHEET', out, sheet.size)
    return out

def make_phone_zip(sheets):
    tmp = os.path.join(REN, '_phone_tmp')
    if os.path.isdir(tmp):
        shutil.rmtree(tmp)
    os.makedirs(tmp)
    items = []
    for q in ('A', 'B', 'C'):
        src_dir = os.path.join(REN, q)
        dst_dir = os.path.join(tmp, 'renders_jpg', q)
        os.makedirs(dst_dir, exist_ok=True)
        for fn in sorted(os.listdir(src_dir)):
            if fn.lower().endswith('.png'):
                items.append((os.path.join(src_dir, fn), os.path.join(dst_dir, os.path.splitext(fn)[0] + '.jpg')))
    os.makedirs(os.path.join(tmp, 'renders_jpg', 'hero'), exist_ok=True)
    for q in ('B', 'C'):
        items.append((os.path.join(REN, 'hero', 'hero_%s.png' % q),
                      os.path.join(tmp, 'renders_jpg', 'hero', 'hero_%s.jpg' % q)))
    for s in sheets:
        items.append((s, os.path.join(tmp, 'renders_jpg', 'sheets', os.path.basename(s)[:-4] + '.jpg')))
    for fn in ('REPORT.md', 'ASSET-HANDOFF.md', 'MATERIALS.md', 'SOURCES.md'):
        p = os.path.join(ROOT, fn)
        if os.path.exists(p):
            items.append((p, os.path.join(tmp, 'docs', fn)))
    zip_path = os.path.join(ROOT, 'RD3_preview.zip')
    if os.path.exists(zip_path):
        os.remove(zip_path)
    total = 0; entries = 0
    with zipfile.ZipFile(zip_path, 'w', zipfile.ZIP_DEFLATED, compresslevel=6) as zf:
        for src, dst in items:
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            if dst.lower().endswith('.jpg'):
                im = Image.open(src).convert('RGB')
                if im.size[0] > 1600:
                    h = round(im.size[1] * 1600 / im.size[0])
                    im = im.resize((1600, h), Image.LANCZOS)
                im.save(dst, 'JPEG', quality=86, optimize=True, progressive=True)
                total += os.path.getsize(dst)
            else:
                os.makedirs(os.path.dirname(dst), exist_ok=True)
                shutil.copyfile(src, dst)
                total += os.path.getsize(dst)
            zf.write(dst, os.path.relpath(dst, tmp).replace('\\', '/'))
            entries += 1
    shutil.rmtree(tmp)
    print('ZIP', zip_path, 'entries', entries, 'uncompressed_MB', round(total / 1048576.0, 2),
          'zip_MB', round(os.path.getsize(zip_path) / 1048576.0, 2))

if __name__ == '__main__':
    s1 = make_abc_sheet()
    s2 = make_hero_sheet()
    make_phone_zip([s1, s2])
