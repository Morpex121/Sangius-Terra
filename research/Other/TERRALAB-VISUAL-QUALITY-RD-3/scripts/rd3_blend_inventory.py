# Run with Blender: blender --background --python scripts/rd3_blend_inventory.py
# Opens the three saved RD-3 .blend files read-only and writes assets/blend_inventory.json.
import bpy, json, os

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
ASSETS = os.path.join(ROOT, 'assets')

def tri_count(mesh):
    try:
        mesh.calc_loop_triangles()
        return len(mesh.loop_triangles)
    except Exception:
        return sum(max(1, len(p.vertices) - 2) for p in mesh.polygons)

out = {'blender_version': bpy.app.version_string, 'variants': {}}
for q in ('A', 'B', 'C'):
    path = os.path.join(ASSETS, 'RD3_scene_%s.blend' % q)
    bpy.ops.wm.open_mainfile(filepath=path)
    sc = bpy.context.scene
    objs = list(bpy.data.objects)
    types = {}
    for o in objs:
        types[o.type] = types.get(o.type, 0) + 1
    meshes = []
    total_v = 0; total_t = 0
    for o in objs:
        if o.type == 'MESH' and o.data:
            v = len(o.data.vertices); t = tri_count(o.data)
            total_v += v; total_t += t
            mats = [m.name for m in o.data.materials if m]
            meshes.append({'name': o.name, 'verts': v, 'tris': t, 'materials': mats,
                           'hide_render': bool(o.hide_render)})
    mats = []
    for m in bpy.data.materials:
        imgs = []
        if m.use_nodes and m.node_tree:
            for n in m.node_tree.nodes:
                if n.type == 'TEX_IMAGE' and n.image:
                    imgs.append(n.image.name)
        mats.append({'name': m.name, 'blender_users': m.users,
                     'backface_culling': bool(m.use_backface_culling),
                     'nodes': len(m.node_tree.nodes) if m.use_nodes and m.node_tree else 0,
                     'images': sorted(set(imgs))})
    images = []
    for im in bpy.data.images:
        if im.source != 'FILE':
            continue
        fp = im.filepath
        abs_p = bpy.path.abspath(fp) if fp else ''
        images.append({'name': im.name, 'filepath': fp, 'relative': fp.startswith('//'),
                       'exists': os.path.exists(abs_p) if abs_p else False,
                       'size': list(im.size)[:2], 'packed': bool(im.packed_file)})
    cam = sc.camera
    cam_d = {'name': cam.name if cam else None,
             'lens_mm': round(cam.data.lens, 2) if cam else None,
             'location': [round(x, 3) for x in cam.location] if cam else None}
    lights = []
    for o in objs:
        if o.type == 'LIGHT':
            d = o.data
            lights.append({'name': o.name, 'type': d.type, 'energy': round(float(d.energy), 3),
                           'color': [round(float(c), 3) for c in d.color]})
    world = sc.world
    env_images = []
    if world and world.use_nodes:
        for n in world.node_tree.nodes:
            if n.type == 'TEX_ENVIRONMENT' and n.image:
                env_images.append({'node': n.name, 'image': n.image.name, 'filepath': n.image.filepath})
    colls = {c.name: len(c.objects) for c in bpy.data.collections}
    out['variants'][q] = {
        'blend': 'assets/RD3_scene_%s.blend' % q,
        'blend_bytes': os.path.getsize(path),
        'object_types': types,
        'mesh_objects': len(meshes),
        'total_verts': total_v, 'total_tris': total_t,
        'programmatic_geo_tris_excluding_dup': total_t,
        'materials': mats,
        'material_count': len(mats),
        'images': images,
        'image_count': len(images),
        'all_images_relative': all(i['relative'] for i in images),
        'all_images_exist': all(i['exists'] for i in images),
        'camera': cam_d,
        'lights': lights,
        'world_env_images': env_images,
        'collections': colls,
        'render': {'engine': sc.render.engine, 'device': sc.cycles.device,
                   'samples': sc.cycles.samples, 'denoise': bool(sc.cycles.use_denoising),
                   'res': [sc.render.resolution_x, sc.render.resolution_y],
                   'view_transform': sc.view_settings.view_transform,
                   'look': sc.view_settings.look, 'exposure': sc.view_settings.exposure,
                   'film_transparent': bool(sc.render.film_transparent)},
        'meshes': meshes,
    }

with open(os.path.join(ASSETS, 'blend_inventory.json'), 'w', encoding='utf-8') as f:
    json.dump(out, f, ensure_ascii=False, indent=2)
print('RD3_INVENTORY_DONE', {q: (v['total_verts'], v['total_tris'], v['material_count'], v['image_count'], v['all_images_relative'], v['all_images_exist']) for q, v in out['variants'].items()})
