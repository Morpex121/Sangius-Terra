# TERRALAB-VISUAL-MATERIAL-TRIAL-1: owner material parameters + BLENDER_APPROXIMATION
# evaluation. Values come from material_ue_dump.json (real UE 5.8 headless load)
# and the existing author scripts (M_ST_Grove* HLSL formulas).
import math

# ---------------------------------------------------------------- owner parameters (linear)
# Source: Game/docs/TERRALAB-VISUAL-MATERIAL-TRIAL-1/material_ue_dump.json
OWNER = {
    'MI_ST_Copper': {'parent': 'M_ST_GroveMineral', 'tint': (0.78, 0.32, 0.10),
                     'roughness': 0.26, 'metallic': 0.70, 'fill': 0.14,
                     'cut': 0.0, 'damage': 0.0, 'oxidation': 0.0, 'two_sided': False},
    'MI_ST_Iron': {'parent': 'M_ST_Master', 'tint': (0.69014, 0.72292, 0.73838),
                   'roughness': 0.37258, 'metallic': 1.0, 'fill': 0.0, 'two_sided': False},
    'MI_ST_MildSteel': {'parent': 'M_ST_Master', 'tint': (0.74216, 0.77065, 0.78795),
                        'roughness': 0.34850, 'metallic': 1.0, 'fill': 0.0, 'two_sided': False},
    'MI_ST_Aluminium': {'parent': 'M_ST_Master', 'tint': (0.64232, 0.66966, 0.68814),
                        'roughness': 0.37556, 'metallic': 1.0, 'fill': 0.0, 'two_sided': False},
    'MI_ST_Acacia': {'parent': 'M_ST_GroveBark', 'tint': (0.048, 0.031, 0.021),
                     'roughness': 0.62, 'metallic': 0.0, 'fill': 0.32, 'two_sided': False},
    'MI_ST_Alder': {'parent': 'M_ST_Master', 'tint': (0.42615, 0.27995, 0.20680),
                    'roughness': 0.80237, 'metallic': 0.0, 'fill': 0.0, 'two_sided': False},
    'MI_ST_Leafcrown': {'parent': 'M_ST_GroveCanopy', 'tint': (0.032, 0.078, 0.026),
                        'roughness': 0.74, 'metallic': 0.0, 'fill': 0.55, 'two_sided': True},
    'MI_ST_Loam': {'parent': 'M_ST_GroveMeadow', 'tint': (0.049, 0.082, 0.021),
                   'roughness': 0.61138, 'metallic': 0.0, 'fill': 0.85, 'two_sided': False},
    'MI_ST_GroveGrass': {'parent': 'M_ST_GroveFoliage', 'tint': (0.016, 0.045, 0.012),
                         'accent': (0.040, 0.085, 0.020), 'roughness': 0.86,
                         'metallic': 0.0, 'fill': 0.25, 'two_sided': True},
    'MI_ST_GroveFlower': {'parent': 'M_ST_GroveFoliage', 'tint': (0.030, 0.045, 0.012),
                          'accent': (0.145, 0.085, 0.015), 'roughness': 0.80,
                          'metallic': 0.0, 'fill': 0.25, 'two_sided': True},
    'MI_ST_GroveBush': {'parent': 'M_ST_GroveFoliage', 'tint': (0.010, 0.030, 0.016),
                        'accent': (0.022, 0.060, 0.024), 'roughness': 0.90,
                        'metallic': 0.0, 'fill': 0.25, 'two_sided': True},
    # Existing saved PREVIEW_ONLY material instance (parent M_ST_GroveMineral)
    'MI_PREVIEW_Oxidation_Copper': {'parent': 'M_ST_GroveMineral', 'tint': (0.78, 0.32, 0.10),
                                    'roughness': 0.38, 'metallic': 0.40, 'fill': 0.14,
                                    'cut': 0.0, 'damage': 0.0, 'oxidation': 0.9,
                                    'two_sided': False},
}

