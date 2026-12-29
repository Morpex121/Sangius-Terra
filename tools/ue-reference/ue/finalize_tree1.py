import json, os, zipfile
root = r'C:\Users\Hasee\Desktop\projekt\Game'
docs = os.path.join(root, 'Game', 'docs')
gp = os.path.join(docs, 'terralab-visual-gates.json')
g = json.load(open(gp, encoding='utf-8'))
g['TERRALAB-VISUAL-TREE-1'] = {
    'status': 'pass_pending_owner_acceptance',
    'scope': 'Tree/foliage form + material readability in TerraLab; visual-only FoldLeaves + M_ST_GroveCanopy/MI_ST_Leafcrown/MI_ST_Acacia',
    'initial_head': 'b9e1895d',
    'evidence': {
        'build': 'C:/Temp/ue-runs/build-20261216-032245.log Result: Succeeded',
        'tests': '31/31 Success RESULT=0; Game/Saved/Automation/run-20261216-032245/index.json; Game/Saved/Logs/Tests-20261216-032245.log',
        'baseline_screens': 'Game/Saved/TerraVis/tree1_baseline/01_spawn.png..06_variants_wide.png',
        'after_screens': 'Game/Saved/TerraVis/tree1_after/01_spawn.png..06_variants_wide.png',
        'contact_sheet': 'Game/Saved/TerraVis/tree1_contact_sheet.png',
        'perf': 'real RHI: overview n=1577 p50=18.13/p95=22.58 ms; grove n=1701 p50=17.01/p95=22.49 ms (tree1_perf_after.json); VIS2 after baseline overview 18.28/23.98, grove 17.05/21.90; p95 <33.3 ms',
        'artifacts': 'TERRALAB-VISUAL-TREE-1.md; TERRALAB-VISUAL-TREE-1-REPORT.txt; TERRALAB-VISUAL-TREE-1-screenshots.zip; tools/ue/terra_tree_style.py; terra_tree1_capture.py; terra_tree1_perf.py'
    },
    'physics_untouched': True, 'spf_untouched': True,
    'known_limitations': 'low-poly folded lobes (no texture leaf cards/Blender-authored mesh yet); physical hull untouched; quick 2-view perf only',
    'next_gate': 'TERRALAB-VISUAL-TREE-1B (Blender leaf-cluster mesh, optional) or TERRALAB-VISUAL-3'
}
json.dump(g, open(gp, 'w', encoding='utf-8'), ensure_ascii=False, indent=2)
rp = os.path.join(docs, 'VISUAL-TECH-REGISTRY.json')
r = json.load(open(rp, encoding='utf-8'))
if not any(e.get('name', '').startswith('Tree crown folded-lobe form') for e in r['entries']):
    r['entries'].append({
        'name': 'Tree crown folded-lobe form + natural canopy palette',
        'source': 'SliceCanopy::FoldLeaves visual buffer + M_ST_GroveCanopy/M_ST_Leafcrown/MI_ST_Acacia (terra_tree_style.py)',
        'availability': 'available UE 5.8.4; verified real RHI PIE',
        'license': 'project code/assets',
        'existing_project': 'extends VISUAL-2 grove family; physical MakeTreeCompound hulls untouched',
        'practical_benefit': 'breaks green-boulder silhouette into asymmetric leaf lobes; removes acid/camo palette; same 568 verts / 124*3 tris per cluster budget',
        'measured_cost': 'tree1_perf_after: overview p50 18.13/p95 22.58 ms, grove 17.01/22.49 ms (within VIS2 noise); vertex-only, no extra draw calls/actors',
        'limitations': 'low-poly folded style; no texture leaf cards/Blender mesh; no normal-based crease',
        'status': 'in_use_vertical_slice',
        'next_step': 'optional Blender-authored leaf-cluster mesh (TREE-1B) with unchanged physics hull'
    })
    json.dump(r, open(rp, 'w', encoding='utf-8'), ensure_ascii=False, indent=2)
vis = os.path.join(root, 'Game', 'Saved', 'TerraVis')
zp = os.path.join(root, 'TERRALAB-VISUAL-TREE-1-screenshots.zip')
with zipfile.ZipFile(zp, 'w', zipfile.ZIP_DEFLATED) as z:
    for setname, label in [('tree1_baseline', 'baseline'), ('tree1_after', 'after')]:
        d = os.path.join(vis, setname)
        for f in sorted(os.listdir(d)):
            if f.endswith('.png'):
                z.write(os.path.join(d, f), label + '/' + f)
    z.write(os.path.join(vis, 'tree1_contact_sheet.png'), 'contact_sheets/tree1_contact_sheet.png')
    z.write(os.path.join(root, 'TERRALAB-VISUAL-TREE-1-REPORT.txt'), 'TERRALAB-VISUAL-TREE-1-REPORT.txt')
    for d in ['TERRALAB-VISUAL-TREE-1.md', 'VISUAL-TECH-REGISTRY.json', 'terralab-visual-gates.json']:
        z.write(os.path.join(docs, d), d)
print('zip bytes', os.path.getsize(zp))
