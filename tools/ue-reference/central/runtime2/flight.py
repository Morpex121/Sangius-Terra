"""Independent flight comparison from two UnrealEditor processes."""
import math, json, sys, struct
from pathlib import Path
src=Path("Game/Saved")
folder, write, read=sys.argv[1:]
def check(ok,why):
    if not ok: raise ValueError(why)
check(write!=read,"same process")
rows={}
for run in (write,read):
    report=json.loads((src/"Automation"/("run-"+run)/"index.json").read_text(encoding="utf-8-sig"))
    tests=[t for t in report["tests"] if t["fullTestPath"]=="WMS.Sync.Flight"]
    check(len(tests)==1 and tests[0]['state']=='Success' and not tests[0]['errors'],run)
    raw=(src/"Logs"/("Tests-"+run+".log")).read_text(encoding="utf-8-sig")
    for recipe in ("metal_lab_world","mixed_lab_world"):
        for role in (["writer"] if run==read else ["control","writer"]):
            check("WMS activation begin root="+(Path(folder)/role).resolve().as_posix()+" world="+recipe+" zone=TT5_v1" in raw, (run,recipe,role))
    for line in (src/"Logs"/("Tests-"+run+".log")).read_text(encoding='utf-8-sig').splitlines():
        if "LogTemp: Display: SYNCFLIGHT " not in line: continue
        row=dict(item.split('=',1) for item in line.split("SYNCFLIGHT ")[1].split())
        key=(row['recipe'],int(row['pass']),int(row['step']))
        check(key not in rows and (key[1]==2)==(run==read),key)
        rows[key]=row
check(len(rows)==10,len(rows))
def values(r,k): return tuple(map(float,r[k].split(',')))
for name in ['metal_lab_world','mixed_lab_world']:
    gen,=(Path(folder)/"writer"/name/"TT5_v1").glob("gen-e1-r1-*.wms")
    data=json.loads(gen.read_bytes())
    check(data['world_id']==name and data['zone_id']=='TT5_v1' and data['epoch']==1 and data['transaction']['revision']==1 and data['transaction']['base_revision']==0,name)
    for p in (0,2):
        before,after=rows[name,p,0],rows[name,p,1]
        x,y,z=values(before,'actor')
        x1,y1,z1=values(after,'actor')
        check(x1>x and z1<z and values(after,'v')[2]<values(before,'v')[2],(name,p,'no step'))
    for key,r in rows.items():
        check(values(r,'scale')==(1,1,1),('scale',key))
        check(int(r['revision'])==int(key[1]==2),('revision',key))
    body,=data['payload']['bodies']
    check(data['generator']['generator_id']==name[:-6] and body['body_id']=='TT5_Copper',name)
    saved=rows[name,1,0]
    for k,item in [('actor','location_cm'),('scale','scale'),('q','rotation_quat')]:
        check(math.dist(body['transform'][item],values(saved,k))<1e-6,(k,name))
    for k,item in [('v','linear_velocity_cm_s'),('omega','angular_velocity_rad_s')]:
        check(math.dist(body[item],values(saved,k))<1e-6,(k,name))
    check(body['mass_kg']==float(saved['mass']) and body['internal_energy_j']==float(saved['energy']) and body['state']['temperature_k']==float(saved['temp']),name)
    check(body['state']['magic_injection_j_by_source']['value']['Cast']==float(rows[name,1,0]['ledger']),name)
    for a,b,n in [(0,1,0),(1,2,0),(0,2,1)]:
        ref,trial=rows[name,a,n],rows[name,b,n]
        check(int(trial['revision'])==(1 if b==2 else 0),'revision')
        result={}
        for k,tol in [('actor',1e-4),('v',1e-4),('omega',1e-5),('scale',0),('q',1e-6),('inertia',1e-5),
                      ('mass',0),('energy',1e-6 if n else 0),('temp',1e-4 if n else 0),('ledger',0)]:
            x,y=values(ref,k),values(trial,k)
            err=math.dist(x,y)
            if k=='q':err=min(err,math.dist(x,tuple(-v for v in y)))
            if k in ('energy','inertia'):err/=max(1.,math.hypot(*x))
            result[k]=err
            check(err<=tol,(name,a,b,n,k,x,y,err))
        print(name,a,b,n,result)
