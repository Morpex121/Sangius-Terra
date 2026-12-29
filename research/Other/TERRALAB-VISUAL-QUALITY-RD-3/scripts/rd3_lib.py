# TERRALAB-VISUAL-QUALITY-RD-3: shared Blender helpers/materials/textures.
import bpy, bmesh, math, os, random
from mathutils import Vector, Matrix, Quaternion

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
TEX = os.path.join(ROOT, 'textures')
TEX_FILES = [f for f in os.listdir(TEX) if f.lower().endswith('.png')] if os.path.isdir(TEX) else []

def reset_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)

def new_col(name):
    c = bpy.data.collections.new(name)
    bpy.context.scene.collection.children.link(c)
    return c

def load_image(name, color=True):
    p = os.path.join(TEX, name)
    img = bpy.data.images.get(name)
    if img is None:
        img = bpy.data.images.load(p, check_existing=True)
    try:
        img.colorspace_settings.name = 'sRGB' if color else 'Non-Color'
    except Exception:
        pass
    return img

def _n(nt, kind, x, y, **props):
    n = nt.nodes.new(kind)
    n.location = (x, y)
    for k, v in props.items():
        try:
            setattr(n, k, v)
        except Exception:
            try:
                n.inputs[k].default_value = v
            except Exception:
                pass
    return n

def _set(bsdf, key, val):
    try:
        bsdf.inputs[key].default_value = val
    except Exception:
        pass

def make_bark_material(name, base_name, normal_name, rough_name, normal_strength=1.0,
                       rough_mul=1.0, moss_at_base=True, uv_scale=(1.0, 1.0), tint=(1, 1, 1)):
    m = bpy.data.materials.new(name); m.use_nodes = True
    m.use_backface_culling = True
    nt = m.node_tree
    for n in list(nt.nodes): nt.nodes.remove(n)
    out = _n(nt, 'ShaderNodeOutputMaterial', 520, 0)
    bsdf = _n(nt, 'ShaderNodeBsdfPrincipled', 180, 20)
    _set(bsdf, 'Metallic', 0.0); _set(bsdf, 'Specular IOR Level', 0.45)
    tex = _n(nt, 'ShaderNodeTexCoord', -980, 0)
    mp = _n(nt, 'ShaderNodeMapping', -760, 0)
    mp.inputs['Scale'].default_value = (uv_scale[0], uv_scale[1], 1.0)
    nt.links.new(tex.outputs['UV'], mp.inputs['Vector'])
    bc = _n(nt, 'ShaderNodeTexImage', -520, 160); bc.image = load_image(base_name, True)
    nm = _n(nt, 'ShaderNodeTexImage', -520, -160); nm.image = load_image(normal_name, False)
    rg = _n(nt, 'ShaderNodeTexImage', -520, -440); rg.image = load_image(rough_name, False)
    nt.links.new(mp.outputs['Vector'], bc.inputs['Vector'])
    nt.links.new(mp.outputs['Vector'], nm.inputs['Vector'])
    nt.links.new(mp.outputs['Vector'], rg.inputs['Vector'])
    col_in = bc.outputs['Color']
    if tint != (1, 1, 1):
        mul = _n(nt, 'ShaderNodeMixRGB', -280, 160); mul.blend_type = 'MULTIPLY'
        mul.inputs['Fac'].default_value = 1.0; mul.inputs['Color2'].default_value = (*tint, 1)
        nt.links.new(col_in, mul.inputs['Color1'])
        col_in = mul.outputs['Color']
    if moss_at_base:
        sep = _n(nt, 'ShaderNodeSeparateXYZ', -760, 320)
        nt.links.new(tex.outputs['Object'], sep.inputs['Vector'])
        mr = _n(nt, 'ShaderNodeMapRange', -520, 360)
        mr.inputs['From Min'].default_value = 0.03; mr.inputs['From Max'].default_value = 0.85
        mr.inputs['To Min'].default_value = 1.0; mr.inputs['To Max'].default_value = 0.0
        nt.links.new(sep.outputs['Z'], mr.inputs['Value'])
        noise = _n(nt, 'ShaderNodeTexNoise', -760, 560); noise.inputs['Scale'].default_value = 5.5; noise.inputs['Detail'].default_value = 4.0
        nt.links.new(tex.outputs['Object'], noise.inputs['Vector'])
        mult = _n(nt, 'ShaderNodeMath', -320, 380, operation='MULTIPLY')
        nt.links.new(mr.outputs['Result'], mult.inputs[0]); nt.links.new(noise.outputs['Fac'], mult.inputs[1])
        ramp = _n(nt, 'ShaderNodeValToRGB', -120, 420)
        ramp.color_ramp.elements[0].position = 0.15; ramp.color_ramp.elements[0].color = (0.0, 0.0, 0.0, 1)
        ramp.color_ramp.elements[1].position = 0.55; ramp.color_ramp.elements[1].color = (1.0, 1.0, 1.0, 1)
        nt.links.new(mult.outputs[0], ramp.inputs['Fac'])
        moss = _n(nt, 'ShaderNodeMixRGB', 0, 160); moss.blend_type = 'MIX'
        moss.inputs['Color2'].default_value = (0.055, 0.095, 0.035, 1)
        nt.links.new(ramp.outputs['Color'], moss.inputs['Fac'])
        nt.links.new(col_in, moss.inputs['Color1'])
        col_in = moss.outputs['Color']
    nt.links.new(col_in, bsdf.inputs['Base Color'])
    nmap = _n(nt, 'ShaderNodeNormalMap', -260, -160)
    nmap.inputs['Strength'].default_value = normal_strength
    nt.links.new(nm.outputs['Color'], nmap.inputs['Color'])
    nt.links.new(nmap.outputs['Normal'], bsdf.inputs['Normal'])
    rmul = _n(nt, 'ShaderNodeMath', -260, -440, operation='MULTIPLY')
    rmul.inputs[1].default_value = rough_mul
    nt.links.new(rg.outputs['Color'], rmul.inputs[0])
    nt.links.new(rmul.outputs[0], bsdf.inputs['Roughness'])
    nt.links.new(bsdf.outputs['BSDF'], out.inputs['Surface'])
    return m

