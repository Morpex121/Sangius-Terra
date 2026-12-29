# TERRALAB-VISUAL-1: scene presentation authoring for L_TerraLab.
# Run in the UE editor OUTSIDE PIE with L_TerraLab loaded.
# Idempotent: updates existing custom actors / material instance params.
import unreal as u
E = u.MaterialEditingLibrary
A = u.EditorAssetLibrary
world = u.EditorLevelLibrary.get_editor_world()
assert 'L_TerraLab' in world.get_name(), 'load /Game/SangiusTerra/L_TerraLab first'
assert not u.EditorLevelLibrary.get_pie_worlds(False), 'stop PIE before authoring the map'
eas = u.EditorActorSubsystem()
ROOT = '/Game/SangiusTerra/Materials/Visuals/'

# ---------------------------------------------------------------- material readability params
def set_vec(name, param, rgba):
    mi = u.load_asset(ROOT + name)
    assert mi, name
    E.set_material_instance_vector_parameter_value(mi, param, u.LinearColor(*rgba))
    E.update_material_instance(mi)
    assert A.save_loaded_asset(mi, False)

def set_scalar(name, param, val):
    mi = u.load_asset(ROOT + name)
    assert mi, name
    E.set_material_instance_scalar_parameter_value(mi, param, val)
    E.update_material_instance(mi)
    assert A.save_loaded_asset(mi, False)

# Readable mineral family: light cool granite, deep charcoal basalt, warm metallic copper.
set_vec('MI_ST_Granite', 'Tint', (0.082, 0.095, 0.115, 1.0))
set_scalar('MI_ST_Granite', 'Roughness', 0.58)
set_scalar('MI_ST_Granite', 'Metallic', 0.0)
set_vec('MI_ST_Basalt', 'Tint', (0.013, 0.019, 0.030, 1.0))
set_scalar('MI_ST_Basalt', 'Roughness', 0.52)
set_scalar('MI_ST_Basalt', 'Metallic', 0.0)
set_vec('MI_ST_Copper', 'Tint', (0.78, 0.32, 0.10, 1.0))
set_scalar('MI_ST_Copper', 'Roughness', 0.26)
set_scalar('MI_ST_Copper', 'Metallic', 0.70)
u.log('TVIS scene: mineral MIs tuned')

# ---------------------------------------------------------------- lights
def find_actor(label):
    for a in eas.get_all_level_actors():
        if a.get_actor_label() == label or a.get_name() == label:
            return a
    return None

sun = None
sky = None
fog = None
for a in eas.get_all_level_actors():
    cn = a.get_class().get_name()
    if cn == 'DirectionalLight' and sun is None and 'Fill' not in a.get_actor_label():
        sun = a
    elif cn == 'SkyLight':
        sky = a
    elif cn == 'ExponentialHeightFog':
        fog = a

if sun:
    c = sun.get_component_by_class(u.DirectionalLightComponent)
    c.set_editor_property('intensity', 8.2)
    c.set_editor_property('light_color', u.Color(r=255, g=244, b=224, a=255))
    c.set_editor_property('light_source_angle', 0.65)
    sun.set_actor_rotation(u.Rotator(pitch=-42.0, yaw=35.0, roll=0.0), False)
    u.log('TVIS scene: sun tuned')

fill = find_actor('TerraFillLight')
if not fill:
    fill = eas.spawn_actor_from_class(u.DirectionalLight, u.Vector(0, 0, 600), u.Rotator(pitch=-26.0, yaw=212.0, roll=0.0))
    fill.set_actor_label('TerraFillLight')
fill.set_actor_rotation(u.Rotator(pitch=-26.0, yaw=212.0, roll=0.0), False)
fc = fill.get_component_by_class(u.DirectionalLightComponent)
fc.set_editor_property('mobility', u.ComponentMobility.MOVABLE)
fc.set_editor_property('intensity', 1.4)
fc.set_editor_property('light_color', u.Color(r=180, g=200, b=255, a=255))
fc.set_editor_property('cast_shadows', False)
fc.set_editor_property('atmosphere_sun_light', False)
fc.set_editor_property('volumetric_scattering_intensity', 0.0)
u.log('TVIS scene: fill light ready')

if sky:
    sc = sky.get_component_by_class(u.SkyLightComponent)
    sc.set_editor_property('intensity', 0.9)
    sc.set_editor_property('light_color', u.Color(r=228, g=240, b=255, a=255))
if fog:
    gc = fog.get_component_by_class(u.ExponentialHeightFogComponent)
    gc.set_editor_property('fog_density', 0.009)
    gc.set_editor_property('fog_height_falloff', 0.28)
    gc.set_editor_property('fog_max_opacity', 0.85)
u.log('TVIS scene: sky/fog tuned')

# ---------------------------------------------------------------- unbound post process volume
cel_mat = u.load_asset(ROOT + 'M_ST_CelPostProcess')
assert cel_mat, 'run terra_visual_style.py first'
ppv = find_actor('TerraCelPostProcess')
if not ppv:
    ppv = eas.spawn_actor_from_class(u.PostProcessVolume, u.Vector(0, 0, 200), u.Rotator())
    ppv.set_actor_label('TerraCelPostProcess')
ppv.set_editor_property('unbound', True)
ppv.set_editor_property('blend_weight', 1.0)
ppv.set_editor_property('priority', 10.0)
settings = ppv.get_editor_property('settings')

wb = u.WeightedBlendable()
wb.set_editor_property('weight', 1.0)
wb.set_editor_property('object', cel_mat)
wbs = u.WeightedBlendables()
wbs.set_editor_property('array', [wb])
settings.set_editor_property('weighted_blendables', wbs)

def set_pps(name, value):
    override = 'override_' + name
    try:
        settings.set_editor_property(override, True)
    except Exception as e:
        u.log('TVIS scene: no override %s (%s)' % (override, e))
    try:
        settings.set_editor_property(name, value)
    except Exception as e:
        u.log('TVIS scene: failed setting %s (%s)' % (name, e))

set_pps('color_saturation', u.Vector4(1.10, 1.10, 1.10, 1.0))
set_pps('color_contrast', u.Vector4(1.06, 1.06, 1.06, 1.0))
set_pps('color_gain_shadows', u.Vector4(0.97, 0.995, 1.035, 1.0))
set_pps('color_gain_highlights', u.Vector4(1.025, 1.005, 0.975, 1.0))
set_pps('bloom_intensity', 0.28)
set_pps('vignette_intensity', 0.22)
set_pps('film_grain_intensity', 0.0)
set_pps('motion_blur_amount', 0.0)
set_pps('lens_flare_intensity', 0.0)
set_pps('ambient_occlusion_intensity', 0.65)
set_pps('ambient_occlusion_radius', 120.0)
ppv.set_editor_property('settings', settings)
u.log('TVIS scene: post process volume ready')

ok = u.EditorLoadingAndSavingUtils.save_current_level()
u.log('TVIS scene: save_current_level=%s' % str(ok))
u.EditorLoadingAndSavingUtils.save_dirty_packages(False, True)
u.log('TVIS scene: done')
