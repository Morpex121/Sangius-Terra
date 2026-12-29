# TERRALAB-VISUAL-QUALITY-RD-3: metal stand, beveled ingots, B/C experimental PBR materials.
import bpy, bmesh, math
from mathutils import Vector
import rd3_lib as L
import rd3_layout as LY

def make_stand_material():
    m = bpy.data.materials.new('RD3_StandSlate'); m.use_nodes = True
    nt = m.node_tree
    for n in list(nt.nodes): nt.nodes.remove(n)
    out = L._n(nt, 'ShaderNodeOutputMaterial', 520, 0)
    bsdf = L._n(nt, 'ShaderNodeBsdfPrincipled', 180, 0)
    L._set(bsdf, 'Metallic', 0.0); L._set(bsdf, 'Roughness', 0.44); L._set(bsdf, 'Specular IOR Level', 0.42)
    tc = L._n(nt, 'ShaderNodeTexCoord', -820, 0)
    noise = L._n(nt, 'ShaderNodeTexNoise', -560, 180); noise.inputs['Scale'].default_value = 38.0; noise.inputs['Detail'].default_value = 8.0; noise.inputs['Roughness'].default_value = 0.62
    nt.links.new(tc.outputs['Object'], noise.inputs['Vector'])
    ramp = L._n(nt, 'ShaderNodeValToRGB', -300, 180)
    ramp.color_ramp.elements[0].position = 0.34; ramp.color_ramp.elements[0].color = (0.014, 0.016, 0.020, 1)
    ramp.color_ramp.elements[1].position = 0.68; ramp.color_ramp.elements[1].color = (0.040, 0.044, 0.050, 1)
    nt.links.new(noise.outputs['Fac'], ramp.inputs['Fac'])
    nt.links.new(ramp.outputs['Color'], bsdf.inputs['Base Color'])
    fine = L._n(nt, 'ShaderNodeTexNoise', -560, -180); fine.inputs['Scale'].default_value = 65.0; fine.inputs['Detail'].default_value = 3.0
    nt.links.new(tc.outputs['Object'], fine.inputs['Vector'])
    bump = L._n(nt, 'ShaderNodeBump', -120, -180); bump.inputs['Strength'].default_value = 0.12; bump.inputs['Distance'].default_value = 0.02
    nt.links.new(fine.outputs['Fac'], bump.inputs['Height']); nt.links.new(bump.outputs['Normal'], bsdf.inputs['Normal'])
    nt.links.new(bsdf.outputs['BSDF'], out.inputs['Surface'])
    return m

def make_stand(coll, material, center=LY.STAND_CENTER):
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    sx, sy, sz = 1.46, 0.62, 0.16
    for v in bm.verts:
        v.co.x *= sx; v.co.y *= sy; v.co.z = (v.co.z + 0.5) * sz
    me = bpy.data.meshes.new('RD3_Stand_mesh'); bm.to_mesh(me); bm.free(); me.update()
    # UV planar top/sides
    uv = me.uv_layers.new(name='UVMap')
    for poly in me.polygons:
        for li in poly.loop_indices:
            p = me.vertices[me.loops[li].vertex_index].co
            uv.data[li].uv = (p.x * 1.1 + p.y * 0.35, p.y * 1.1 + p.z * 0.8)
    me.materials.append(material)
    ob = bpy.data.objects.new('RD3_MetalStand', me); coll.objects.link(ob)
    mod = ob.modifiers.new('Bevel', 'BEVEL'); mod.width = 0.028; mod.segments = 3; mod.limit_method = 'ANGLE'; mod.angle_limit = math.radians(30)
    bpy.context.view_layer.objects.active = ob; ob.select_set(True)
    bpy.ops.object.modifier_apply(modifier=mod.name); ob.select_set(False)
    try: me.set_sharp_from_angle(angle=math.radians(40))
    except Exception: pass
    for p in me.polygons: p.use_smooth = True
    gx, gy = center
    ob.location = (gx, gy, LY.ground_height(gx, gy) - 0.03)
    ob.rotation_euler = (0.0, 0.0, math.radians(-9.0))
    return ob

