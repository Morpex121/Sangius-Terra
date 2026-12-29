# TERRALAB-VISUAL-MATERIAL-TRIAL-1: generate MATERIAL-SAMPLES.json / .md.
import json, os, csv

ROOT = r'C:\Users\Hasee\Desktop\projekt\Game-Tree1B\Game\docs\TERRALAB-VISUAL-MATERIAL-TRIAL-1'
du = json.load(open(os.path.join(ROOT, 'material_ue_dump.json'), encoding='utf-8'))['assets']
csv_rows = {r['id']: r for r in csv.DictReader(open(r'C:\Users\Hasee\Desktop\projekt\Game-Tree1B\Game\docs\data\materials.csv', encoding='utf-8-sig', newline=''))}

def ue(asset):
    e = du[asset]
    parent = e.get('parent', '')
    if '.' in parent:
        parent = parent.split('/')[-1].split('.')[0].strip("'> ")
    return {
        'asset': '/Game/SangiusTerra/Materials/Visuals/' + asset,
        'parent': parent,
        'scalars': e.get('scalars', {}),
        'vectors': e.get('vectors', {}),
        'texture_parameter_values': e.get('texture_parameter_values', []),
        'texture_names_on_parent': du.get(parent, {}).get('texture_names', []),
        'two_sided': du.get(parent, {}).get('two_sided', None),
    }

def phys(mid):
    r = csv_rows[mid]
    return {'material_id': mid, 'name': r['name'], 'category': r['category'], 'physical_type': r['phystype'],
            'density_kgm3': float(r['density']), 't_melt_K': float(r['t_melt']), 't_boil_K': float(r['t_boil']),
            'porosity': float(r['porosity']), 'flammable': r['flammable'] == '1',
            'data_asset': '/Game/SangiusTerra/Data/Materials/%s/%s' % (
                {'Metal': 'Metals', 'Wood': 'Wood', 'Soil': 'Soils'}[r['category']], mid)}

samples = []
def add(family, sample, mid, phys_ids, render_asset, binding, object_desc, experiment, images, notes, mode='BLENDER_APPROXIMATION'):
    samples.append({
        'family': family, 'sample': sample, 'material_id': mid,
        'physical_sources': [phys(x) for x in phys_ids],
        'render_asset': ue(render_asset),
        'binding': binding, 'object': object_desc,
        'render_mode': mode,
        'experiment_overrides': experiment,
        'images': images, 'notes': notes,
    })

add('trees', 'Acacia tree (WoodId=Acacia, H=535 cm)', 'Acacia', ['Acacia', 'Leafcrown'],
    'MI_ST_Acacia', 'Production SpawnProceduralTree -> MakeTreeCompound(WoodId=Acacia, CrownId=Leafcrown) -> per-part UMaterialVisualResolver::GetVisualMaterial; trunk+limbs=MI_ST_Acacia (M_ST_GroveBark), crown sections hidden by TREE-1B overlay -> 6 rosette components using MI_ST_Leafcrown (M_ST_GroveCanopy)',
    'Acacia wood (5.35 m), 6 TREE-1B rosette crown clusters (VariantB_LeafRosettes mesh from TREE-1B blend)',
    None, ['renders/baseline/01_trees_pair_baseline.png', 'renders/experiment/01_trees_pair_experiment.png',
           'renders/baseline/02_acacia_close_baseline.png', 'renders/experiment/02_acacia_close_experiment.png'],
    'Bark procedural shader (GroveBark) reads as dark, stylized trunk and matches crown; crown material unchanged in baseline/experiment except shared Leafcrown copy override.')
