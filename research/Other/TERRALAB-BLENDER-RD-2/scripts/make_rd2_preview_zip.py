# TERRALAB-BLENDER-RD-2: small phone-friendly ZIP (JPEG contact sheets + final shots).
from PIL import Image
import os, io, zipfile

ROOT = r'C:\Users\Hasee\Desktop\projekt\Game-Tree1B\Game\docs\TERRALAB-BLENDER-RD-2'
OUT = os.path.join(ROOT, 'RD2_preview.zip')

def jpg_bytes(path, max_w=1400, quality=86):
    im = Image.open(path).convert('RGB')
    if im.width > max_w:
        im = im.resize((max_w, int(im.height * max_w / im.width)), Image.LANCZOS)
    b = io.BytesIO()
    im.save(b, format='JPEG', quality=quality, optimize=True)
    return b.getvalue()

items = [
    ('01_variants_contact_sheet.jpg', 'renders/contact_sheets/RD2_variants_all.png'),
    ('02_scene_contact_sheet.jpg', 'renders/contact_sheets/RD2_scene_contact_sheet.png'),
    ('03_scene_overview_neutral.jpg', 'renders/scene/scene_01_overview_neutral.png'),
    ('04_scene_eye_level_neutral.jpg', 'renders/scene/scene_02_eye_level_neutral.png'),
    ('05_scene_close_understory.jpg', 'renders/scene/scene_03_close_understory.png'),
    ('06_scene_close_rocks_shrub.jpg', 'renders/scene/scene_04_close_rocks_shrub.png'),
    ('07_scene_close_deadwood.jpg', 'renders/scene/scene_05_close_deadwood.png'),
    ('08_scene_hero_golden.jpg', 'renders/scene/scene_06_hero_golden.png'),
]
with zipfile.ZipFile(OUT, 'w', zipfile.ZIP_DEFLATED) as z:
    for arc, rel in items:
        p = os.path.join(ROOT, rel.replace('/', os.sep))
        if os.path.exists(p):
            z.writestr(arc, jpg_bytes(p))
    for doc in ('REPORT.md', 'ASSET-HANDOFF.md'):
        p = os.path.join(ROOT, doc)
        if os.path.exists(p):
            z.write(p, doc)
print('preview_zip', OUT, os.path.getsize(OUT))