def make_ingot_mesh(name):
    bm = bmesh.new()
    # trapezoid ingot: bottom 0.25 x 0.16, top 0.215 x 0.125, height 0.062
    bw, bd, tw, td, h = 0.25, 0.16, 0.208, 0.118, 0.078
    pts = [(-bw/2, -bd/2, 0), (bw/2, -bd/2, 0), (bw/2, bd/2, 0), (-bw/2, bd/2, 0),
           (-tw/2, -td/2, h), (tw/2, -td/2, h), (tw/2, td/2, h), (-tw/2, td/2, h)]
    vs = [bm.verts.new(p) for p in pts]
    for idx in ((0, 1, 2, 3), (4, 7, 6, 5), (0, 4, 5, 1), (1, 5, 6, 2), (2, 6, 7, 3), (3, 7, 4, 0)):
        bm.faces.new([vs[i] for i in idx])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new(name + '_mesh'); bm.to_mesh(me); bm.free(); me.update()
    # planar box UVs
    uv = me.uv_layers.new(name='UVMap')
    for poly in me.polygons:
        n = poly.normal
        for li in poly.loop_indices:
            p = me.vertices[me.loops[li].vertex_index].co
            if abs(n.z) > 0.5: uv.data[li].uv = (p.x * 3.2 + p.y * 0.6, p.y * 3.2)
            elif abs(n.x) > 0.5: uv.data[li].uv = (p.y * 3.2, p.z * 6.0)
            else: uv.data[li].uv = (p.x * 3.2, p.z * 6.0)
    return me

def make_ingot(name, mats, coll, loc, rot_z=0.0, quality='B'):
    me = make_ingot_mesh(name)
    if 'OxidizedPreview' in name:
        mat = mats.get('copper_oxidized_preview', mats.get('copper'))
    elif 'Copper' in name:
        mat = mats['copper']
    elif 'Iron' in name:
        mat = mats['iron']
    elif 'MildSteel' in name:
        mat = mats['steel']
    else:
        mat = mats['alu']
    me.materials.append(mat)
    ob = bpy.data.objects.new(name, me); coll.objects.link(ob)
    mod = ob.modifiers.new('Bevel', 'BEVEL'); mod.width = 0.0075 if quality != 'C' else 0.0085
    mod.segments = 3 if quality != 'C' else 4; mod.limit_method = 'ANGLE'; mod.angle_limit = math.radians(25)
    try: mod.harden_normals = True
    except Exception: pass
    bpy.context.view_layer.objects.active = ob; ob.select_set(True)
    bpy.ops.object.modifier_apply(modifier=mod.name); ob.select_set(False)
    try: me.set_sharp_from_angle(angle=math.radians(34))
    except Exception: pass
    for p in me.polygons: p.use_smooth = True
    # weighted normals for crisp bevel highlights
    try:
        wn = ob.modifiers.new('WeightedNormal', 'WEIGHTED_NORMAL'); wn.keep_sharp = True; wn.weight = 50
        bpy.context.view_layer.objects.active = ob; ob.select_set(True)
        bpy.ops.object.modifier_apply(modifier=wn.name); ob.select_set(False)
    except Exception:
        pass
    ob.location = loc
    ob.rotation_euler = (0.0, 0.0, math.radians(rot_z))
    return ob