add('trees', 'Alder tree (WoodId=Alder, H=670 cm)', 'Alder', ['Alder', 'Leafcrown'],
    'MI_ST_Alder', 'Same production path SpawnProceduralTree with catalog WoodId=Alder; CrownId still resolves to Leafcrown (hardcoded first candidate in SpawnProceduralTree) -> both crown sections and TREE-1B overlay use MI_ST_Leafcrown',
    'Alder wood (6.70 m), 6 TREE-1B rosette crown clusters',
    {'Tint': [0.052, 0.036, 0.026], 'Roughness': 0.66, 'Metallic': 0.0},
    ['renders/baseline/01_trees_pair_baseline.png', 'renders/experiment/01_trees_pair_experiment.png',
     'renders/baseline/03_alder_close_baseline.png', 'renders/experiment/03_alder_close_experiment.png'],
    'Key mismatch discovered: MI_ST_Alder is generic M_ST_Master flat warm-brown Tint 0.426/0.280/0.207, Roughness 0.802, no bark shader; darker copy override harmonizes with Acacia but cannot add procedural bark (M_ST_Master has no bark pattern).')
add('trees', 'Shared crown material (both trees)', 'Leafcrown', ['Leafcrown'],
    'MI_ST_Leafcrown', 'CrownId chosen by SpawnProceduralTree (Leafcrown first, else Basaltpine); TREE-1B overlay uses MI_ST_Leafcrown', 'rosette leaf cards (both trees)',
    {'Tint': [0.040, 0.092, 0.034], 'Roughness': 0.70, 'Metallic': 0.0},
    ['renders/baseline/02_acacia_close_baseline.png', 'renders/experiment/02_acacia_close_experiment.png',
     'renders/baseline/03_alder_close_baseline.png', 'renders/experiment/03_alder_close_experiment.png'],
    'Baseline Tint 0.032/0.078/0.026, Roughness 0.74, M_ST_GroveCanopy procedural shade, fill 0.55, two-sided; experiment copy lifts/warm-tints leaf tone slightly.')
add('metals', 'Mild steel plate (27x20x6.5 cm, beveled)', 'MildSteel', ['MildSteel'], 'MI_ST_MildSteel',
    'Catalog MI_ST_<Id> parent M_ST_Master (same contract as UMaterialVisualResolver and MaterialLabFixture SpawnBody); plate with actual MI parameters',
    'identical beveled plate in metal showcase row (3rd from left)',
    {'Tint': [0.560, 0.590, 0.630], 'Roughness': 0.27, 'Metallic': 1.0},
    ['renders/baseline/04_metals_showcase_baseline.png', 'renders/experiment/04_metals_showcase_experiment.png'],
    'Baseline Tint 0.742/0.771/0.788, Roughness 0.349, Metallic 1.0; baseline visually nearly identical to Iron/Aluminium.')
add('metals', 'Iron plate', 'Iron', ['Iron'], 'MI_ST_Iron', 'Catalog MI_ST_<Id> parent M_ST_Master', 'metal showcase plate (2nd from left)',
    {'Tint': [0.290, 0.260, 0.240], 'Roughness': 0.46, 'Metallic': 1.0},
    ['renders/baseline/04_metals_showcase_baseline.png', 'renders/experiment/04_metals_showcase_experiment.png'],
    'Baseline Tint 0.690/0.723/0.738, Roughness 0.373, Metallic 1.0; flat pale silver-grey; experiment gives forged dark iron character.')
add('metals', 'Aluminium plate', 'Aluminium', ['Aluminium'], 'MI_ST_Aluminium', 'Catalog MI_ST_<Id> parent M_ST_Master', 'metal showcase plate (4th from left)',
    {'Tint': [0.740, 0.770, 0.800], 'Roughness': 0.21, 'Metallic': 1.0},
    ['renders/baseline/04_metals_showcase_baseline.png', 'renders/experiment/04_metals_showcase_experiment.png'],
    'Baseline Tint 0.642/0.670/0.688, Roughness 0.376, Metallic 1.0; found in registry (Aluminium id), distinct id but baseline near-identical to Iron/MildSteel.')
