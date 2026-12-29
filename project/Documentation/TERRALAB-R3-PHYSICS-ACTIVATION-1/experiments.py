from analysis import *
import compare
def inputs_compare():
 grouped=collections.defaultdict(list)
 for row in experiment():grouped[row['id'][:-2]].append(row)
 for v in compare.keys(grouped):
  s=[x for k,x in v.items() if k.endswith('_status')]
  yield dict(**v,path='packaged InputKey Water',status='PARTIAL' if any(x!='PASS_SCOPED' for x in s) else 'PASS_SCOPED',oracle='temperature comparison across same target only',log=v['AB_id']+'/game.log')
def diagnostics():
 for p in sorted(U.glob('Diag*/run.json')):
  n=p.parent.name
  t=checked(n)
  ch=[float(x) for x in re.findall(r'Resonance.CurrentChannel = ([\d.]+)',t)]
  hit=re.findall('RUNECAST hit=(\\w+)',t)
  vals=[(re.search(r'PersistentLevel\.(Actor_\d+)',l)[1],float(re.search(r'Temperature_K=([\d.]+)',l)[1])) for l in t.splitlines() if 'Actor_' in l and 'Profile = (MaterialName="Water"' in l]
  pair='Kp' in n
  seq=[293,375.06073] if pair else [293,325.82428,358.64856] if 'Ks11' in n else [293,260.17572,293]
  ok=ch==([100,102] if pair else [10,11,10,11]) and len(vals)==len(seq) and hit==[x[0] for x in vals[1:]] and all(abs(x[1]-k)<.01 for x,k in zip(vals,seq))
  yield dict(id=n,R=ch,actor=hit,K=[x[1] for x in vals],status='PASS_SCOPED' if ok else 'FAIL',oracle=seq,path='diagnostic Set CurrentChannel + InputKey',log=n+'/game.log')
def movement():
 for p in sorted(U.glob('Move*/run.json')):
  n=p.parent.name
  t=checked(n)
  ch=re.findall(r'Resonance.CurrentChannel = ([\d.]+)',t)
  for line in t.splitlines():
   if 'TestRoomPlayerCharacter_' not in line or not ('.CharMoveComp.Velocity =' in line or '.CollisionCylinder.RelativeLocation =' in line):continue
   yield dict(id=n,R=ch,frame=re.search(r'\]\[\s*(\d+)\]',line)[1],quantity='cm/s' if '.Velocity =' in line else 'cm',xyz=re.findall(r'[XYZ]=([-\d.]+)',line),yaw=re.findall('Yaw=([-.0-9]+)',t)[-1:],path='packaged controller diagnostic',status='PARTIAL',oracle='v4 trajectory sample',log=n+'/game.log')
def physics():
 for tag in sorted(U.glob('I*/run.json')):
  n=tag.parent.name
  meta=json.loads(read(tag))
  t=checked(n)
  lines=[l.split('Controller: ')[-1] for l in t.splitlines() if re.search('WF2_PUSH |SMS_RUN pass=|NY_WATER step=(?:0|4|10) |R3_FRESH kg=|Journal HISTORY loaded|WF2_KEY step=[13579] ',l)]
  yield dict(id=n,path='packaged automation '+meta['test'],oracle='SPEC / built-in assertions',observation=' / '.join(lines),status=('PARTIAL' if 'Journal' in n else 'PASS_SCOPED') if meta.get('state')=='Success' else 'FAIL',log=n+'/report/index.json')
 for f in ('W1Phase2','W2Phase2','W3Phase2','WExtra0','WExtra1','WExtra2'):
  meta=json.loads(read(U/f/'run.json'))
  yield dict(id=f,path='packaged automation '+meta['test'],oracle='WMS scoped assertions',observation=meta.get('state'),status='PASS_SCOPED' if meta.get('state')=='Success' else 'FAIL',log=f+'/report/index.json')
 for name,status,reason,src in [('SPH','BLOCKED','pressure and shape prerequisites','AM-SPH-INTEGRATION-PREFLIGHT-1/REPORT.md'),('load on ice','BLOCKED','QueryOnly','Playable/PlayableLabDirector.cpp'),('static wall and edge','NOT_RUN','no controlled speed sweep','METHOD-v4.md'),('MCS','NOT_RUN','P1 not closed','SPEC.md'),('cold world save','BLOCKED','TT5 fixture only','WMS-COLD-RESTORE.md'),('pair energy SI','UNKNOWN','effective signal only','CAUSAL-TRACE.jsonl'),('Copper Tb','FAIL','catalog 0, runtime 3134','PROPERTY-AUTHORITY.csv')]:
  yield dict(id=name,path='scope check',oracle='SPEC',observation=reason,status=status,log=src)
def direct():
 for n in range(44):
  tag=f'S{n:02}r1'
  if not (U/tag/'run.json').exists():continue
  for mat,row,states in extract.one(tag):
   if states:
    row['effect']='|'.join(extract.diff(states[0],states[1]))
    row['status']='PASS_SCOPED' if row['effect'] else 'PARTIAL'
   yield dict(**row,path='debug CastRune',oracle='dispatch + immediate profile/status change vs own initial')
if __name__=='__main__':
 for name,fn in [('ORDER-INPUT',inputs_compare),('DIAGNOSTIC',diagnostics),('MOVEMENT',movement),('PHYSICS-MATRIX',physics),('DEBUG-SINGLES',direct)]:
  data=list(fn())
  print(name,len(data),collections.Counter(x['status'] for x in data))
  if data:table(B/(name+'.csv'),data)