def make_metal_materials(quality):
    C = (quality == 'C')
    # B/C experimental PBR overrides; owner MaterialId identity kept, no physics changed.
    mats = {}
    if not C:
        mats['copper'] = L.make_metal_material('RD3_Cu_B', (0.82, 0.235, 0.080), 0.22, 1.0,
                                               normal_map='metal_hammered_normal.png', normal_strength=0.38,
                                               normal_scale=11.0, rough_var=0.045, coat=0.15,
                                               tint_noise=0.20, noise_color=(0.55, 0.17, 0.060))
        mats['iron'] = L.make_metal_material('RD3_Fe_B', (0.20, 0.18, 0.165), 0.42, 1.0,
                                             normal_map='metal_hammered_normal.png', normal_strength=0.55,
                                             normal_scale=9.0, rough_var=0.07, tint_noise=0.25, noise_color=(0.12, 0.11, 0.105))
        mats['steel'] = L.make_metal_material('RD3_Steel_B', (0.43, 0.44, 0.45), 0.25, 1.0,
                                              normal_map='metal_brushed_normal.png', normal_strength=0.40,
                                              normal_scale=12.0, rough_map='metal_brushed_rough.png')
        mats['alu'] = L.make_metal_material('RD3_Alu_B', (0.69, 0.70, 0.71), 0.21, 1.0,
                                            normal_map='metal_cast_normal.png', normal_strength=0.28,
                                            normal_scale=13.0, rough_var=0.035, coat=0.14)
    else:
        mats['copper'] = make_metal_c('RD3_Cu_C', (0.84, 0.225, 0.072), 0.20, 1.0,
                                     'metal_hammered_normal.png', 0.62, 12.0, 0.055, 0.20,
                                     (0.56, 0.165, 0.055), 0.26, 'metal_grain_rough.png')
        mats['iron'] = make_metal_c('RD3_Fe_C', (0.185, 0.165, 0.15), 0.38, 1.0,
                                    'metal_hammered_normal.png', 0.85, 10.0, 0.085, 0.0,
                                    (0.11, 0.10, 0.095), 0.30, 'metal_grain_rough.png')
        mats['steel'] = make_metal_c('RD3_Steel_C', (0.44, 0.445, 0.45), 0.22, 1.0,
                                     'metal_brushed_normal.png', 0.55, 14.0, 0.045, 0.10,
                                     (0.36, 0.365, 0.37), 0.12, 'metal_brushed_rough.png')
        mats['alu'] = make_metal_c('RD3_Alu_C', (0.71, 0.718, 0.725), 0.18, 1.0,
                                   'metal_cast_normal.png', 0.40, 15.0, 0.035, 0.18,
                                   (0.62, 0.63, 0.64), 0.18, 'metal_cast_normal.png')
    # PREVIEW_ONLY copper patina material for extra state sample (not a simulation)
    m = bpy.data.materials.new('RD3_Cu_Oxidized_PREVIEW'); m.use_nodes = True
    nt = m.node_tree
    for n in list(nt.nodes): nt.nodes.remove(n)
    out = L._n(nt, 'ShaderNodeOutputMaterial', 620, 0)
    bsdf = L._n(nt, 'ShaderNodeBsdfPrincipled', 240, 20)
    L._set(bsdf, 'Metallic', 0.04); L._set(bsdf, 'Roughness', 0.88); L._set(bsdf, 'Specular IOR Level', 0.22)
    tc = L._n(nt, 'ShaderNodeTexCoord', -980, 0)
    mp = L._n(nt, 'ShaderNodeMapping', -760, 0); mp.inputs['Scale'].default_value = (2.8, 2.8, 2.8)
    nt.links.new(tc.outputs['Object'], mp.inputs['Vector'])
    pat = L._n(nt, 'ShaderNodeTexImage', -520, 180); pat.image = L.load_image('copper_patina_mask.png', False)
    nt.links.new(mp.outputs['Vector'], pat.inputs['Vector'])
    noise = L._n(nt, 'ShaderNodeTexNoise', -520, 420); noise.inputs['Scale'].default_value = 7.0; noise.inputs['Detail'].default_value = 5.0
    nt.links.new(tc.outputs['Object'], noise.inputs['Vector'])
    ramp = L._n(nt, 'ShaderNodeValToRGB', -260, 380)
    ramp.color_ramp.elements[0].position = 0.38; ramp.color_ramp.elements[0].color = (0.0, 0.0, 0.0, 1)
    ramp.color_ramp.elements[1].position = 0.62; ramp.color_ramp.elements[1].color = (1, 1, 1, 1)
    nt.links.new(noise.outputs['Fac'], ramp.inputs['Fac'])
    cmask = L._n(nt, 'ShaderNodeMath', -260, 240, operation='MAXIMUM')
    nt.links.new(pat.outputs['Color'], cmask.inputs[0]); nt.links.new(ramp.outputs['Color'], cmask.inputs[1])
    mx = L._n(nt, 'ShaderNodeMixRGB', -20, 180); mx.blend_type = 'MIX'
    mx.inputs['Color1'].default_value = (0.095, 0.028, 0.011, 1)
    mx.inputs['Color2'].default_value = (0.010, 0.052, 0.038, 1)
    nt.links.new(cmask.outputs[0], mx.inputs['Fac'])
    nt.links.new(mx.outputs['Color'], bsdf.inputs['Base Color'])
    nm = L._n(nt, 'ShaderNodeTexImage', -520, -240); nm.image = L.load_image('metal_hammered_normal.png', False)
    mp2 = L._n(nt, 'ShaderNodeMapping', -760, -240); mp2.inputs['Scale'].default_value = (10, 10, 10)
    nt.links.new(tc.outputs['Object'], mp2.inputs['Vector']); nt.links.new(mp2.outputs['Vector'], nm.inputs['Vector'])
    nmap = L._n(nt, 'ShaderNodeNormalMap', -260, -240); nmap.inputs['Strength'].default_value = 0.55
    nt.links.new(nm.outputs['Color'], nmap.inputs['Color']); nt.links.new(nmap.outputs['Normal'], bsdf.inputs['Normal'])
    nt.links.new(bsdf.outputs['BSDF'], out.inputs['Surface'])
    mats['copper_oxidized_preview'] = m
    return mats

