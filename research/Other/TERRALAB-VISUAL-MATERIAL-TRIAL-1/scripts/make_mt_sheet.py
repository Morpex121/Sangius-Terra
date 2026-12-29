# TERRALAB-VISUAL-MATERIAL-TRIAL-1: contact sheet + phone-friendly ZIP.
from PIL import Image, ImageDraw, ImageFont
import os, io, zipfile

ROOT = r'C:\Users\Hasee\Desktop\projekt\Game-Tree1B\Game\docs\TERRALAB-VISUAL-MATERIAL-TRIAL-1'
R = os.path.join(ROOT, 'renders')
OUT = os.path.join(ROOT, 'material_trial_contact_sheet.png')
ZIP_OUT = os.path.join(ROOT, 'MT1_preview.zip')
TITLE = ImageFont.truetype(r'C:\Windows\Fonts\arialbd.ttf', 25)
LABEL = ImageFont.truetype(r'C:\Windows\Fonts\arialbd.ttf', 15)
SMALL = ImageFont.truetype(r'C:\Windows\Fonts\arial.ttf', 14)
INFO = ImageFont.truetype(r'C:\Windows\Fonts\arial.ttf', 17)

def P(folder, name):
    return os.path.join(R, folder, name + '.png')

items = [
    ('01 Trees: Acacia + Alder — BASELINE [B]', P('baseline', '01_trees_pair_baseline')),
    ('01 Trees: Acacia + Alder — EXPERIMENT [B]', P('experiment', '01_trees_pair_experiment')),
    ('02 Acacia bark + crown closeup — BASELINE [B]', P('baseline', '02_acacia_close_baseline')),
    ('02 Acacia bark + crown closeup — EXPERIMENT [B]', P('experiment', '02_acacia_close_experiment')),
    ('03 Alder bark + crown closeup — BASELINE [B]', P('baseline', '03_alder_close_baseline')),
    ('03 Alder bark + crown closeup — EXPERIMENT [B]', P('experiment', '03_alder_close_experiment')),
    ('04 Metals BASELINE [B]: Copper / Iron / MildSteel / Aluminium', P('baseline', '04_metals_showcase_baseline')),
    ('04 Metals EXPERIMENT [B]: copy parameter overrides', P('experiment', '04_metals_showcase_experiment')),
    ('05 Copper states PREVIEW_ONLY: Base / Cut / Damage / Oxidation [P]', P('states', '05_copper_states_preview_baseline')),
    ('06 Grass sparse/dense + soil border, closeup — BASELINE [B]', P('baseline', '06_grass_close_baseline')),
    ('06 Grass sparse/dense + soil border, closeup — EXPERIMENT [B]', P('experiment', '06_grass_close_experiment')),
    ('07 Grass patch, player height — BASELINE [B]', P('baseline', '07_grass_player_baseline')),
    ('07 Grass patch, player height — EXPERIMENT [B]', P('experiment', '07_grass_player_experiment')),
    ('08 Grass patch, overview — BASELINE [B]', P('baseline', '08_grass_overview_baseline')),
    ('08 Grass patch, overview — EXPERIMENT [B]', P('experiment', '08_grass_overview_experiment')),
    ('09 Combined trial scene — neutral light BASELINE [B]', P('baseline', '09_scene_neutral_baseline')),
    ('09 Combined trial scene — neutral light EXPERIMENT [B]', P('experiment', '09_scene_neutral_experiment')),
    ('10 Combined trial scene — hero light BASELINE [B]', P('baseline', '10_scene_hero_baseline')),
    ('10 Combined trial scene — hero light EXPERIMENT [B]', P('experiment', '10_scene_hero_experiment')),
]
cols, tw, th, lh, header, footer = 3, 600, 375, 28, 64, 26
rows = (len(items) + 1 + cols - 1) // cols
W = cols * tw
H = header + rows * (th + lh) + footer
sheet = Image.new('RGB', (W, H), (22, 26, 24))
d = ImageDraw.Draw(sheet)
d.text((14, 10), 'TERRALAB-VISUAL-MATERIAL-TRIAL-1 — owner materials trial (BLENDER_APPROXIMATION)', font=TITLE, fill=(238, 243, 228))
d.text((14, 40), '[B] = BLENDER_APPROXIMATION of real UE MI_ST_* parameters (verified by headless UE asset dump); [P] = PREVIEW_ONLY (not physical runtime state).',
       font=SMALL, fill=(190, 204, 186))
