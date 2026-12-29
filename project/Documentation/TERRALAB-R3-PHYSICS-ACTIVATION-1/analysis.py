"""Run from central root after all runs. R2 parsers are imported read-only."""
from pathlib import Path
import sys,json,hashlib,csv,re,math,collections,itertools
sys.dont_write_bytecode=True
B=Path(__file__).resolve().parent
A=B.parent/'TERRALAB-R2-PHYSICS-RUNE-AUDIT-1'
sys.path.insert(0,str(A))
import extract
D=Path('C:/Temp/TLR3A')/sys.argv[1]
U=D/'runs'
extract.R=U
import player,area,metrics,registry
from extract import read,table,checked,need,ids,actors
stamp=read(D/'stamp.txt').strip()
def rows(name):return list(csv.DictReader(read(A/name).splitlines()))
def runs():
 for v in metrics.resources():
  rec=json.loads(read(U/v['id']/'run.json'))
  need(rec['verified'] and rec['stamp']==stamp,v['id'])
  ok=rec['exit']==0 and (not rec['test'] or rec.get('state')=='Success')
  yield dict(**v,pid=rec['pid'],stamp=stamp,status='PASS_SCOPED' if ok else 'FAIL',path='packaged/'+('automation' if rec['test'] else 'ExecCmds'),oracle='identity map D3D12 exit and optional test result')
def experiment():
 for k in player.allkeys():
  s=k['status']
  if k['initial_H_J']!=1039597 or k['solid'][0]!=0 or k['Hraw_J'][0]!=1039597:s='FAIL'
  k['status']={'PASS_RUNTIME':'PASS_SCOPED'}.get(s,s)
  yield dict(**k,path='packaged InputKey Water',oracle='actual queue + same hit + thermal shift or idle + H vs Cast within 1 J')
def energy():
 for p in sorted(U.glob('E*/run.json')):
  tag=p.parent.name
  d=actors(checked(tag))[1]
  obj,=[a for a in d if d[a]['Profile'] and 'MaterialName="Water"' in d[a]['Profile'][0][1]]
  a=d[obj]
  entries=a['MagicInjectionJBySource']
  for i,(frame,profile,line) in enumerate(a['Profile']):
   values=dict(re.findall(r'(\w+)=([^,()]+)',profile))
   H,T,solid=[float(values[k]) for k in ['InternalEnergy_J','Temperature_K','SolidFraction']]
   J=re.search(r'"Cast",\s*([-\d.]+)',entries[min(i,len(entries)-1)][1])
   J=float(J[1]) if J else 0
   seq=([293,293] if tag.endswith('0') else [293,260.17572,293,260.17572,293,293] if tag.startswith('ECycle') else [293,260.17572,342.23645,342.23645])
   expected=seq[i]
   Href=2217*expected if expected<273 else 2217*273+350016+4217*(expected-273)
   phase='Solid' if expected<273 else 'Liquid'
   m=float(a['MassKg'][0][1])
   ok=abs(H-Href)<=1 and abs(T-expected)<=.01 and abs(H-1039597-J)<=1 and abs(m-1)<1e-5 and values['Phase']==phase and solid==int(phase=='Solid')
   yield dict(id=tag,step=i,frame=frame,kg=m,K=T,phase=values['Phase'],solid=solid,H_J=H,expected_H=Href,Cast_J=J,residual_J=H-1039597-J,contact_work_loss='not individually measured',status='PASS_SCOPED' if ok else 'FAIL',path='packaged InputKey',oracle='catalog h(T), H minus H0 minus Cast',log=f'{tag}/game.log:{line}')