# EXPERIMENT: copy/instance-only visual overrides (never saved to owner assets)
EXPERIMENT = {
    'MI_ST_Alder': {'tint': (0.052, 0.036, 0.026), 'roughness': 0.66, 'metallic': 0.0},
    'MI_ST_Leafcrown': {'tint': (0.040, 0.092, 0.034), 'roughness': 0.70, 'metallic': 0.0},
    'MI_ST_Copper': {'tint': (0.78, 0.32, 0.10), 'roughness': 0.22, 'metallic': 0.85},
    'MI_ST_Iron': {'tint': (0.290, 0.260, 0.240), 'roughness': 0.46, 'metallic': 1.0},
    'MI_ST_MildSteel': {'tint': (0.560, 0.590, 0.630), 'roughness': 0.27, 'metallic': 1.0},
    'MI_ST_Aluminium': {'tint': (0.740, 0.770, 0.800), 'roughness': 0.21, 'metallic': 1.0},
    'MI_ST_GroveGrass': {'tint': (0.034, 0.082, 0.025), 'accent': (0.095, 0.160, 0.045), 'roughness': 0.82},
    'MI_ST_GroveFlower': {'tint': (0.040, 0.068, 0.020), 'accent': (0.180, 0.118, 0.030), 'roughness': 0.78},
    'MI_ST_GroveBush': {'tint': (0.026, 0.064, 0.028), 'accent': (0.056, 0.112, 0.040), 'roughness': 0.86},
}

def smoothstep(a, b, x):
    if a == b:
        return 0.0 if x < a else 1.0
    t = max(0.0, min(1.0, (x - a) / (b - a)))
    return t * t * (3.0 - 2.0 * t)

def lerp(a, b, t):
    return a + (b - a) * t

def vlerp(a, b, t):
    return tuple(a[i] + (b[i] - a[i]) * t for i in range(3))

def vmul(a, b):
    return tuple(a[i] * b[i] for i in range(3))

def vscale(a, s):
    return tuple(x * s for x in a)

def frac(x):
    return x - math.floor(x)

def hash2(x, y):
    # Exact port of STSurface::hash2 (float32 vs float64 is the known approximation)
    qx = frac(x * 0.1031)
    qy = frac(y * 0.1030)
    qz = frac(x * 0.0973)
    dot = qx * (qy + 33.33) + qy * (qz + 33.33) + qz * (qx + 33.33)
    qx += dot; qy += dot; qz += dot
    return frac((qx + qy) * qz)

def st_n(x, y):
    ix, iy = math.floor(x), math.floor(y)
    fx, fy = x - ix, y - iy
    fx = fx * fx * (3.0 - 2.0 * fx)
    fy = fy * fy * (3.0 - 2.0 * fy)
    a = hash2(ix, iy)
    b = hash2(ix + 1.0, iy)
    c = hash2(ix, iy + 1.0)
    d = hash2(ix + 1.0, iy + 1.0)
    return lerp(lerp(a, b, fx), lerp(c, d, fx), fy)

# ---------------------------------------------------------------- owner shader formulas
def eval_bark(local_m, tint):
    Lx, Ly, Lz = local_m[0] * 100.0, local_m[1] * 100.0, local_m[2] * 100.0
    u = Lx + 0.68 * Ly
    v = Lz + 0.21 * Ly - 0.12 * Lx
    a = st_n(u * 0.094, v * 0.021)
    au = u * 0.39 + a * 1.6
    av = v * 0.038 + a * 1.6
    b = st_n(au, av)
    barkBand = smoothstep(0.19, 0.28, b)
    g = 0.56 + 0.57 * smoothstep(0.26, 0.65, a) + 0.28 * barkBand
    shade = vlerp((0.71, 0.64, 0.65), (1.22, 1.14, 0.91), smoothstep(0.42, 0.64, b))
    return vmul(tint, vscale(shade, g))

def eval_canopy(local_m, tint):
    px, py, pz = local_m[0], local_m[1], local_m[2]
    h = max(0.0, min(1.0, pz * 0.0019))
    big = st_n(px + py * 0.55, pz * 0.92)
    clump = st_n(px * 0.86 - py * 0.42 + big * 0.75, pz * 1.15 + big * 0.75)
    fleck = st_n(px * 4.4 - py * 3.2, pz * 4.9 + py * 2.1)
    luma = 0.44 + 0.15 * h + 0.12 * big + 0.08 * clump + 0.05 * fleck
    shade = vlerp((0.52, 0.66, 0.46), (0.94, 1.04, 0.80), smoothstep(0.34, 0.47, luma))
    shade = vlerp(shade, (1.50, 1.31, 0.78), smoothstep(0.62, 0.72, luma))
    shade = vscale(shade, 0.87 + 0.27 * fleck)
    leaf = smoothstep(0.66, 0.78, fleck) * smoothstep(0.50, 0.62, clump)
    shade = vlerp(shade, (1.52, 1.34, 0.80), leaf * 0.30)
    return vmul(tint, shade)

