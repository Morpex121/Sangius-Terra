from analysis import *
def properties():
 catalog={r['id']:r for r in rows('../data/materials.csv')}
 keys=[('density','Density_kgm3','kg/m³'),('kth','ThermalConductivity_WmK','W/(m K)'),('specific_heat_solid','SpecificHeatSolid_JkgK','J/(kg K)'),('specific_heat_liquid','SpecificHeatLiquid_JkgK','J/(kg K)'),('specific_heat_gas','SpecificHeatGas_JPerKgK','J/(kg K)'),('t_melt','MeltingPoint_K','K'),('t_boil','BoilingPoint_K','K'),('latent_fusion','LatentHeatFusion_JPerKg','J/kg'),('latent_vaporization','LatentHeatVaporization_JPerKg','J/kg'),('tensile_strength','TensileStrength_MPa','MPa'),('young_modulus','YoungModulus_GPa','GPa')]
 for o,p in actors(checked('GInner1'))[1].items():
  if not p['Profile']:continue
  frame,s,line=p['Profile'][0]
  q=dict(re.findall(r'(\w+)=([^,()]+)',s))
  m=q['MaterialName'].strip('"')
  for key,prop,units in keys:
   ref=float(catalog[m][key])
   value=float(q[prop])
   yield dict(id=o,material=m,property=prop,unit=units,owner='materials.csv / '+key,consumer='MaterialStateComponent',value=value,oracle=ref,delta=value-ref,status='PASS_SCOPED' if math.isclose(value,ref,abs_tol=1e-6,rel_tol=1e-6) else 'FAIL',path='packaged GetAll before input',log=f'GInner1/game.log:{line}')
def delayed():
 for d in sorted(U.glob('N*/run.json')):
  n=d.parent.name
  if n=='NFluid':continue
  t=checked(n)
  _,a=actors(t)
  for v in area.area(n):
   obj=v['actor']
   frames=[f for f,s,l in a[obj]['Profile']]
   changes=[]
   for line in t.splitlines():
    if 'kind=Spread ' in line and ('dst='+obj+' ') in line:
     frame=int(re.search(r'frame=(\d+)',line)[1])
     if frames[1]<=frame<=frames[-1]:changes.append(frame)
   delta=v['T_K'][-1]-v['T_K'][1]
   dist=v['dist_cm'][0] if v['dist_cm'] else None
   outside=dist is not None and dist>501
   criterion=bool(v['cast_J']) and abs(v['cast_J'][0])<0.1
   if 'Idle' in n:criterion=criterion and not v['hits'] and all(abs(x)<.1 for x in v['cast_J']) and abs(delta)<.01
   elif outside:criterion=criterion and all(abs(x)<.1 for x in v['cast_J']) and (abs(delta)<.01 or bool(changes))
   elif dist is not None and dist<499:criterion=criterion and ((-1 if 'Cold' in n else 1)*v['cast_J'][1]>.1)
   else:criterion=False
   yield dict(id=n,actor=obj,tags=v['tags'],material=v['material'],frames=frames,K=v['T_K'],late_delta_K=delta,cm=dist,external=outside,cast=v['cast_J'],spread_frames=changes,status='PASS_SCOPED' if criterion else 'FAIL',path='packaged InputKey fixed step',oracle='v3 direct ledger and temporal association only',log=n+'/game.log')
def perf_v():
 for p in sorted(U.glob('V*/run.json')):
  n=p.parent.name
  text=checked(n)
  f,=p.parent.rglob('Profile*.csv')
  h=list(csv.reader(read(f).splitlines()))
  values=[float(row[h[0].index('FrameTime')]) for row in h[1:-2]]
  extra=dict(fracture=text.count('UNIVFRACTURE '),impact=text.count('SLICE-IMPACT '))
  for key in ['GameThreadTime','RenderThreadTime','GPUTime','Exclusive/GameThread/Physics','Exclusive/GameThread/Tickables']:
   for q in (50,95,99):extra[key+'_p'+str(q)]=metrics.quant([float(r[h[0].index(key)]) for r in h[1:-2]],q/100)
  for key in ['alive','droppedTotal']:
   extra[key+'_peak_logged']=max(map(int,re.findall(key+r'=(\d+)',text)),default=None)
  yield dict(**extra,id=n,frames=len(values),fps=len(values)*1000/sum(values),p50=metrics.quant(values,.5),p95=metrics.quant(values,.95),p99=metrics.quant(values,.99),cue=text.count('R3 native impact cue'),hits=re.findall(r'RUNECAST hit=.*',text),status='PARTIAL',oracle='measured frames only',path='packaged Q on/off',log=n+'/game.log')
if __name__=='__main__':
 for k,fn in [('PROPERTY-AUTHORITY',properties),('DELAYED',delayed),('CUES',perf_v)]:
  v=list(fn())
  print(k,len(v),collections.Counter(x['status'] for x in v))
  table(B/(k+'.csv'),v)
