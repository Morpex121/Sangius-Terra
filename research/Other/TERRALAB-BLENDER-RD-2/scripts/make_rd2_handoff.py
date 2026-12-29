# TERRALAB-BLENDER-RD-2: validate GLBs and generate ASSET-HANDOFF.md / .json.
import os, json, struct, hashlib

ROOT = r'C:\Users\Hasee\Desktop\projekt\Game-Tree1B\Game\docs\TERRALAB-BLENDER-RD-2'
MANIFEST = os.path.join(ROOT, 'assets', 'manifest_assets.json')

def parse_glb(path):
    data = open(path, 'rb').read()
    magic, ver, length = struct.unpack('<4sII', data[:12])
    assert magic == b'glTF' and ver == 2 and length == len(data), 'bad GLB header ' + path
    pos = 12
    chunks = []
    while pos + 8 <= len(data):
        clen, ctype = struct.unpack('<I4s', data[pos:pos + 8])
        chunks.append((ctype, data[pos + 8:pos + 8 + clen]))
        pos += 8 + clen
    j = json.loads(chunks[0][1].decode('utf-8'))
    prims = [p for m in j.get('meshes', []) for p in m.get('primitives', [])]
    rverts = sum(j['accessors'][p['attributes']['POSITION']]['count'] for p in prims)
    tris = 0
    for p in prims:
        if 'indices' in p:
            tris += j['accessors'][p['indices']]['count'] // 3
        else:
            tris += j['accessors'][p['attributes']['POSITION']]['count'] // 3
    mats = []
    for m in j.get('materials', []):
        mats.append({
            'name': m.get('name', ''),
            'doubleSided': bool(m.get('doubleSided', False)),
            'alphaMode': m.get('alphaMode', 'OPAQUE'),
            'baseColorFactor': m.get('pbrMetallicRoughness', {}).get('baseColorFactor'),
            'roughnessFactor': m.get('pbrMetallicRoughness', {}).get('roughnessFactor'),
            'metallicFactor': m.get('pbrMetallicRoughness', {}).get('metallicFactor'),
            'hasTexture': bool(m.get('pbrMetallicRoughness', {}).get('baseColorTexture')) or bool(m.get('normalTexture')),
        })
    node_xf = []
    for n in j.get('nodes', []):
        node_xf.append({'name': n.get('name'), 'translation': n.get('translation', [0, 0, 0]),
                        'rotation': n.get('rotation', [0, 0, 0, 1]), 'scale': n.get('scale', [1, 1, 1])})
    return {
        'bytes': len(data), 'sha256': hashlib.sha256(data).hexdigest(),
        'primitives': len(prims), 'render_verts': rverts, 'tris': tris,
        'materials': mats, 'textures': len(j.get('textures', [])), 'images': len(j.get('images', [])),
        'nodes': node_xf, 'scenes': len(j.get('scenes', [])),
    }

man = json.load(open(MANIFEST, encoding='utf-8'))
out = {'units': 'metres', 'source': 'Blender 5.2 original procedural generators', 'assets': []}
total_bv = total_bt = total_rv = total_rt = 0
for a in man['assets']:
    gp = os.path.join(ROOT, a['export_path'].replace('/', os.sep))
    glb = parse_glb(gp)
    two_sided = [m['name'] for m in glb['materials'] if m['doubleSided']]
    alpha_modes = sorted(set(m['alphaMode'] for m in glb['materials']))
    entry = {
        'name': a['name'],
        'family': a['family'],
        'blend': 'assets/RD2_assets.blend',
        'export': a['export_path'],
        'units': 'metres (Blender metric, scale 1.0; glTF exporter converts +Y up)',
        'pivot': 'mesh local origin = ground-contact base centre (XY centred, min Z = 0); reset object location to (0,0,0) when appending from the display grid in RD2_assets.blend',
        'blender_verts': a['verts_blender'], 'blender_tris': a['tris_blender'],
        'export_render_verts': glb['render_verts'], 'export_tris': glb['tris'],
        'export_primitives': glb['primitives'],
        'dims_m': a['dims_m'],
        'material_slots_blender': len(a['material_slots']),
        'materials_blender': a['material_slots'],
        'materials_export': glb['materials'],
        'export_materials_count': len(glb['materials']),
        'two_sided_materials': two_sided,
        'alpha_modes': alpha_modes,
        'opaque_or_masked': 'opaque' if all(x == 'OPAQUE' for x in alpha_modes) else 'mixed',
        'textures': glb['textures'], 'images': glb['images'],
        'seed': a['seed'], 'generator': a['generator'], 'notes': a['notes'],
        'export_bytes': glb['bytes'], 'export_sha256': glb['sha256'],
        'node_transforms': glb['nodes'],
        'physical_semantics': 'NONE - visual-only R&D asset; no collision, no BodySetup, no MaterialId, no mass/physics, not spawned by production code',
    }
    out['assets'].append(entry)
    total_bv += a['verts_blender']; total_bt += a['tris_blender']
    total_rv += glb['render_verts']; total_rt += glb['tris']
out['totals'] = {'assets': len(out['assets']), 'blender_verts': total_bv, 'blender_tris': total_bt,
                 'export_render_verts': total_rv, 'export_tris': total_rt}