def eval_foliage(world_xy, uv_y, tint, accent):
    wx, wy = world_xy
    n1 = st_n(wx * 1.7, wy * 1.5)
    n2 = st_n(wx * 5.3 + 3.1, wy * 4.7 + 3.1)
    tip = smoothstep(0.15, 0.90, uv_y)
    accentMix = max(0.0, min(1.0, tip * 0.85 + (n1 - 0.5) * 0.55 + (n2 - 0.5) * 0.22))
    col = vlerp(tint, accent, accentMix)
    return vscale(col, 0.80 + 0.35 * n2)

def eval_meadow(world_xy, world_z_m, tint):
    px, py = world_xy
    broad = st_n(px * 0.16, py * 0.16)
    tuft = st_n(px * 1.52 + broad, py * 1.52 + broad)
    turf = vlerp((0.41, 0.70, 0.76), (1.05, 1.10, 0.66), smoothstep(0.26, 0.73, broad))
    tuft_amt = smoothstep(0.25, 0.68, tuft) - 0.5
    turf = vscale(turf, 1.0 + 0.24 * tuft_amt)
    slope = smoothstep(0.03, 1.8, world_z_m)
    if slope <= 0.0001:
        return vmul(tint, turf)
    strata = st_n((px - py) * 0.61, world_z_m * 0.012 * 0.61)
    strata_col = vlerp((0.66, 0.65, 1.19), (0.88, 0.81, 1.55), strata)
    return vmul(tint, vlerp(turf, strata_col, slope))

def eval_mineral(local_m, world_xy, tint, cut=0.0, damage=0.0, oxidation=0.0):
    Lx, Ly, Lz = local_m[0] * 100.0, local_m[1] * 100.0, local_m[2] * 100.0
    u = Lx + 0.68 * Ly
    v = Lz + 0.21 * Ly - 0.12 * Lx
    a = st_n(u * 0.047, v * 0.047)
    b = st_n(u * 0.32 + a, v * 0.32 + a)
    strata = abs(frac(v * 0.062 + u * 0.019 + 0.52 * a + 0.07 * b) - 0.5)
    vein = (1.0 - smoothstep(0.008, 0.045, strata)) * smoothstep(0.34, 0.62, a)
    shade = vlerp((0.56, 0.64, 0.72), (1.24, 1.19, 1.07), smoothstep(0.24, 0.69, a))
    surface = vscale(shade, 0.77 + 0.46 * b)
    surface = tuple(surface[i] + 0.68 * vein for i in range(3))
    col = vmul(tint, surface)
    wx, wy = world_xy
    if cut > 0.001:
        inner = tuple(col[i] * 1.65 + (0.025, 0.018, 0.012)[i] for i in range(3))
        inner = vscale(inner, 0.88 + 0.20 * st_n(wx * 7.0 + 2.3, wy * 7.0 + 2.3))
        col = vlerp(col, inner, cut)
    if damage > 0.001:
        crack = st_n(wx * 22.0 + 5.1, wy * 20.0 + 5.1)
        fissure = 1.0 - smoothstep(0.06, 0.18, abs(crack - 0.5))
        col = vlerp(col, tuple(col[i] * (0.22, 0.20, 0.20)[i] for i in range(3)), fissure * damage)
    if oxidation > 0.001:
        patina = st_n(wx * 14.0, wy * 13.0)
        rust = vlerp((0.006, 0.055, 0.065), (0.02, 0.11, 0.13), patina)
        col = vlerp(col, rust, oxidation * 0.95)
    return col