for i, (label, path) in enumerate(items):
    r, c = divmod(i, cols)
    x = c * tw
    y = header + r * (th + lh)
    d.rectangle((x, y, x + tw - 2, y + lh - 2), fill=(36, 44, 37))
    d.text((x + 8, y + 5), label, font=LABEL, fill=(245, 230, 176))
    if os.path.exists(path):
        tile = Image.open(path).convert('RGB').resize((tw, th), Image.LANCZOS)
        sheet.paste(tile, (x, y + lh))
    else:
        d.text((x + 20, y + 80), 'MISSING: ' + os.path.basename(path), font=INFO, fill=(230, 120, 100))
# info tile in the last free cell
idx = len(items)
r, c = divmod(idx, cols)
x = c * tw; y = header + r * (th + lh)
d.rectangle((x + 12, y + 34, x + tw - 14, y + th - 12), fill=(30, 37, 32), outline=(74, 88, 70))
info = [
    'READING THIS TRIAL',
    '',
    'Trees: Acacia (existing TerraLab species, MI_ST_Acacia',
    'on M_ST_GroveBark + MI_ST_Leafcrown on M_ST_GroveCanopy)',
    'vs Alder (catalog Wood id, MI_ST_Alder on M_ST_Master).',
    'Metals: left->right Copper, Iron, MildSteel, Aluminium.',
    'Grass: sparse left / dense right, bare Loam soil border;',
    'RD2 fern + hosta are neighbors (own RD2 materials).',
    '',
    'Experiment = copy-only MID-like parameter overrides;',
    'no owner masters/MIs/MaterialIds/physics were changed.',
    'Real UE PIE: NOT RUN (foreign editor on shared GPU/Monolith port).',
]
for k, line in enumerate(info):
    d.text((x + 26, y + 46 + k * 23), line, font=INFO if k else LABEL, fill=(236, 240, 228) if k else (245, 230, 176))
d.text((14, H - footer + 3), 'Blender 5.2 Cycles CPU, AgX Medium High Contrast, identical camera/exposure per pair. Source parameters: material_ue_dump.json (UE 5.8.4). Owner artist acceptance: PENDING.',
       font=SMALL, fill=(184, 198, 182))
sheet.save(OUT, optimize=True)
print('MT_SHEET', OUT, sheet.size)

# phone-friendly ZIP: JPEGs of the sheet + key renders + docs
jpgs = [('00_contact_sheet.jpg', OUT), ('01_trees_pair_baseline.jpg', P('baseline', '01_trees_pair_baseline')),
        ('01_trees_pair_experiment.jpg', P('experiment', '01_trees_pair_experiment')),
        ('02_acacia_close_baseline.jpg', P('baseline', '02_acacia_close_baseline')),
        ('03_alder_close_baseline.jpg', P('baseline', '03_alder_close_baseline')),
        ('03_alder_close_experiment.jpg', P('experiment', '03_alder_close_experiment')),
        ('04_metals_showcase_baseline.jpg', P('baseline', '04_metals_showcase_baseline')),
        ('04_metals_showcase_experiment.jpg', P('experiment', '04_metals_showcase_experiment')),
        ('05_copper_states_preview.jpg', P('states', '05_copper_states_preview_baseline')),
        ('06_grass_close_baseline.jpg', P('baseline', '06_grass_close_baseline')),
        ('06_grass_close_experiment.jpg', P('experiment', '06_grass_close_experiment')),
        ('09_scene_neutral_baseline.jpg', P('baseline', '09_scene_neutral_baseline')),
        ('09_scene_neutral_experiment.jpg', P('experiment', '09_scene_neutral_experiment')),
        ('10_scene_hero_baseline.jpg', P('baseline', '10_scene_hero_baseline')),
        ('10_scene_hero_experiment.jpg', P('experiment', '10_scene_hero_experiment'))]
def jpeg_bytes(path, max_w=1500, q=85):
    im = Image.open(path).convert('RGB')
    if im.width > max_w:
        im = im.resize((max_w, int(im.height * max_w / im.width)), Image.LANCZOS)
    b = io.BytesIO(); im.save(b, format='JPEG', quality=q, optimize=True); return b.getvalue()
with zipfile.ZipFile(ZIP_OUT, 'w', zipfile.ZIP_DEFLATED) as z:
    for arc, path in jpgs:
        if os.path.exists(path):
            z.writestr(arc, jpeg_bytes(path))
    for doc in ('REPORT.md', 'MATERIAL-SAMPLES.md'):
        dp = os.path.join(ROOT, doc)
        if os.path.exists(dp):
            z.write(dp, doc)
print('MT_ZIP', ZIP_OUT, os.path.getsize(ZIP_OUT))
