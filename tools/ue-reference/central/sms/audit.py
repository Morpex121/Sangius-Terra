"""Cross-check raw native SI impulses and actual WMS disk revisions."""
from pathlib import Path
import math,csv,hashlib,json,sys
def require(x):
    if not x: raise ValueError('oracle mismatch')
def near(x,y):
    require(math.isfinite(x) and abs(x-y)<=1e-8)
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def check(p):
    expected={(c,h,i) for c in range(3) for h in (60,120,240) for i in range(1,h+1)}
    rows=0
    peak=0
    rejected=set()
    with p.open() as f:
        for x in csv.DictReader(f):
            if int(x['fault']):
                if x['valid']=='0' and x['reached']=='1':rejected.add(int(x['fault']))
                continue
            rows+=1
            r={k:float(v) for k,v in x.items()}
            point=(r['case'],r['hz'],r['i'])
            require(point in expected)
            expected.remove(point)
            t=r['i']/r['hz']
            drop=r['case']==2
            toi=math.sqrt(2/9.81)
            hit=drop and t>=toi
            near(r["z"],max(.05,1.05-4.905*t*t) if drop else 1.05)
            near(r["v"],-9.81*t if drop and not hit else 0.)
            for key,want in dict(time=t,mass=20,Jg=-196.2*t,Js=0 if drop else 196.2*t,
                Ji=196.2*toi if hit else 0,Jf=196.2*(t-toi) if hit else 0,Jangular=0,
                R=0 if drop else 196.2/(2-r['case']),guide=-147.15 if r['case']==1 else 0,
                floorForce=196.2 if hit else 0,toi=toi if hit else -1,valid=1).items():
                near(r[key],want)
            near(r["K"],10*r["v"]**2)
            near(r["U"],196.2*(r["z"]-.05))
            near(r["D"],196.2 if hit else 0.)
            near(r["energyDrift"],(r["K"]+r["U"]+r["D"]-196.2)/196.2)
            near(r["energyDrift"],0.)
            peak=max(peak,abs(r['energyDrift']))
    require(not expected and rows==1260 and peak<1e-8 and rejected==set(range(1,8)))
    return dict(raw=p.as_posix(),sha=sha(p),rows=rows,max_drift=peak,mutations=sorted(rejected))
def copper(root):
    files=sorted(root.glob('gen-*.wms'))
    require(len(files)==2)
    generations=[]
    for rev,p in enumerate(files,1):
        d=json.loads(p.read_bytes())
        require(d['transaction']['revision']==rev)
        b=d['payload']['bodies']
        byid={x['body_id']:x for x in b}
        require(len(b)==len(byid))
        generations.append(byid)
    a,b=generations
    require(set(a)==set(b) and 'TT5_Copper.c1.s0' in a and 'TT5_Copper.c1.s1' in a)
    require(a['TT5_Copper.c1.s0']['mass_kg']>0)
    for gen,scale in [(a,1),(b,2)]:
        for name,value,eps in [('Cast',2500.,.0009765625),('Contact',125.5,.000030517578125)]:
            total=math.fsum((row['state']['magic_injection_j_by_source'].get('value') or {}).get(name,0) for row in gen.values())
            require(abs(total-scale*value)<=eps)
    totals=[]
    for k,x in a.items():
        y=b[k]
        for field in ('mass_kg','internal_energy_j','material_id','role','parent_id'):
            require(x[field]==y[field])
        for key,j in [('Cast',2500),('Contact',125.5)]:
            def history(row):
                return (row['state']['magic_injection_j_by_source'].get('value') or {}).get(key,0)
            delta=history(y)-history(x)
            require(abs(delta-(j if k=='TT5_Copper.c1.s0' else 0))<=.001)
    for gen in generations:totals.append(math.fsum(x['mass_kg'] for x in gen.values()))
    return dict(files={p.as_posix():sha(p) for p in files},including_dust_kg=totals,ids=len(a))
require(len(sys.argv)==4 and Path(sys.argv[2]).resolve()!=Path(sys.argv[3]).resolve())
runs=[check(Path(sys.argv[1])/f'raw{i}.csv') for i in range(1,4)]
require(len({r['sha'] for r in runs})==1)
print(json.dumps(dict(sms=runs,copper=[copper(Path(p)/'ColdWorld/ColdZone') for p in sys.argv[2:]]),indent=2))
