# TERRALAB-BLENDER-RD-2: contact sheets + small phone-preview ZIP.
from PIL import Image, ImageDraw, ImageFont
import os, zipfile, io

ROOT = r'C:\Users\Hasee\Desktop\projekt\Game-Tree1B\Game\docs\TERRALAB-BLENDER-RD-2'
VR = os.path.join(ROOT, 'renders', 'variants')
SR = os.path.join(ROOT, 'renders', 'scene')
OUT = os.path.join(ROOT, 'renders', 'contact_sheets')
os.makedirs(OUT, exist_ok=True)
FONT = ImageFont.truetype(r'C:\Windows\Fonts\arialbd.ttf', 22)
SMALL = ImageFont.truetype(r'C:\Windows\Fonts\arial.ttf', 16)
TITLE = ImageFont.truetype(r'C:\Windows\Fonts\arialbd.ttf', 28)

def sheet(title, items, cols, tile_w=640, tile_h=400, out_name='sheet.png', footer=None):
    rows = (len(items) + cols - 1) // cols
    label_h = 30
    header_h = 52
    footer_h = 26 if footer else 0
    W = cols * tile_w
    H = header_h + rows * (tile_h + label_h) + footer_h
    im = Image.new('RGB', (W, H), (24, 29, 25))
    d = ImageDraw.Draw(im)
    d.text((14, 10), title, font=TITLE, fill=(236, 242, 226))
    for i, (label, path) in enumerate(items):
        r, c = divmod(i, cols)
        x = c * tile_w
        y = header_h + r * (tile_h + label_h)
        d.rectangle((x, y, x + tile_w - 2, y + label_h - 2), fill=(38, 46, 38))
        d.text((x + 10, y + 4), label, font=FONT, fill=(240, 228, 176))
        if os.path.exists(path):
            tile = Image.open(path).convert('RGB').resize((tile_w, tile_h), Image.LANCZOS)
            im.paste(tile, (x, y + label_h))
    if footer:
        d.text((14, H - footer_h + 2), footer, font=SMALL, fill=(190, 200, 185))
    p = os.path.join(OUT, out_name)
    im.save(p, optimize=True)
    print('sheet', p, im.size)
    return im

v = lambda n: os.path.join(VR, n + '.png')
sheet('RD2 Understory — ferns, hosta, dock (studio neutral light, same framing)',
      [('RD2_Broadleaf_Hosta — blue-green rosette', v('RD2_Broadleaf_Hosta')),
       ('RD2_Broadleaf_Dock — upright crinkled dock', v('RD2_Broadleaf_Dock')),
       ('RD2_Fern_Sword — upright vase fern', v('RD2_Fern_Sword')),
       ('RD2_Fern_Lady — low spreading fern', v('RD2_Fern_Lady'))],
      2, out_name='RD2_variants_Understory.png')
sheet('RD2 Shrubs — three branching / foliage characters',
      [('RD2_Shrub_Hazel — multi-stem deciduous', v('RD2_Shrub_Hazel')),
       ('RD2_Shrub_Buckthorn — upright twiggy sage', v('RD2_Shrub_Buckthorn')),
       ('RD2_Shrub_Juniper — low spreading green', v('RD2_Shrub_Juniper'))],
      2, out_name='RD2_variants_Shrubs.png')
sheet('RD2 Rocks & fragments — natural broken forms, scale range',
      [('RD2_Rock_Boulder — moss-backed broken boulder', v('RD2_Rock_Boulder')),
       ('RD2_Rock_Shale — layered tilted outcrop', v('RD2_Rock_Shale')),
       ('RD2_Rock_Cobble — rounded river cobble', v('RD2_Rock_Cobble')),
       ('RD2_Rock_Chip — angular scree fragment', v('RD2_Rock_Chip'))],
      2, out_name='RD2_variants_Rocks.png')
sheet('RD2 Deadwood & roots — transitional forest-floor pieces',
      [('RD2_Deadwood_Branch — fallen limb, splintered ends', v('RD2_Deadwood_Branch')),
       ('RD2_Deadwood_Stump — broken stump, jagged heartwood, roots', v('RD2_Deadwood_Stump'))],
      2, out_name='RD2_variants_Deadwood.png')
all_items = [('Understory: Hosta', v('RD2_Broadleaf_Hosta')),
             ('Understory: Dock', v('RD2_Broadleaf_Dock')),
             ('Understory: Sword fern', v('RD2_Fern_Sword')),
             ('Understory: Lady fern', v('RD2_Fern_Lady')),
             ('Shrub: Hazel', v('RD2_Shrub_Hazel')),
             ('Shrub: Buckthorn', v('RD2_Shrub_Buckthorn')),
             ('Shrub: Juniper', v('RD2_Shrub_Juniper')),
             ('Rock: Boulder', v('RD2_Rock_Boulder')),
             ('Rock: Shale', v('RD2_Rock_Shale')),
             ('Rock: Cobble', v('RD2_Rock_Cobble')),
             ('Rock: Chip', v('RD2_Rock_Chip')),
             ('Deadwood: Branch', v('RD2_Deadwood_Branch')),
             ('Deadwood: Stump', v('RD2_Deadwood_Stump'))]
sheet('TERRALAB-BLENDER-RD-2 — natural asset library (13 visual-only assets)',
      all_items, 4, tile_w=480, tile_h=300, out_name='RD2_variants_all.png',
      footer='Blender 5.2 Cycles CPU, studio neutral light, 28 samples. Visual-only R&D assets; no physics/collision assigned.')
scene_items = [
    ('scene_01_overview_neutral — general plan', os.path.join(SR, 'scene_01_overview_neutral.png')),
    ('scene_02_eye_level_neutral — observer height', os.path.join(SR, 'scene_02_eye_level_neutral.png')),
    ('scene_03_close_understory — ferns, boulder, path', os.path.join(SR, 'scene_03_close_understory.png')),
    ('scene_04_close_rocks_shrub — shale, juniper, buckthorn', os.path.join(SR, 'scene_04_close_rocks_shrub.png')),
    ('scene_05_close_deadwood — fallen branch, hosta, path', os.path.join(SR, 'scene_05_close_deadwood.png')),
    ('scene_06_hero_golden — late light hero', os.path.join(SR, 'scene_06_hero_golden.png')),
]
sheet('TERRALAB-BLENDER-RD-2 — experimental scene: forest-edge rocky clearing',
      scene_items, 2, tile_w=640, tile_h=400, out_name='RD2_scene_contact_sheet.png',
      footer='All assets are visual-only Blender prototypes; TREE-1B rosette clusters appear only as reference tree canopies.')
print('RD2_SHEETS_DONE')