out['tree1b_reference_observations'] = {
    'source_branch': 'terralab/visual-tree-1b @ d33a5cdd',
    'per_tree_overlay_components': 6,
    'three_trees_overlay_components_draw_calls': 18,
    'per_cluster_tris': 436,
    'per_cluster_export_render_verts': 1308,
    'material_slots_per_cluster_mesh': 1,
    'note': 'Known TREE-1B evidence only; does NOT prove scalability to a full forest. TREE-1B integration was not modified in RD-2.'
}
out['lod_branch_notes_proposals_only'] = [
    'Assets are delivered as single-object static GLBs with 1-6 material slots; adjacent LOD branch may decide merging/atlassing or per-distance representation without any contract change here.',
    'Leaf cards are opaque geometry (no alpha-mask textures); any LOD reduction can remove/simplify cards rather than rely on masked overdraw.',
    'Scattered shrubs/ferns are built as one mesh per asset; instancing decisions remain entirely with the LOD branch.',
    'Do not infer collision/physics semantics or budgets from these R&D prototypes; no LOD/HLOD/ISM/Nanite/culling work was performed in RD-2.'
]
json.dump(out, open(os.path.join(ROOT, 'ASSET-HANDOFF.json'), 'w', encoding='utf-8'), ensure_ascii=False, indent=2)

lines = []
lines.append('# TERRALAB-BLENDER-RD-2 — ASSET HANDOFF')
lines.append('')
lines.append('Информация для владельца и соседней ветки LOD. **Только информация, не контракт и не архитектурные решения.**')
lines.append('Все ассеты — оригинальные визуальные R&D-прототипы, созданные процедурно в Blender 5.2. Внешние/платные ассеты не использовались.')
lines.append('')
lines.append('## Общие свойства')
lines.append('- Единицы: метры, масштаб 1.0. Blender axes: +Z up; GLB экспортирован стандартно (+Y up), объект в экспорте с identity transform.')
lines.append('- Pivot: локальный origin = центр основания на земле (XY по центру bounds, min Z = 0). В `assets/RD2_assets.blend` объекты разложены по display-сетке; для использования сбросить `location=(0,0,0)`.')
lines.append('- Материалы: Principled BSDF без текстур/UV-карт (0 images, 0 textures во всех GLB), плоские природные палитры. Все ассеты полностью **opaque**; листовые карточки — двусторонние (`doubleSided=true` в GLB, `two_sided=True` в материалах), замкнутые solid-меши (камни, кора, ветви) — односторонние (`doubleSided=false`).')
lines.append('- **Физическая семантика и коллизия не назначены**: это visual-only ассеты; нет collision/BodySetup/MaterialId/mass/physics, нет production-спавнеров, карты не менялись, в UE не импортировались (UE preview NOT RUN).')
lines.append('- Вершины/треугольники: указаны и Blender mesh (`blender_verts`/`blender_tris`), и рендер-данные GLB (`export_render_verts`/`export_tris`); последние больше из-за плоских нормалей (split corners на гранях/карточках).')
lines.append('')
lines.append('## Ассеты (%d)' % len(out['assets']))
lines.append('')
lines.append('| Asset | Family | Dims X×Y×Z, m | Blender v/t | GLB render v/t | Mat slots | Two-sided | Seed / generator |')
lines.append('|---|---|---|---:|---:|---:|---|---|')
for e in out['assets']:
    dims = ' × '.join('%.2f' % x for x in e['dims_m'])
    lines.append('| `%s` | %s | %s | %d / %d | %d / %d | %d | %s | %d / `%s` |' % (
        e['name'], e['family'], dims, e['blender_verts'], e['blender_tris'],
        e['export_render_verts'], e['export_tris'], e['export_materials_count'],
        'yes (cards)' if e['two_sided_materials'] else 'no (closed solid)',
        e['seed'], e['generator'].split('.', 1)[-1]))
lines.append('')
lines.append('Totals: %d assets; Blender %d verts / %d tris; GLB render data %d verts / %d tris.' % (
    out['totals']['assets'], out['totals']['blender_verts'], out['totals']['blender_tris'],
    out['totals']['export_render_verts'], out['totals']['export_tris']))
lines.append('')
lines.append('### Заметки по семействам / силуэту')
for e in out['assets']:
    lines.append('- **%s** (%s): %s. Материалы: %s.' % (
        e['name'], e['family'], e['notes'], ', '.join(e['materials_blender'])))
lines.append('')
lines.append('## Наблюдения TREE-1B (передаются как известные исходные данные, не исправлялись)')
lines.append('- 6 overlay-компонентов на дерево; +18 draw calls/components для трёх деревьев; 436 tris и 1308 render verts на один cluster; 1 слот материала на компонент.')
lines.append('- Это **не подтверждает масштабируемость на лес**; TREE-1B не переделывался, его fallback и интеграция не тронуты.')
lines.append('- Открытые вопросы TREE-1B (соответствие overlay после реального резания/отделения/загрузки и cooked build) остаются открытыми; данный Blender R&D их не закрывает.')
lines.append('')
lines.append('## Предложения для соседней ветки LOD (только идеи, не контракт)')
for s in out['lod_branch_notes_proposals_only']:
    lines.append('- ' + s)
lines.append('')
lines.append('## Воспроизводимость и проверка экспорта')
lines.append('- Генераторы: `scripts/rd2_*.py`, `scripts/build_rd2_assets.py`; сид/параметры зашиты в вызовах и зафиксированы в `assets/manifest_assets.json`.')
lines.append('- Валидация: `scripts/validate_rd2.py` (открытие `.blend`, сверка имён/материалов/счётчиков, разбор GLB-заголовков/атрибутов). SHA-256 и размеры GLB — в `ASSET-HANDOFF.json`.')
lines.append('- Сцены/рендеры и контактные листы: `renders/scene/`, `renders/contact_sheets/`, `assets/RD2_scene.blend`.')
open(os.path.join(ROOT, 'ASSET-HANDOFF.md'), 'w', encoding='utf-8').write('\n'.join(lines) + '\n')
print('handoff_written assets=%d totals=%s' % (len(out['assets']), out['totals']))