def make_leaf_material(name, atlas_name, tint=(1, 1, 1), translucency=0.26, roughness=0.68,
                       alpha_threshold=0.42, use_leaf_tint_attr=True, spec=0.35):
    m = bpy.data.materials.new(name); m.use_nodes = True
    m.use_backface_culling = False
    nt = m.node_tree
    for n in list(nt.nodes): nt.nodes.remove(n)
    out = _n(nt, 'ShaderNodeOutputMaterial', 760, 0)
    tcoord = _n(nt, 'ShaderNodeTexCoord', -900, 0)
    img = _n(nt, 'ShaderNodeTexImage', -640, 120); img.image = load_image(atlas_name, True)
    img.extension = 'CLIP'
    nt.links.new(tcoord.outputs['UV'], img.inputs['Vector'])
    col = img.outputs['Color']
    if use_leaf_tint_attr:
        attr = _n(nt, 'ShaderNodeAttribute', -640, 380); attr.attribute_name = 'LeafTint'
        mul = _n(nt, 'ShaderNodeMixRGB', -380, 220); mul.blend_type = 'MULTIPLY'; mul.inputs['Fac'].default_value = 1.0
        nt.links.new(col, mul.inputs['Color1']); nt.links.new(attr.outputs['Color'], mul.inputs['Color2'])
        col = mul.outputs['Color']
    tmul = _n(nt, 'ShaderNodeMixRGB', -140, 220); tmul.blend_type = 'MULTIPLY'; tmul.inputs['Fac'].default_value = 1.0
    tmul.inputs['Color2'].default_value = (tint[0], tint[1], tint[2], 1)
    nt.links.new(col, tmul.inputs['Color1'])
    col_t = tmul.outputs['Color']
    bsdf = _n(nt, 'ShaderNodeBsdfPrincipled', 120, 160)
    _set(bsdf, 'Roughness', roughness); _set(bsdf, 'Metallic', 0.0); _set(bsdf, 'Specular IOR Level', spec)
    _set(bsdf, 'Sheen Weight', 0.0)
    nt.links.new(col_t, bsdf.inputs['Base Color'])
    trans = _n(nt, 'ShaderNodeBsdfTranslucent', 120, -160)
    warm = _n(nt, 'ShaderNodeMixRGB', -140, -120); warm.blend_type = 'MULTIPLY'; warm.inputs['Fac'].default_value = 1.0
    warm.inputs['Color2'].default_value = (1.16, 1.12, 0.82, 1)
    nt.links.new(col_t, warm.inputs['Color1'])
    nt.links.new(warm.outputs['Color'], trans.inputs['Color'])
    mixl = _n(nt, 'ShaderNodeMixShader', 340, 40)
    mixl.inputs['Fac'].default_value = translucency
    nt.links.new(bsdf.outputs['BSDF'], mixl.inputs[1]); nt.links.new(trans.outputs['BSDF'], mixl.inputs[2])
    alpha = img.outputs['Alpha']
    gt = _n(nt, 'ShaderNodeMath', -140, -360, operation='GREATER_THAN')
    gt.inputs[1].default_value = alpha_threshold
    nt.links.new(alpha, gt.inputs[0])
    transp = _n(nt, 'ShaderNodeBsdfTransparent', 340, -220)
    mixa = _n(nt, 'ShaderNodeMixShader', 560, 0)
    nt.links.new(gt.outputs[0], mixa.inputs['Fac'])
    nt.links.new(transp.outputs['BSDF'], mixa.inputs[1]); nt.links.new(mixl.outputs['Shader'], mixa.inputs[2])
    nt.links.new(mixa.outputs['Shader'], out.inputs['Surface'])
    return m

