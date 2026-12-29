"""Read-only lower bound on possible writers. Never treats absence of a match as proof."""
from pathlib import Path
import re, json, subprocess, hashlib, sys, csv
root=Path(__file__).resolve().parents[3]
def git(*a):return subprocess.check_output(['git',*a],cwd=root)
out=Path(sys.argv[1])
out.mkdir(exist_ok=False)
patterns={
 'heat': r'\b(?:Apply(?:Volumetric)?Heat(?:Energy)?|UpdateThermal(?:Nodes)?|UpdateBurning|EvaluateThermalShock|AddHeatEnergy|SetTemperature|ApplyContactHeatDelta)\s*\(',
 'direct': r'(?:Profile|InternalEnergy_J|StoredCharge|Humidity|SolidFraction|Temperature_K|Temperature|MassKg|MagicInjectionJBySource|SurfaceTemperatureK|CoreTemperatureK|bIsBurning|bThermalNodesInitialized|Phase|OxidationLevel|MagnetizationLevel|ElectricalConductivity)\s*(?:[+\-*/]?=(?!=)|\+\+|--|\.FindOrAdd|\[)',
 'rune': r'\b(?:SetHumidity|ApplyContactChargeDelta|AddMagicInjectionJ|SetProfile|ReleaseFieldControllers|MarkInteracted|ApplyField|ApplyRune|AccumulateMaterialImpulse|ApplyImpulse)\s*\(',
 'chaos': r'\b(?:Set(?:SimulatePhysics|Physics\w*Velocity\w*|MassOverrideInKg|CenterOfMass|CollisionEnabled|Actor(?:Location|Transform|Rotation)\w*|World(?:Transform|Location|Rotation)\w*)|Add(?:Impulse|Force|Torque|AngularImpulse)\w*|WakeRigidBody|PutRigidBodyToSleep)\s*\(',
 'identity': r'\b(?:TagBodyId|RegisterCompound|Unregister\w*|TrySlice|PublishCut|SpawnActor|Destroy|ForgetZone|SetActorHiddenInGame|AttachBody|WmsClearZoneMemory|WmsInstallLoadedRecords|RestoreAimedSampleForPlayer|OnResetSamplePressed|SaveZone|WriteZone)\b',
 'asynchronous': r'\b(?:Async|AsyncTask|SetTimer\w*|OnComponentHit|OnActorHit|OnWorld\w+|OnPhysics\w+|Enqueue|TickComponent|Tick|BeginDestroy|EndPlay|Deinitialize|AddDynamic|AddUObject)\b'}
patterns={k:re.compile(v) for k,v in patterns.items()}
rows=[]
head=git('rev-parse','HEAD').decode().strip()
for name in git('ls-files','-z','Game/Source/Game').decode().split('\0'):
 if not name.endswith(('.cpp','.h','.inl')):continue
 src=(root/name).read_text(encoding='utf-8-sig')
 for n,line in enumerate(src.splitlines(),1):
    for group,pattern in patterns.items():
        if pattern.search(line.split('//')[0]):
            rows.append([group,name,n,'test' if 'Test' in Path(name).stem else 'inspect',line.strip()[:260]])
with (out/'writers.csv').open('w',encoding='utf8',newline='') as f:
 w=csv.writer(f);w.writerow(['group','path','line','scope','code']);w.writerows(rows)
data={'source':head,'scope':'textual candidates including declarations and false positives, not runtime coverage',
      'files':{k:len(set(p for g,p,_,s,_ in rows if g==k and s=='inspect')) for k in patterns}}
records=[]
for repo,rel in [(root,'Game/docs/data/materials.csv'),(root.parent/'SPF-StateFix','Data/Materials/materials.csv')]:
 p=repo/rel
 with p.open(encoding='utf-8-sig',newline='') as f:
    rows=[r for r in csv.DictReader(f) if list(r.values())[0]=='Copper']
    if len(rows)!=1: raise ValueError('Copper ID not unique')
    records.append(rows[0])
 data[rel]=hashlib.sha256(p.read_bytes()).hexdigest()
if records[0]!=records[1]:raise ValueError('Copper row mismatch')
data['Copper_canonical_fields']=len(records[0])
data['Copper_fingerprint']=hashlib.sha256(json.dumps(records[0],ensure_ascii=False,sort_keys=True,separators=(',',':')).encode()).hexdigest()
data['license_review']='UNKNOWN unless specific asset license evidence exists'
data['content']={p:(root/'Game/Content'/p).exists() for p in ['Input/IMC_Default.uasset','TwinmotionMaterials','SangiusTerra/L_TerraLab.umap','SangiusTerra/Materials/Visuals/MI_ST_Copper.uasset']}
(out/'inventory.json').write_text(json.dumps(data,indent=2),encoding='utf8')
print(data)