# ---------------------------------------------------------------- Blender material builders
def _base_network(name, rough, metal, fill, two_sided):
    import bpy
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    m.use_backface_culling = not two_sided
    nt = m.node_tree
    for n in list(nt.nodes):
        nt.nodes.remove(n)
    out = nt.nodes.new('ShaderNodeOutputMaterial')
    out.location = (420, 0)
    bsdf = nt.nodes.new('ShaderNodeBsdfPrincipled')
    bsdf.location = (120, 40)
    bsdf.inputs['Roughness'].default_value = rough
    bsdf.inputs['Metallic'].default_value = metal
    try:
        bsdf.inputs['Specular IOR Level'].default_value = 0.5
    except Exception:
        pass
    if fill > 0.0:
        attr = nt.nodes.new('ShaderNodeAttribute')
        attr.attribute_name = 'MT_Base'
        attr.location = (-620, 120)
        mul = nt.nodes.new('ShaderNodeMixRGB')
        mul.blend_type = 'MULTIPLY'
        mul.inputs['Fac'].default_value = 1.0
        mul.inputs['Color2'].default_value = (fill, fill, fill, 1.0)
        mul.location = (-360, 120)
        nt.links.new(attr.outputs['Color'], mul.inputs['Color1'])
        em = nt.nodes.new('ShaderNodeEmission')
        em.location = (-100, 220)
        em.inputs['Strength'].default_value = 1.0
        nt.links.new(mul.outputs['Color'], em.inputs['Color'])
        add = nt.nodes.new('ShaderNodeAddShader')
        add.location = (260, 120)
        nt.links.new(bsdf.outputs['BSDF'], add.inputs[0])
        nt.links.new(em.outputs['Emission'], add.inputs[1])
        nt.links.new(add.outputs['Shader'], out.inputs['Surface'])
    else:
        nt.links.new(bsdf.outputs['BSDF'], out.inputs['Surface'])
    return m, bsdf, nt

def make_attr_material(name, rough, metal, fill, two_sided=False):
    m, bsdf, nt = _base_network(name, rough, metal, fill, two_sided)
    attr = nt.nodes.new('ShaderNodeAttribute')
    attr.attribute_name = 'MT_Base'
    attr.location = (-360, -180)
    nt.links.new(attr.outputs['Color'], bsdf.inputs['Base Color'])
    return m

def make_flat_material(name, tint, rough, metal, two_sided=False):
    import bpy
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    m.use_backface_culling = not two_sided
    nt = m.node_tree
    bsdf = nt.nodes.get('Principled BSDF')
    bsdf.inputs['Base Color'].default_value = (tint[0], tint[1], tint[2], 1.0)
    bsdf.inputs['Roughness'].default_value = rough
    bsdf.inputs['Metallic'].default_value = metal
    try:
        bsdf.inputs['Specular IOR Level'].default_value = 0.5
    except Exception:
        pass
    return m

def _emit_add(nt, bsdf, out, base_socket, fill):
    if fill <= 0.0:
        nt.links.new(bsdf.outputs['BSDF'], out.inputs['Surface'])
        return
    mul = nt.nodes.new('ShaderNodeMixRGB')
    mul.blend_type = 'MULTIPLY'
    mul.inputs['Fac'].default_value = 1.0
    mul.inputs['Color2'].default_value = (fill, fill, fill, 1.0)
    mul.location = (-120, 240)
    nt.links.new(base_socket, mul.inputs['Color1'])
    em = nt.nodes.new('ShaderNodeEmission')
    em.location = (60, 240)
    em.inputs['Strength'].default_value = 1.0
    nt.links.new(mul.outputs['Color'], em.inputs['Color'])
    add = nt.nodes.new('ShaderNodeAddShader')
    add.location = (300, 120)
    nt.links.new(bsdf.outputs['BSDF'], add.inputs[0])
    nt.links.new(em.outputs['Emission'], add.inputs[1])
    nt.links.new(add.outputs['Shader'], out.inputs['Surface'])

def make_attr_tinted_material(name, tint, rough, metal, fill, two_sided=False):
    """Vertex-color factor (computed with Tint=1) multiplied by linear Tint."""
    import bpy
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    m.use_backface_culling = not two_sided
    nt = m.node_tree
    for n in list(nt.nodes):
        nt.nodes.remove(n)
    out = nt.nodes.new('ShaderNodeOutputMaterial'); out.location = (520, 40)
    bsdf = nt.nodes.new('ShaderNodeBsdfPrincipled'); bsdf.location = (180, 40)
    bsdf.inputs['Roughness'].default_value = rough
    bsdf.inputs['Metallic'].default_value = metal
    try:
        bsdf.inputs['Specular IOR Level'].default_value = 0.5
    except Exception:
        pass
    attr = nt.nodes.new('ShaderNodeAttribute'); attr.attribute_name = 'MT_Base'; attr.location = (-620, 80)
    mul = nt.nodes.new('ShaderNodeMixRGB'); mul.blend_type = 'MULTIPLY'; mul.location = (-300, 80)
    mul.inputs['Fac'].default_value = 1.0
    mul.inputs['Color2'].default_value = (tint[0], tint[1], tint[2], 1.0)
    nt.links.new(attr.outputs['Color'], mul.inputs['Color1'])
    nt.links.new(mul.outputs['Color'], bsdf.inputs['Base Color'])
    _emit_add(nt, bsdf, out, mul.outputs['Color'], fill)
    return m