def make_ground_material(name, soil_base, soil_norm, moss_base, moss_norm, uv_scale=1.0, rough=0.88,
                         normal_strength=1.0):
    m = bpy.data.materials.new(name); m.use_nodes = True
    m.use_backface_culling = True
    nt = m.node_tree
    for n in list(nt.nodes): nt.nodes.remove(n)
    out = _n(nt, 'ShaderNodeOutputMaterial', 620, 0)
    bsdf = _n(nt, 'ShaderNodeBsdfPrincipled', 280, 20)
    _set(bsdf, 'Metallic', 0.0); _set(bsdf, 'Roughness', rough); _set(bsdf, 'Specular IOR Level', 0.25)
    tc = _n(nt, 'ShaderNodeTexCoord', -1100, 0)
    mp = _n(nt, 'ShaderNodeMapping', -900, 0)
    mp.inputs['Scale'].default_value = (uv_scale, uv_scale, 1.0)
    nt.links.new(tc.outputs['UV'], mp.inputs['Vector'])
    sb = _n(nt, 'ShaderNodeTexImage', -660, 240); sb.image = load_image(soil_base, True)
    sn = _n(nt, 'ShaderNodeTexImage', -660, -60); sn.image = load_image(soil_norm, False)
    mb = _n(nt, 'ShaderNodeTexImage', -660, -360); mb.image = load_image(moss_base, True)
    mn = _n(nt, 'ShaderNodeTexImage', -660, -660); mn.image = load_image(moss_norm, False)
    for im in (sb, sn, mb, mn):
        nt.links.new(mp.outputs['Vector'], im.inputs['Vector'])
    attr = _n(nt, 'ShaderNodeVertexColor', -660, 560); attr.layer_name = 'GroundMask'
    sep = _n(nt, 'ShaderNodeSeparateColor', -440, 560)
    nt.links.new(attr.outputs['Color'], sep.inputs['Color'])
    # mask R: 1=soil, 0=moss
    cmix = _n(nt, 'ShaderNodeMixRGB', -360, 180); cmix.blend_type = 'MIX'
    nt.links.new(sep.outputs['Red'], cmix.inputs['Fac'])
    nt.links.new(mb.outputs['Color'], cmix.inputs['Color1']); nt.links.new(sb.outputs['Color'], cmix.inputs['Color2'])
    # macro variation
    noise = _n(nt, 'ShaderNodeTexNoise', -660, 760); noise.inputs['Scale'].default_value = 0.35; noise.inputs['Detail'].default_value = 4.0
    nt.links.new(tc.outputs['Object'], noise.inputs['Vector'])
    cmul = _n(nt, 'ShaderNodeMixRGB', -100, 180); cmul.blend_type = 'MULTIPLY'; cmul.inputs['Fac'].default_value = 0.45
    cmul.inputs['Color2'].default_value = (0.62, 0.62, 0.58, 1)
    nt.links.new(cmix.outputs['Color'], cmul.inputs['Color1'])
    nscale = _n(nt, 'ShaderNodeMath', -440, 760, operation='MULTIPLY'); nscale.inputs[1].default_value = 0.55
    nt.links.new(noise.outputs['Fac'], nscale.inputs[0])
    nmacro = _n(nt, 'ShaderNodeMixRGB', -100, 340); nmacro.blend_type = 'MIX'
    nmacro.inputs['Color1'].default_value = (0.55, 0.55, 0.55, 1)
    nt.links.new(nscale.outputs[0], nmacro.inputs['Fac'])
    nt.links.new(cmul.outputs['Color'], nmacro.inputs['Color2'])
    # keep color intensity sane: mix original cmix with cmul
    nt.links.new(cmul.outputs['Color'], bsdf.inputs['Base Color'])
    nmix = _n(nt, 'ShaderNodeMixRGB', -360, -240); nmix.blend_type = 'MIX'
    nt.links.new(sep.outputs['Red'], nmix.inputs['Fac'])
    nt.links.new(mn.outputs['Color'], nmix.inputs['Color1']); nt.links.new(sn.outputs['Color'], nmix.inputs['Color2'])
    nmap = _n(nt, 'ShaderNodeNormalMap', -80, -240); nmap.inputs['Strength'].default_value = normal_strength
    nt.links.new(nmix.outputs['Color'], nmap.inputs['Color'])
    nt.links.new(nmap.outputs['Normal'], bsdf.inputs['Normal'])
    nt.links.new(bsdf.outputs['BSDF'], out.inputs['Surface'])
    return m