add('metals', 'Copper plate (TerraLab TT5_Copper uses same MaterialId Copper)', 'Copper', ['Copper'], 'MI_ST_Copper',
    'UMaterialVisualResolver::GetVisualMaterial(Copper) -> MI_ST_Copper; parent is M_ST_GroveMineral (VISUAL-2 specialization with procedural mineral shading + CutSurface/Damage/Oxidation params), NOT M_ST_Master',
    'metal showcase plate (1st from left), plus 4 copper state plates',
    {'Tint': [0.78, 0.32, 0.10], 'Roughness': 0.22, 'Metallic': 0.85},
    ['renders/baseline/04_metals_showcase_baseline.png', 'renders/experiment/04_metals_showcase_experiment.png',
     'renders/states/05_copper_states_preview_baseline.png'],
    'Baseline is the only metal already visually specialized and warm copper (Tint 0.78/0.32/0.10, Roughness 0.26, Metallic 0.70, fill 0.14); experiment only slightly raises metallic/roughness.')

meta = {
    'trial': 'TERRALAB-VISUAL-MATERIAL-TRIAL-1',
    'render_mode': 'BLENDER_APPROXIMATION',
    'ue_real_pie_render': 'NOT RUN (foreign UnrealEditor Game-Playable on shared GPU; Monolith port 9316 occupied by foreign editor; our own headless UnrealEditor-Cmd asset dump was used for source verification only)',
    'owner_source_verification': {
        'mode': 'REAL_UE_HEADLESS_ASSET_DUMP',
        'engine': 'UnrealEditor-Cmd.exe 5.8.4-58902052+++UE5+Release-5.8',
        'command': 'UnrealEditor-Cmd.exe Game-Tree1B/Game/Game.uproject -run=pythonscript -script=scripts/dump_material_trial_assets.py -nullrhi -unattended -nosplash',
        'dump': 'material_ue_dump.json', 'log': 'ue_dump.log',
        'verified': 'asset existence/class/parent/params/param names; all M_ST masters have texture_names=[] (texture-free); MI_ST_* texture overrides unresolved/unused',
    },
    'approximation_notes': [
        'Blender Cycles AgX, not UE D3D12 SM6; UE cel post-process / selective outline / Lumen / GI from TerraLab not included.',
        'Grove family HLSL formulas evaluated into linear vertex colors with the exact hash/value-noise algebra (float64) and linear owner parameters; materials use Principled+additive Emission(fill) approximation.',
        'M_ST_Master family is flat linear Tint + Metallic + Roughness (texture-free verified in UE).',
        'Local coordinate frames for tree Wood parts are approximated in tree-base space instead of PMC mass-centroid space; background ground/plinth are scene-only.',
        'TREE-1B tree geometry uses approximated MakeTreeCompound wood shapes and exact TREE-1B VariantB rosette mesh overlay placement; not a production UE render.',
    ],
    'samples': samples,
    'preview_states': {
        'mode': 'PREVIEW_ONLY + BLENDER_APPROXIMATION',
        'images': ['renders/states/05_copper_states_preview_baseline.png'],
        'plates_left_to_right': ['Base (MI_ST_Copper baseline)', 'CutSurface=1.0 (MID-like over MI_ST_Copper, PREVIEW_ONLY)', 'Damage=0.9 (MID-like over MI_ST_Copper, PREVIEW_ONLY)', 'Oxidation=0.9 (MI_PREVIEW_Oxidation_Copper params: Roughness 0.38, Metallic 0.40, PREVIEW_ONLY)'],
        'mechanism': 'UMaterialStatePresentationComponent::SetPresentationPreview sets CutSurface/Damage/Oxidation 0..1 on a MID; actual UE dump proves MI_ST_Copper parent M_ST_GroveMineral exposes these params, while MI_ST_Iron/MildSteel/Aluminium/Alder parents M_ST_Master do not.',
        'not_claimed': 'No physical oxidation/corrosion/heating simulation state; no runtime material state component was driven in UE; saved preview MIs/MID-like values are visual fixtures only. Heating/incandescence path not rendered (NOT RUN).',
    },
    'gaps_and_proposals': [
        'Metadata/visual mismatch: Copper is on special M_ST_GroveMineral while Iron/MildSteel/Aluminium are generic M_ST_Master flat tint; derived tints are all pale blue-grey, so 3 of 4 metals are near-indistinguishable.',
        'MI_ST_Alder (and other non-Acacia Wood ids) stay on flat M_ST_Master; only Acacia was style-specialized to M_ST_GroveBark.',
        'SpawnProceduralTree hardcodes CrownId Leafcrown before Basaltpine; Basaltpine crown MI exists but is not selected by production path.',
        'MI_ST_* saved texture parameters are not sampled by M_ST_Master/M_ST_Grove masters (texture_names=[]) — apparent texture enrichment is inert for the rendered UE material.',
        'Grass/Flower/Bush parent M_ST_GroveFoliage has very dark linear Tint/Accent and fill 0.25; readability relies on lighting/post; experiment suggests modest copy lifts.',
        'MI_ST_Loam has no bare-soil tint parameter; bare ground renders green meadow so grass/soil boundary is carried mainly by blade silhouette/shadow.',
    ],
}
json.dump(meta, open(os.path.join(ROOT, 'MATERIAL-SAMPLES.json'), 'w', encoding='utf-8'), ensure_ascii=False, indent=2)