def make_foliage_material(name, tint, accent, rough, fill, two_sided=True):
    """Vertex color R=accentMix, G=noise multiplier (owner M_ST_GroveFoliage)."""
    import bpy
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    m.use_backface_culling = not two_sided
    nt = m.node_tree
    for n in list(nt.nodes):
        nt.nodes.remove(n)
    out = nt.nodes.new('ShaderNodeOutputMaterial'); out.location = (620, 40)
    bsdf = nt.nodes.new('ShaderNodeBsdfPrincipled'); bsdf.location = (260, 40)
    bsdf.inputs['Roughness'].default_value = rough
    bsdf.inputs['Metallic'].default_value = 0.0
    try:
        bsdf.inputs['Specular IOR Level'].default_value = 0.5
    except Exception:
        pass
    attr = nt.nodes.new('ShaderNodeAttribute'); attr.attribute_name = 'MT_Base'; attr.location = (-820, 80)
    sep = nt.nodes.new('ShaderNodeSeparateColor'); sep.location = (-620, 80)
    nt.links.new(attr.outputs['Color'], sep.inputs['Color'])
    mix = nt.nodes.new('ShaderNodeMixRGB'); mix.blend_type = 'MIX'; mix.location = (-420, 80)
    mix.inputs['Color1'].default_value = (tint[0], tint[1], tint[2], 1.0)
    mix.inputs['Color2'].default_value = (accent[0], accent[1], accent[2], 1.0)
    nt.links.new(sep.outputs['Red'], mix.inputs['Fac'])
    mul = nt.nodes.new('ShaderNodeMixRGB'); mul.blend_type = 'MULTIPLY'; mul.location = (-180, 80)
    mul.inputs['Fac'].default_value = 1.0
    nt.links.new(mix.outputs['Color'], mul.inputs['Color1'])
    nt.links.new(sep.outputs['Green'], mul.inputs['Color2'])
    nt.links.new(mul.outputs['Color'], bsdf.inputs['Base Color'])
    _emit_add(nt, bsdf, out, mul.outputs['Color'], fill)
    return m

def make_owner_material(mi_id, suffix, overrides=None, vertex_kind=None):
    """Build a Blender APPROXIMATION material for a chosen MI_ST_* id.
    vertex_kind: 'bark' | 'canopy' | 'meadow' | 'mineral_factor' | 'flat'."""
    p = dict(OWNER[mi_id])
    if overrides:
        p.update(overrides)
    name = 'MT_Approx_%s_%s' % (mi_id, suffix)
    if vertex_kind == 'bark':
        return make_attr_tinted_material(name, p['tint'], p['roughness'], p.get('metallic', 0.0),
                                         p.get('fill', 0.0), p.get('two_sided', False))
    if vertex_kind == 'canopy':
        return make_attr_tinted_material(name, p['tint'], p['roughness'], p.get('metallic', 0.0),
                                         p.get('fill', 0.0), p.get('two_sided', True))
    if vertex_kind == 'meadow':
        return make_attr_tinted_material(name, p['tint'], p['roughness'], p.get('metallic', 0.0),
                                         p.get('fill', 0.0), p.get('two_sided', False))
    if vertex_kind == 'mineral_factor':
        return make_attr_tinted_material(name, p['tint'], p['roughness'], p.get('metallic', 0.0),
                                         p.get('fill', 0.0), p.get('two_sided', False))
    if vertex_kind == 'foliage':
        return make_foliage_material(name, p['tint'], p['accent'], p['roughness'],
                                     p.get('fill', 0.0), p.get('two_sided', True))
    return make_flat_material(name, p['tint'], p['roughness'], p.get('metallic', 0.0),
                              p.get('two_sided', False))