def make_rock_material(name, base='rock_basecolor.png', normal='rock_normal.png', moss_base='ground_moss_basecolor.png',
                       moss_normal='ground_moss_normal.png', uv_scale=1.0, normal_strength=1.0):
    m = bpy.data.materials.new(name); m.use_nodes = True
    m.use_backface_culling = True
    nt = m.node_tree
    for n in list(nt.nodes): nt.nodes.remove(n)
    out = _n(nt, 'ShaderNodeOutputMaterial', 620, 0)
    bsdf = _n(nt, 'ShaderNodeBsdfPrincipled', 260, 20)
    _set(bsdf, 'Metallic', 0.0); _set(bsdf, 'Roughness', 0.82); _set(bsdf, 'Specular IOR Level', 0.3)
    tc = _n(nt, 'ShaderNodeTexCoord', -980, 0)
    mp = _n(nt, 'ShaderNodeMapping', -780, 0); mp.inputs['Scale'].default_value = (uv_scale, uv_scale, 1.0)
    nt.links.new(tc.outputs['UV'], mp.inputs['Vector'])
    rb = _n(nt, 'ShaderNodeTexImage', -560, 200); rb.image = load_image(base, True)
    rn = _n(nt, 'ShaderNodeTexImage', -560, -80); rn.image = load_image(normal, False)
    mb = _n(nt, 'ShaderNodeTexImage', -560, -360); mb.image = load_image(moss_base, True)
    mn = _n(nt, 'ShaderNodeTexImage', -560, -640); mn.image = load_image(moss_normal, False)
    for im in (rb, rn, mb, mn): nt.links.new(mp.outputs['Vector'], im.inputs['Vector'])
    attr = _n(nt, 'ShaderNodeVertexColor', -560, 560); attr.layer_name = 'MossMask'
    sep = _n(nt, 'ShaderNodeSeparateColor', -360, 560); nt.links.new(attr.outputs['Color'], sep.inputs['Color'])
    cmix = _n(nt, 'ShaderNodeMixRGB', -260, 180); cmix.blend_type = 'MIX'
    nt.links.new(sep.outputs['Red'], cmix.inputs['Fac'])
    nt.links.new(rb.outputs['Color'], cmix.inputs['Color1']); nt.links.new(mb.outputs['Color'], cmix.inputs['Color2'])
    nt.links.new(cmix.outputs['Color'], bsdf.inputs['Base Color'])
    nmix = _n(nt, 'ShaderNodeMixRGB', -260, -260); nmix.blend_type = 'MIX'
    nt.links.new(sep.outputs['Red'], nmix.inputs['Fac'])
    nt.links.new(rn.outputs['Color'], nmix.inputs['Color1']); nt.links.new(mn.outputs['Color'], nmix.inputs['Color2'])
    nmap = _n(nt, 'ShaderNodeNormalMap', 0, -260); nmap.inputs['Strength'].default_value = normal_strength
    nt.links.new(nmix.outputs['Color'], nmap.inputs['Color'])
    nt.links.new(nmap.outputs['Normal'], bsdf.inputs['Normal'])
    nt.links.new(bsdf.outputs['BSDF'], out.inputs['Surface'])
    return m