lines = ['# TERRALAB-VISUAL-MATERIAL-TRIAL-1 — MATERIAL SAMPLES', '',
         '**Категории режимов не смешаны:**',
         '- `REAL_UE_HEADLESS_ASSET_DUMP` — фактические параметры/родители/имена параметров загруженных UE 5.8.4 ассетов (не рендер).',
         '- `BLENDER_APPROXIMATION` — все PNG-рендеры этой итерации; перенесённые параметры/формулы перечислены ниже и в `REPORT.md`.',
         '- `PREVIEW_ONLY` — кадр `renders/states/05_copper_states_preview_baseline.png`; это визуальный fixture, не физическое runtime-состояние.',
         '- `UE MATERIAL TRIAL (real PIE RHI render)` — **NOT RUN** (чужой UnrealEditor `Game-Playable` на общей GPU; Monolith порт 9316 занят; свой headless commandlet использован только для dump ассетов).', '',
         '## Владелец: источники и привязка', '',
         '| Семейство | Sample | MaterialId | Φ источник (CSV / DataAsset) | Render asset | Parent (REAL UE dump) | Binding | Mode |',
         '|---|---|---|---|---|---|---|---|']
for s in samples:
    pids = ', '.join(x['material_id'] for x in s['physical_sources'])
    lines.append('| %s | %s | %s | `Game/docs/data/materials.csv` + `%s` | `%s` | `%s` | %s | %s |' % (
        s['family'], s['sample'], s['material_id'], s['physical_sources'][0]['data_asset'],
        s['render_asset']['asset'], s['render_asset']['parent'], s['binding'], s['render_mode']))
lines += ['', '## Фактические параметры (REAL UE dump)', '',
          '| Render asset | Parent | Tint linear | Roughness | Metallic | Scalar params / textures |',
          '|---|---|---|---:|---:|---|']
for s in samples:
    a = s['render_asset']; v = a['vectors']; sc = a['scalars']
    tint = v.get('Tint') if isinstance(v, dict) else None
    acc = v.get('Accent') if isinstance(v, dict) else None
    extra = []
    if tint: extra.append('Tint=%s' % tint[:3])
    if acc and any(x not in (0, 0.0, None) for x in acc[:3]): extra.append('Accent=%s' % acc[:3])
    lines.append('| `%s` | `%s` | %s | %.4f | %.2f | %s; texture_params=%s; parent_texture_names=%s |' % (
        a['asset'].split('/')[-1], a['parent'], tint[:3] if tint else '', sc.get('Roughness', 0), sc.get('Metallic', 0),
        ', '.join(extra) if extra else '—', a['texture_parameter_values'], a['texture_names_on_parent']))