def make_metal_c(name, base, rough, metallic, normal_map, normal_strength, normal_scale, rough_var,
                 coat, noise_color, tint_noise, rough_map):
    m = bpy.data.materials.new(name); m.use_nodes = True
    m.use_backface_culling = True
    nt = m.node_tree
    for n in list(nt.nodes): nt.nodes.remove(n)
    out = L._n(nt, 'ShaderNodeOutputMaterial', 720, 0)
    bsdf = L._n(nt, 'ShaderNodeBsdfPrincipled', 360, 20)
    L._set(bsdf, 'Base Color', (*base, 1.0)); L._set(bsdf, 'Metallic', metallic)
    L._set(bsdf, 'Roughness', rough); L._set(bsdf, 'Specular IOR Level', 0.5)
    L._set(bsdf, 'Coat Weight', coat); L._set(bsdf, 'Coat Roughness', 0.06)
    tc = L._n(nt, 'ShaderNodeTexCoord', -1100, 0)
    obj = tc.outputs['Object']
    # micro normal
    mp = L._n(nt, 'ShaderNodeMapping', -860, -200); mp.inputs['Scale'].default_value = (normal_scale, normal_scale, normal_scale)
    nt.links.new(obj, mp.inputs['Vector'])
    nm = L._n(nt, 'ShaderNodeTexImage', -620, -200); nm.image = L.load_image(normal_map, False)
    nt.links.new(mp.outputs['Vector'], nm.inputs['Vector'])
    nmap = L._n(nt, 'ShaderNodeNormalMap', -360, -200); nmap.inputs['Strength'].default_value = normal_strength
    nt.links.new(nm.outputs['Color'], nmap.inputs['Color'])
    nt.links.new(nmap.outputs['Normal'], bsdf.inputs['Normal'])
    # roughness variation: tex + noise + edge wear (Geometry Pointiness)
    mp2 = L._n(nt, 'ShaderNodeMapping', -860, 160); mp2.inputs['Scale'].default_value = (normal_scale, normal_scale, 1.0)
    nt.links.new(obj, mp2.inputs['Vector'])
    rm = L._n(nt, 'ShaderNodeTexImage', -620, 160); rm.image = L.load_image(rough_map, False)
    nt.links.new(mp2.outputs['Vector'], rm.inputs['Vector'])
    noise = L._n(nt, 'ShaderNodeTexNoise', -860, 420); noise.inputs['Scale'].default_value = 5.5; noise.inputs['Detail'].default_value = 5.0
    nt.links.new(obj, noise.inputs['Vector'])
    mix_r = L._n(nt, 'ShaderNodeMixRGB', -360, 160); mix_r.blend_type = 'MIX'; mix_r.inputs['Fac'].default_value = 0.45
    mix_r.inputs['Color1'].default_value = (rough, rough, rough, 1)
    nt.links.new(rm.outputs['Color'], mix_r.inputs['Color2'])
    geom = L._n(nt, 'ShaderNodeNewGeometry', -860, -460)
    ramp_e = L._n(nt, 'ShaderNodeValToRGB', -620, -460)
    ramp_e.color_ramp.elements[0].position = 0.50; ramp_e.color_ramp.elements[0].color = (0, 0, 0, 1)
    ramp_e.color_ramp.elements[1].position = 0.62; ramp_e.color_ramp.elements[1].color = (1, 1, 1, 1)
    nt.links.new(geom.outputs['Pointiness'], ramp_e.inputs['Fac'])
    edge_mix = L._n(nt, 'ShaderNodeMixRGB', -120, 160); edge_mix.blend_type = 'MIX'
    edge_mix.inputs['Color2'].default_value = (max(0.02, rough - 0.11),) * 3 + (1,)
    nt.links.new(ramp_e.outputs['Color'], edge_mix.inputs['Fac'])
    nt.links.new(mix_r.outputs['Color'], edge_mix.inputs['Color1'])
    nt.links.new(edge_mix.outputs['Color'], bsdf.inputs['Roughness'])
    # color variation + edge brightening
    ramp_c = L._n(nt, 'ShaderNodeValToRGB', -620, 420)
    ramp_c.color_ramp.elements[0].position = 0.32; ramp_c.color_ramp.elements[0].color = (*base, 1)
    ramp_c.color_ramp.elements[1].position = 0.70; ramp_c.color_ramp.elements[1].color = (*noise_color, 1)
    nt.links.new(noise.outputs['Fac'], ramp_c.inputs['Fac'])
    mix_c = L._n(nt, 'ShaderNodeMixRGB', -300, 360); mix_c.blend_type = 'MIX'; mix_c.inputs['Fac'].default_value = tint_noise
    mix_c.inputs['Color1'].default_value = (*base, 1)
    nt.links.new(ramp_c.outputs['Color'], mix_c.inputs['Color2'])
    edge_c = L._n(nt, 'ShaderNodeMixRGB', -40, 360); edge_c.blend_type = 'MIX'
    edge_c.inputs['Color2'].default_value = (min(1.0, base[0] * 1.08 + 0.03), min(1.0, base[1] * 1.08 + 0.03), min(1.0, base[2] * 1.08 + 0.03), 1)
    nt.links.new(ramp_e.outputs['Color'], edge_c.inputs['Fac'])
    nt.links.new(mix_c.outputs['Color'], edge_c.inputs['Color1'])
    nt.links.new(edge_c.outputs['Color'], bsdf.inputs['Base Color'])
    nt.links.new(bsdf.outputs['BSDF'], out.inputs['Surface'])
    return m
