"""0C physical-material mass seam generator.

UPhysicalMaterial defaults RaiseMassToPower=0.75 (PhysicalMaterial.cpp:48), which
raises geometry x density mass to that power and distorts EVERY body mass
(2700 kg granite -> ~375 kg). The game wants pure geometry x density, i.e.
RaiseMassToPower=1.0. This script is the reproducible source of that property:
it scans every PhysicalMaterial asset under /Game/SangiusTerra (including the
URunePhysicalMaterial subclass), forces RaiseMassToPower=1.0 and saves.

Run inside UE Python (editor), e.g.:
  UnrealEditor-Cmd Game.uproject -ExecutePythonScript=".../generate_physical_material_assets.py" -unattended -nopause -nullrhi -nosound

It writes a report next to the material import report. No asset is created here;
the PM_* companions are authored assets, this only normalizes the mass exponent.
"""
import json
import os

REPORT = r'C:/Users/Hasee/Desktop/projekt/Game/Game/docs/data/physical-material-mass-report.json'
BASE = '/Game/SangiusTerra'


def main():
    import unreal

    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    arfilter = unreal.ARFilter(
        package_paths=[BASE],
        recursive_paths=True,
        class_paths=[unreal.TopLevelAssetPath('/Script/Engine', 'PhysicalMaterial'),
                     unreal.TopLevelAssetPath('/Script/Game', 'RunePhysicalMaterial')])

    fixed = []
    already = []
    failed = []
    for ad in registry.get_assets(arfilter):
        path = str(ad.package_name) + '.' + str(ad.asset_name)
        try:
            asset = unreal.load_asset(path)
            if not asset:
                failed.append({'path': path, 'reason': 'load returned None'})
                continue
            current = asset.get_editor_property('raise_mass_to_power')
            # Profile -> body density seam: UPhysicalMaterial.Density is g/cm^3,
            # FMaterialProfile.Density_kgm3 is kg/m^3. Body density mirrors the
            # profile (single source), never an independent authored number.
            profile_density = None
            try:
                profile = asset.get_editor_property('profile')
                profile_density = float(profile.get_editor_property('density_kgm3'))
            except Exception:
                profile_density = None
            target_density = (profile_density / 1000.0) if profile_density else None
            current_density = float(asset.get_editor_property('density'))
            info = {'path': path,
                    'class': asset.get_class().get_name(),
                    'profile_density_kgm3': profile_density,
                    'density_g_cm3': current_density,
                    'exponent': float(current)}
            exponent_ok = abs(float(current) - 1.0) < 1e-6
            density_ok = (target_density is None) or (abs(current_density - target_density) < 1e-4)
            if exponent_ok and density_ok:
                already.append(info)
                continue
            asset.modify()
            asset.set_editor_property('raise_mass_to_power', 1.0)
            if target_density is not None:
                asset.set_editor_property('density', target_density)
            unreal.EditorAssetLibrary.save_loaded_asset(asset, False)
            fixed.append(info)
        except Exception as error:
            failed.append({'path': path, 'reason': str(error)})

    with open(REPORT, 'w', encoding='utf-8') as stream:
        json.dump({'fixed': fixed, 'already_one': already, 'failed': failed}, stream, indent=2)
    print('PHYSICAL_MATERIAL_FIXED=' + str(len(fixed)))
    print('PHYSICAL_MATERIAL_ALREADY_ONE=' + str(len(already)))
    print('PHYSICAL_MATERIAL_FAILED=' + str(len(failed)))
    return 0 if not failed else 1


if __name__ == '__main__':
    raise SystemExit(main())