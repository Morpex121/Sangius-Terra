"""LOG-44 feature 12: downscale heavy texture packs in-place (asset-only, no C++).
Caps MaxTextureSize to reduce Content size; material refs preserved (no deletion).
Priority Twinmotion (8.5GB). Run headless AFTER builds (editor loads DLLs).
"""
import unreal
AR = unreal.AssetRegistryHelpers.get_asset_registry()
AR.search_all_assets(True)
PACKS = {
    '/Game/TwinmotionMaterials': 2048,
    '/Game/LavaMat': 2048,
    '/Game/Rock_Collection_04': 2048,
    '/Game/MetalMat': 2048,
    '/Game/Materials_TreeBark': 2048,
    '/Game/StylizedSurface_Lite': 2048,
}
total = 0
for path, maxsize in PACKS.items():
    filt = unreal.ARFilter(class_paths=[unreal.TopLevelAssetPath('/Script/Engine', 'Texture2D')],
                           package_paths=[path], recursive_paths=True)
    assets = AR.get_assets(filt)
    changed = 0
    for ad in assets:
        tex = ad.get_asset()
        if tex is None:
            continue
        try:
            cur = tex.get_editor_property('max_texture_size')
            if cur == 0 or cur > maxsize:
                tex.set_editor_property('max_texture_size', maxsize)
                unreal.EditorAssetLibrary.save_asset(ad.package_name, only_if_is_dirty=False)
                changed += 1
        except Exception as e:
            unreal.log_warning('DOWNSCALE_ERR %s %s' % (ad.asset_name, str(e)))
    unreal.log_warning('DOWNSCALE %s changed=%d / %d' % (path, changed, len(assets)))
    total += changed
unreal.log_warning('DOWNSCALE_DONE total=%d' % total)