def make_metal_material(name, base_linear, rough, metallic=1.0, normal_map=None, normal_strength=0.6,
                        normal_scale=8.0, rough_map=None, rough_var=0.0, coat=0.0,
                        tint_noise=0.0, noise_color=None, edge_rough=0.0):
    m = bpy.data.materials.new(name); m.use_nodes = True
    m.use_backface_culling = True
    nt = m.node_tree
    for n in list(nt.nodes): nt.nodes.remove(n)
    out = _n(nt, 'ShaderNodeOutputMaterial', 640, 0)
    bsdf = _n(nt, 'ShaderNodeBsdfPrincipled', 280, 20)
    _set(bsdf, 'Base Color', (base_linear[0], base_linear[1], base_linear[2], 1.0))
    _set(bsdf, 'Metallic', metallic); _set(bsdf, 'Roughness', rough); _set(bsdf, 'Specular IOR Level', 0.5)
    _set(bsdf, 'Coat Weight', coat); _set(bsdf, 'Coat Roughness', 0.08)
    tc = _n(nt, 'ShaderNodeTexCoord', -900, 0)
    obj = tc.outputs['Object']
    if normal_map:
        mp = _n(nt, 'ShaderNodeMapping', -680, -160); mp.inputs['Scale'].default_value = (normal_scale, normal_scale, normal_scale)
        nt.links.new(obj, mp.inputs['Vector'])
        nm = _n(nt, 'ShaderNodeTexImage', -460, -160); nm.image = load_image(normal_map, False)
        nt.links.new(mp.outputs['Vector'], nm.inputs['Vector'])
        nmap = _n(nt, 'ShaderNodeNormalMap', -200, -160); nmap.inputs['Strength'].default_value = normal_strength
        nt.links.new(nm.outputs['Color'], nmap.inputs['Color'])
        nt.links.new(nmap.outputs['Normal'], bsdf.inputs['Normal'])
    if rough_var > 0.0:
        noise = _n(nt, 'ShaderNodeTexNoise', -680, 220); noise.inputs['Scale'].default_value = 14.0; noise.inputs['Detail'].default_value = 4.0
        nt.links.new(obj, noise.inputs['Vector'])
        mr = _n(nt, 'ShaderNodeMapRange', -440, 220)
        mr.inputs['From Min'].default_value = 0.25; mr.inputs['From Max'].default_value = 0.75
        mr.inputs['To Min'].default_value = max(0.02, rough - rough_var); mr.inputs['To Max'].default_value = rough + rough_var
        nt.links.new(noise.outputs['Fac'], mr.inputs['Value'])
        nt.links.new(mr.outputs['Result'], bsdf.inputs['Roughness'])
    elif rough_map:
        mp2 = _n(nt, 'ShaderNodeMapping', -680, 220); mp2.inputs['Scale'].default_value = (normal_scale, normal_scale, 1.0)
        nt.links.new(obj, mp2.inputs['Vector'])
        rm = _n(nt, 'ShaderNodeTexImage', -460, 220); rm.image = load_image(rough_map, False)
        nt.links.new(mp2.outputs['Vector'], rm.inputs['Vector'])
        nt.links.new(rm.outputs['Color'], bsdf.inputs['Roughness'])
    if tint_noise > 0.0 and noise_color:
        noise = _n(nt, 'ShaderNodeTexNoise', -680, 460); noise.inputs['Scale'].default_value = 6.0; noise.inputs['Detail'].default_value = 4.0
        nt.links.new(obj, noise.inputs['Vector'])
        ramp = _n(nt, 'ShaderNodeValToRGB', -460, 460)
        ramp.color_ramp.elements[0].position = 0.35; ramp.color_ramp.elements[0].color = (base_linear[0], base_linear[1], base_linear[2], 1)
        ramp.color_ramp.elements[1].position = 0.68; ramp.color_ramp.elements[1].color = (noise_color[0], noise_color[1], noise_color[2], 1)
        nt.links.new(noise.outputs['Fac'], ramp.inputs['Fac'])
        mix = _n(nt, 'ShaderNodeMixRGB', -180, 360); mix.blend_type = 'MIX'; mix.inputs['Fac'].default_value = tint_noise
        mix.inputs['Color1'].default_value = (base_linear[0], base_linear[1], base_linear[2], 1)
        nt.links.new(ramp.outputs['Color'], mix.inputs['Color2'])
        nt.links.new(mix.outputs['Color'], bsdf.inputs['Base Color'])
    nt.links.new(bsdf.outputs['BSDF'], out.inputs['Surface'])
    return m

def make_flat_material(name, color, rough=0.8, metallic=0.0, two_sided=False, noise_scale=0.0):
    m = bpy.data.materials.new(name); m.use_nodes = True
    m.use_backface_culling = not two_sided
    nt = m.node_tree
    bsdf = nt.nodes.get('Principled BSDF')
    _set(bsdf, 'Base Color', (color[0], color[1], color[2], 1.0))
    _set(bsdf, 'Roughness', rough); _set(bsdf, 'Metallic', metallic)
    return m