def trace():
 for p in sorted(U.glob('*/game.log')):
  for i,l in enumerate(read(p).splitlines(),1):
   if 'IGNITION Actor_' in l:
    m=re.search(r'\]\[\s*(\d+)\].*IGNITION (Actor_\d+) T=([\d.]+)K',l)
    if m:yield dict(event_id=f'{p.parent.name}:{i}',kind='Ignition',frame=m[1],dst=m[2],K=m[3],log=p.parent.name+'/game.log:'+str(i),path='packaged trace',status='PARTIAL',oracle='observed ignition only')
   if 'R3_CAUSE kind=' not in l:continue
   v=dict(re.findall(r'(\w+)=([^ ]+)',l.split('R3_CAUSE ')[1]))
   yield dict(**v,event_id=f'{p.parent.name}:{i}',log=p.parent.name+'/game.log:'+str(i),path='packaged trace',status='PARTIAL',oracle='Area raw H difference can include lazy initialization, use Cast for direct J, never sum both')
def regions():
 for row in area.sweep():
  s=row['status']
  if not row['cast_J'] or row['cast_J'][0]!=0:s='UNKNOWN'
  elif len(row['hits'])==1 and len(row['cast_J'])==2:
   delta=abs(row['T_K'][-1]-row['T_K'][0])
   joules=row['cast_J'][-1]
   if row['direct'][0] or row['dist_cm'][0]<499:s='PASS_RUNTIME' if delta>.01 and joules>.1 else 'FAIL'
   elif row['dist_cm'][0]>501:s='PASS_RUNTIME' if delta<=.01 and abs(joules)<=.1 else 'FAIL'
  yield dict(**{**row,'status':'PASS_SCOPED' if s=='PASS_RUNTIME' else s},path='InputKey packaged',oracle='same v7 final K and Cast, cast_J includes initial sample')
def pairs():
 for v in registry.pairs({},{}):
  a,b=v['A'],v['B']
  key=registry.keyid(a,b)
  controls=[x for x in inputs if key and x['id'][:-2]==key]
  yield dict(A=a,B=b,id_A=v['id_A'],id_B=v['id_B'],vector=v['vector'],order_diff=v['order_diff'],rule=v['rule'],path='packaged debug PreviewChain',oracle='exact parse and finite vector only',status='PASS_SCOPED' if registry.P[a+' '+b] else 'FAIL',input_id=key,actor_status=[x['status'] for x in controls] or 'NOT_RUN',log=v['log'])
def inventory():
 for v in registry.inventory({},{}):
  name=v['name']
  for m in registry.mats:v.pop(m)
  v.pop('actor_test')
  v.pop('visuals')
  v['debug_log']=f'S{ids.index(name):02}r1/game.log'
  v['alias']=dict(Raidho='Raido',Berkana='Berkano',Wyrd='Wird',Anaerobic='Anaerob',Entropia='Entropy').get(name,name)
  controls=[x for x in inputs if x['id'].startswith('Ku') and x['intended']==name]
  v['input_actor_K']=[x['T_K'] for x in controls] or 'NOT_RUN'
  v['input_result']=[x['status'] for x in controls] or 'NOT_RUN'
  yield dict(**v,path='packaged debug PreviewChain',oracle='parsed finite single + enum order',status='PASS_SCOPED' if registry.P[name] else 'FAIL')
if __name__=='__main__':
 inputs=list(experiment())
 for name,values in [('RUNS',runs()),('ENERGY-LEDGER',energy()),('RUNE-RUNTIME-EXPERIMENTS',inputs),('AREA',regions()),('RUNE-PAIR-MATRIX',pairs()),('RUNE-INVENTORY',inventory()),('PERFORMANCE',(dict(**v,path='packaged debug csvprofile',status='PARTIAL',oracle='>=60 frames, no acceptance threshold') for v in metrics.metrics() if v['id']!='Flags'))]:
  data=list(values)
  print(name,len(data),collections.Counter(x['status'] for x in data))
  table(B/(name+'.csv'),data)
 with (B/'CAUSAL-TRACE.jsonl').open('x',encoding='utf8') as out:
  for event in trace():out.write(json.dumps(event)+'\n')
