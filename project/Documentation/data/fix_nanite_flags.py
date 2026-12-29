import unreal
targets = [
    '/Game/Advanced_Auto_Material/Material_Foliage/MM_Adv_Foliage_Shrub',
    '/Game/SangiusTerra/ImportedAssets/IcelandicRock/smtjei0k_tier_1/Materials/MI_smtjei0k',
]
fixed = 0
for path in targets:
    mat = unreal.load_asset(path)
    if mat is None:
        unreal.log_warning('NANITEFIX missing %s' % path); continue
    # MI usage flags live on the parent UMaterial; walk up to the base material.
    base = mat
    try:
        while isinstance(base, unreal.MaterialInstanceConstant):
            parent = base.get_editor_property('parent')
            if parent is None: break
            base = parent
    except Exception as e:
        unreal.log_warning('NANITEFIX parent-walk err %s %s' % (path, str(e)))
    try:
        base.set_editor_property('used_with_nanite', True)
        unreal.EditorAssetLibrary.save_asset(base.get_path_name(), only_if_is_dirty=False)
        fixed += 1
        unreal.log_warning('NANITEFIX set base %s for %s' % (base.get_path_name(), path))
    except Exception as e:
        unreal.log_warning('NANITEFIX err %s %s' % (path, str(e)))
unreal.log_warning('NANITEFIX_DONE fixed=%d' % fixed)