lines += ['', '## Preview states (PREVIEW_ONLY)', '',
          '- Кадр: `renders/states/05_copper_states_preview_baseline.png`.',
          '- Пластины слева направо: ' + ', '.join(meta['preview_states']['plates_left_to_right']) + '.',
          '- Механизм: `UMaterialStatePresentationComponent::SetPresentationPreview` выставляет `CutSurface/Damage/Oxidation` 0..1 на MID поверх текущего материала. Реальный dump подтверждает, что `MI_ST_Copper` (parent `M_ST_GroveMineral`) эти параметры экспонирует, а `MI_ST_Iron/MildSteel/Aluminium/Alder` (parent `M_ST_Master`) — нет.',
          '- Это **не** физически рассчитанное окисление/коррозия/нагрев; нагревательный путь (`SetIncandescent` и т.п.) не рендерился (**NOT RUN**).', '',
          '## Experiment overrides (только copy/instance, BLENDER_APPROXIMATION)', '',
          '| Asset | Baseline | Experiment copy override |', '|---|---|---|',
          '| `MI_ST_Alder` | Tint (0.426, 0.280, 0.207), Roughness 0.802 | Tint (0.052, 0.036, 0.026), Roughness 0.66 |',
          '| `MI_ST_Leafcrown` | Tint (0.032, 0.078, 0.026), Roughness 0.74 | Tint (0.040, 0.092, 0.034), Roughness 0.70 |',
          '| `MI_ST_Copper` | Tint (0.78, 0.32, 0.10), Roughness 0.26, Metallic 0.70 | Roughness 0.22, Metallic 0.85 (Tint тот же) |',
          '| `MI_ST_Iron` | Tint (0.690, 0.723, 0.738), Roughness 0.373, Metallic 1.0 | Tint (0.290, 0.260, 0.240), Roughness 0.46, Metallic 1.0 |',
          '| `MI_ST_MildSteel` | Tint (0.742, 0.771, 0.788), Roughness 0.349, Metallic 1.0 | Tint (0.560, 0.590, 0.630), Roughness 0.27, Metallic 1.0 |',
          '| `MI_ST_Aluminium` | Tint (0.642, 0.670, 0.688), Roughness 0.376, Metallic 1.0 | Tint (0.740, 0.770, 0.800), Roughness 0.21, Metallic 1.0 |',
          '| `MI_ST_GroveGrass` | Tint (0.016, 0.045, 0.012), Accent (0.040, 0.085, 0.020), Roughness 0.86 | Tint (0.034, 0.082, 0.025), Accent (0.095, 0.160, 0.045), Roughness 0.82 |',
          '| `MI_ST_GroveFlower` | Tint (0.030, 0.045, 0.012), Accent (0.145, 0.085, 0.015), Roughness 0.80 | Tint (0.040, 0.068, 0.020), Accent (0.180, 0.118, 0.030), Roughness 0.78 |',
          '| `MI_ST_GroveBush` | Tint (0.010, 0.030, 0.016), Accent (0.022, 0.060, 0.024), Roughness 0.90 | Tint (0.026, 0.064, 0.028), Accent (0.056, 0.112, 0.040), Roughness 0.86 |',
          '', '## Изображения', '',
          '- Baseline: `renders/baseline/01_trees_pair_baseline.png` … `10_scene_hero_baseline.png` (кроме 05).',
          '- Experiment: `renders/experiment/01_trees_pair_experiment.png` … `10_scene_hero_experiment.png` (кроме 05).',
          '- Preview states: `renders/states/05_copper_states_preview_baseline.png`.',
          '- Контактный лист: `material_trial_contact_sheet.png`; локальный ZIP: `MT1_preview.zip`.',
          '', '## Ограничения APPROXIMATION', ''] + ['- ' + x for x in meta['approximation_notes']] + ['', '## Пробелы/предложения', ''] + ['- ' + x for x in meta['gaps_and_proposals']]
open(os.path.join(ROOT, 'MATERIAL-SAMPLES.md'), 'w', encoding='utf-8').write('\n'.join(lines) + '\n')
print('MT_SAMPLES_DONE')
